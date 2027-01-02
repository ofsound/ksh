#include "KshMacProjectFiles.h"
#include "KshScalePresetLibrary.h"
#import <Foundation/Foundation.h>
#import <CommonCrypto/CommonDigest.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

namespace ksh
{
    namespace
    {
        NSURL* fileURL (const juce::File& file)
        {
            return [NSURL fileURLWithFileSystemRepresentation:file.getFullPathName().toRawUTF8() isDirectory:NO relativeToURL:nil];
        }

        juce::File fileFromURL (NSURL* url)
        {
            return url == nil ? juce::File() : juce::File (juce::String::fromUTF8 (url.fileSystemRepresentation));
        }
    }

    juce::File MacProjectFiles::documentsDirectory()
    {
        auto* url = [[NSFileManager defaultManager] URLsForDirectory:NSDocumentDirectory inDomains:NSUserDomainMask].firstObject;
        return url != nil ? fileFromURL (url) : juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);
    }

    juce::File MacProjectFiles::iCloudDriveDirectory()
    {
        const auto home = juce::String::fromUTF8 (NSHomeDirectoryForUser (NSUserName()).fileSystemRepresentation);
        return home.isNotEmpty() ? juce::File (home).getChildFile ("Library/Mobile Documents/com~apple~CloudDocs") : juce::File();
    }

    juce::File MacProjectFiles::iCloudLibraryDirectory()
    {
        const auto drive = iCloudDriveDirectory();
        if (drive == juce::File())
            return {};
        const auto shared = drive.getSiblingFile ("iCloud~com~ofsound~ksh").getChildFile ("Documents");
        return shared.isDirectory() ? shared : juce::File();
    }

    juce::File MacProjectFiles::iCloudColorsDirectory()
    {
        if (const auto shared = iCloudLibraryDirectory(); shared != juce::File())
            return shared.getChildFile ("Colors");
        const auto drive = iCloudDriveDirectory();
        return drive.isDirectory() ? drive.getChildFile ("KSH").getChildFile ("Colors") : juce::File();
    }

    juce::Result coordinatePresetAccess (const juce::File& file, bool writing,
                                         const std::function<juce::Result (const juce::File&)>& access)
    {
        auto* url = fileURL (file);
        if (!writing && [[NSFileManager defaultManager] isUbiquitousItemAtURL:url])
            [[NSFileManager defaultManager] startDownloadingUbiquitousItemAtURL:url error:nil];
        auto* coordinator = [[NSFileCoordinator alloc] initWithFilePresenter:nil];
        __block auto result = juce::Result::fail ("The preset file could not be accessed.");
        NSError* error = nil;
        auto accessor = ^(NSURL* coordinated) { result = access (fileFromURL (coordinated)); };
        if (writing)
            [coordinator coordinateWritingItemAtURL:url options:0 error:&error byAccessor:accessor];
        else
            [coordinator coordinateReadingItemAtURL:url options:0 error:&error byAccessor:accessor];
        return result;
    }

    juce::String MacProjectFiles::makeBookmark (const juce::File& file)
    {
        if (file == juce::File())
            return {};

        auto* bookmark = [fileURL (file) bookmarkDataWithOptions:NSURLBookmarkCreationWithSecurityScope
                                  includingResourceValuesForKeys:nil relativeToURL:nil error:nil];
        return bookmark == nil ? juce::String() : juce::MemoryBlock (bookmark.bytes, bookmark.length).toBase64Encoding();
    }

    juce::File MacProjectFiles::restoreBookmark (const juce::String& encoded)
    {
        scopedURL.reset();
        scopedFile = juce::File();
        juce::MemoryBlock bookmark;
        if (encoded.isEmpty() || !bookmark.fromBase64Encoding (encoded))
            return {};

        auto* data = [NSData dataWithBytes:bookmark.getData() length:bookmark.getSize()];
        BOOL stale = NO;
        auto* resolved = [NSURL URLByResolvingBookmarkData:data
                                                  options:NSURLBookmarkResolutionWithSecurityScope | NSURLBookmarkResolutionWithoutUI
                                            relativeToURL:nil bookmarkDataIsStale:&stale error:nil];
        if (resolved == nil || ![resolved startAccessingSecurityScopedResource])
            return {};

        scopedURL = { (__bridge_retained void*) resolved, [] (void* handle)
        {
            auto* url = (__bridge_transfer NSURL*) handle;
            [url stopAccessingSecurityScopedResource];
        } };
        scopedFile = fileFromURL (resolved);
        if (!scopedFile.exists())
            releaseAccessUnless ({});
        return scopedFile;
    }

    void MacProjectFiles::releaseAccessUnless (const juce::File& file)
    {
        if (file == scopedFile)
            return;
        scopedURL.reset();
        scopedFile = juce::File();
    }

    juce::String MacProjectFiles::digest (const juce::MemoryBlock& data)
    {
        unsigned char hash[CC_SHA256_DIGEST_LENGTH];
        CC_SHA256 (data.getData(), static_cast<CC_LONG> (data.getSize()), hash);
        return juce::String::toHexString (hash, CC_SHA256_DIGEST_LENGTH, 0);
    }

    juce::Result MacProjectFiles::replace (const juce::File& file, const juce::MemoryBlock& data, const juce::String& expected)
    {
        auto* manager = [NSFileManager defaultManager];
        auto* payload = [NSData dataWithBytes:data.getData() length:data.getSize()];
        auto* coordinator = [[NSFileCoordinator alloc] initWithFilePresenter:nil];
        NSError* coordinationError = nil;
        __block NSError* writeError = nil;
        __block BOOL saved = NO;
        __block BOOL conflict = NO;
        auto write = ^(NSURL* destination)
        {
            // Validate inside the writer's critical section, never before it.
            juce::MemoryBlock previous;
            const auto target = fileFromURL (destination);
            if (expected.isEmpty() || target.getSize() > 16 * 1024 * 1024
                || [NSFileVersion unresolvedConflictVersionsOfItemAtURL:destination].count > 0
                || !target.loadFileAsData (previous) || digest (previous) != expected)
            {
                conflict = YES;
                return;
            }
            juce::TemporaryFile temporary (target);
            if (temporary.getFile().replaceWithData (data.getData(), data.getSize()))
            {
                saved = temporary.overwriteTargetFileWithTemporary();
                return;
            }
            // A file-only grant does not cover an adjacent temp file. Foundation
            // supplies an accessible staging directory on the destination volume.
            auto* staging = [manager URLForDirectory:NSItemReplacementDirectory inDomain:NSUserDomainMask
                                     appropriateForURL:destination create:YES error:&writeError];
            if (staging == nil)
                return;
            auto* candidate = [staging URLByAppendingPathComponent:@"Project.kshproject"];
            saved = [payload writeToURL:candidate options:0 error:&writeError]
                 && [manager replaceItemAtURL:destination withItemAtURL:candidate backupItemName:nil
                                       options:0 resultingItemURL:nil error:&writeError];
            [manager removeItemAtURL:staging error:nil];
        };

        auto* url = fileURL (file);
        const auto path = file.getFullPathName();
        if ([manager isUbiquitousItemAtURL:url] || path.contains ("/Mobile Documents/") || path.contains ("/CloudStorage/"))
        {
            [coordinator coordinateWritingItemAtURL:url options:NSFileCoordinatorWritingForReplacing
                                               error:&coordinationError byAccessor:write];
        }
        else
        {
            // Local files also work in hosts without file coordination services.
            // Lock the original and reject a stale descriptor after an atomic rename.
            const int fd = ::open (path.toRawUTF8(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
            const juce::ScopeGuard closeFile { [fd] { if (fd >= 0) ::close (fd); } };
            struct stat locked {}, current {};
            if (fd < 0 || ::flock (fd, LOCK_EX | LOCK_NB) != 0 || ::fstat (fd, &locked) != 0
                || ::stat (path.toRawUTF8(), &current) != 0 || current.st_ino != locked.st_ino || current.st_dev != locked.st_dev)
                conflict = YES;
            else
                write (url);
        }

        if (conflict)
            return juce::Result::fail ("This project changed elsewhere or could not be verified. Use Save As to keep your edits, then reopen the original.");
        if (saved && coordinationError == nil)
            return juce::Result::ok();
        const auto description = juce::String::fromUTF8 ((coordinationError != nil ? coordinationError : writeError).localizedDescription.UTF8String);
        return juce::Result::fail (description.isNotEmpty() ? description : "The project file could not be written.");
    }
}
