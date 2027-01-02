#include "KshIOSProjectLibrary.h"
#include "KshLibraryMigration.h"
#include "KshScalePresetLibrary.h"

#import <UIKit/UIKit.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#import <CommonCrypto/CommonDigest.h>
#include <cstdio>
#include <cerrno>

@interface KSHProjectPickerDelegate : NSObject <UIDocumentPickerDelegate>
@property (nonatomic, copy) void (^picked) (NSURL*);
@end
@implementation KSHProjectPickerDelegate
- (void)documentPicker:(UIDocumentPickerViewController*)controller didPickDocumentsAtURLs:(NSArray<NSURL*>*)urls
{
    (void) controller;
    if (self.picked) self.picked (urls.firstObject);
}
- (void)documentPickerWasCancelled:(UIDocumentPickerViewController*)controller
{
    (void) controller;
    if (self.picked) self.picked (nil);
}
@end

namespace ksh
{
namespace
{
   #if KSH_IOS_ICLOUD_ENABLED
    NSString* const containerID = @"iCloud.com.ofsound.ksh";
   #endif
    constexpr NSUInteger maximumProjectBytes = 16 * 1024 * 1024;
    NSString* ns (const juce::String& s) { return [NSString stringWithUTF8String:s.toRawUTF8()]; }
    juce::String string (NSString* s) { return s == nil ? juce::String() : juce::String::fromUTF8 (s.UTF8String); }
    juce::File file (NSURL* url) { return url == nil ? juce::File() : juce::File (string (url.path)); }
    NSURL* url (const juce::File& f) { return [NSURL fileURLWithPath:ns (f.getFullPathName())]; }
    juce::String digest (NSData* data)
    {
        if (data == nil) return {};
        unsigned char bytes[CC_SHA256_DIGEST_LENGTH];
        CC_SHA256 (data.bytes, static_cast<CC_LONG> (data.length), bytes);
        return juce::String::toHexString (bytes, CC_SHA256_DIGEST_LENGTH, 0);
    }
    NSData* bytes (const juce::MemoryBlock& data) { return [NSData dataWithBytes:data.getData() length:data.getSize()]; }
    juce::File projectsIn (const juce::File& root) { return root.getChildFile ("Projects"); }
    juce::File scalesIn (const juce::File& root) { return root.getChildFile ("Scales"); }
    juce::File colorsIn (const juce::File& root) { return root.getChildFile ("Colors"); }
    UIViewController* presenter (juce::Component& component)
    {
        auto* peer = component.getPeer();
        if (peer == nullptr) return nil;
        UIView* view = (__bridge UIView*) peer->getNativeHandle();
        auto* controller = view.window.rootViewController;
        while (controller.presentedViewController != nil)
            controller = controller.presentedViewController;
        return controller;
    }
    struct Access
    {
        NSURL* resource;
        bool active;
        explicit Access (NSURL* u) : resource (u), active ([u startAccessingSecurityScopedResource]) {}
        ~Access() { if (active) [resource stopAccessingSecurityScopedResource]; }
    };
}

struct IOSProjectLibrary::State : std::enable_shared_from_this<State>
{
    const juce::File privateRoot = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("KSH");
    const juce::File localRoot = [this]
    {
       #if KSH_IOS_APP_GROUP_ENABLED
        if (auto* group = [NSFileManager.defaultManager containerURLForSecurityApplicationGroupIdentifier:@"group.com.ofsound.ksh"])
            return file (group).getChildFile ("KSH");
       #endif
        return privateRoot;
    }();
    bool migrationFailed = false;
    juce::File cloudRoot;
    juce::Array<juce::File> cloudProjects, cloudScales, cloudColors;
    NSURL* currentURL = nil;
    NSURL* pendingURL = nil;
    juce::String baseline, pendingBaseline;
    NSMetadataQuery* query = nil;
    id gathered = nil, updated = nil, identityChanged = nil;
    UIDocumentPickerViewController* picker = nil;
    UIActivityViewController* activity = nil;
    KSHProjectPickerDelegate* delegate = nil;
    juce::File staging;
    dispatch_queue_t queue = dispatch_queue_create ("com.ofsound.ksh.projects", DISPATCH_QUEUE_SERIAL);
    Completion completion;
    bool ready = false;
    std::function<void()> whenReady;
    uint64_t generation = 0, discoveryGeneration = 0;

    ~State()
    {
        auto* centre = [NSNotificationCenter defaultCenter];
        if (gathered) [centre removeObserver:gathered];
        if (updated) [centre removeObserver:updated];
        if (identityChanged) [centre removeObserver:identityChanged];
        auto* oldQuery = query;
        dispatch_async (dispatch_get_main_queue(), ^{ [oldQuery stopQuery]; });
        staging.deleteRecursively();
    }

    void observeAccount()
    {
        std::weak_ptr<State> weak = shared_from_this();
        identityChanged = [[NSNotificationCenter defaultCenter] addObserverForName:NSUbiquityIdentityDidChangeNotification
            object:nil queue:[NSOperationQueue mainQueue] usingBlock:^(NSNotification*) {
                if (auto self = weak.lock())
                {
                    self->cancel();
                    self->currentURL = nil;
                    self->baseline.clear();
                    self->cloudRoot = juce::File();
                    self->cloudProjects.clear();
                    self->cloudScales.clear();
                    self->cloudColors.clear();
                    [self->query stopQuery];
                    auto* centre = [NSNotificationCenter defaultCenter];
                    if (self->gathered) [centre removeObserver:self->gathered];
                    if (self->updated) [centre removeObserver:self->updated];
                    self->gathered = self->updated = nil;
                    self->query = nil;
                    self->ready = false;
                    self->initialise();
                }
            }];
    }

    void cancel (bool notify = true)
    {
        ++generation;
        whenReady = {};
        if (!notify) completion = {};
        delegate.picked = nil;
        [picker dismissViewControllerAnimated:YES completion:nil];
        [activity dismissViewControllerAnimated:YES completion:nil];
        finish ({ {}, {}, {}, true });
    }

    void initialise()
    {
        auto self = shared_from_this();
        const auto discovery = ++discoveryGeneration;
        dispatch_async (queue, ^{
            const bool imported = self->localRoot == self->privateRoot
                || importPrivateLibrary (self->privateRoot, ScalePresetLibrary::defaultDirectory().getParentDirectory(),
                                         self->localRoot, string (NSBundle.mainBundle.bundleIdentifier));
            projectsIn (self->localRoot).createDirectory();
            scalesIn (self->localRoot).createDirectory();
            colorsIn (self->localRoot).createDirectory();
            juce::File cloud;
           #if KSH_IOS_ICLOUD_ENABLED
            auto* manager = [NSFileManager defaultManager];
            NSURL* root = [manager URLForUbiquityContainerIdentifier:containerID];
            NSURL* documents = [root URLByAppendingPathComponent:@"Documents" isDirectory:YES];
            if (documents != nil)
            {
                const auto folder = file (documents);
                const auto projects = projectsIn (folder).createDirectory();
                const auto scales = scalesIn (folder).createDirectory();
                if (projects.wasOk() && scales.wasOk()) cloud = folder;
                if (cloud != juce::File())
                {
                    colorsIn (cloud).createDirectory();
                    cloud.getChildFile ("Melodic").createDirectory();
                }
            }
           #endif
            dispatch_async (dispatch_get_main_queue(), ^{
                if (self->discoveryGeneration != discovery) return;
                self->migrationFailed = !imported;
                self->cloudRoot = cloud;
                self->ready = true;
               #if KSH_IOS_ICLOUD_ENABLED
                if (cloud != juce::File()) self->startQuery();
               #endif
                if (auto pending = std::exchange (self->whenReady, {})) pending();
            });
        });
    }

    void startQuery()
    {
        query = [[NSMetadataQuery alloc] init];
        query.searchScopes = @[NSMetadataQueryUbiquitousDocumentsScope];
        query.predicate = [NSPredicate predicateWithFormat:@"%K ENDSWITH[c] %@ OR %K ENDSWITH[c] %@ OR %K ENDSWITH[c] %@",
            NSMetadataItemFSNameKey, @".kshproject", NSMetadataItemFSNameKey, @".kshscale", NSMetadataItemFSNameKey, @".kshcolors"];
        std::weak_ptr<State> weak = shared_from_this();
        auto changed = ^(NSNotification*) {
            if (auto self = weak.lock())
            {
                [self->query disableUpdates];
                self->cloudProjects.clear();
                self->cloudScales.clear();
                self->cloudColors.clear();
                const auto scaleFolder = scalesIn (self->cloudRoot);
                const auto colorFolder = colorsIn (self->cloudRoot);
                for (NSMetadataItem* item in self->query.results)
                {
                    auto f = file ([item valueForAttribute:NSMetadataItemURLKey]);
                    if (f.hasFileExtension ("kshproject") && f.isAChildOf (self->cloudRoot)) self->cloudProjects.add (f);
                    else if (f.hasFileExtension ("kshscale") && f.getParentDirectory() == scaleFolder) self->cloudScales.add (f);
                    else if (f.hasFileExtension ("kshcolors") && f.getParentDirectory() == colorFolder) self->cloudColors.add (f);
                }
                [self->query enableUpdates];
            }
        };
        auto* centre = [NSNotificationCenter defaultCenter];
        gathered = [centre addObserverForName:NSMetadataQueryDidFinishGatheringNotification object:query queue:[NSOperationQueue mainQueue] usingBlock:changed];
        updated = [centre addObserverForName:NSMetadataQueryDidUpdateNotification object:query queue:[NSOperationQueue mainQueue] usingBlock:changed];
        [query startQuery];
    }

    bool begin (Completion done)
    {
        if (completion)
        {
            done ({ {}, {}, "A project operation is already open." });
            return false;
        }
        pendingURL = nil;
        pendingBaseline.clear();
        completion = std::move (done);
        ++generation;
        return true;
    }

    void finish (Result result)
    {
        delegate.picked = nil;
        delegate = nil;
        picker = nil;
        activity = nil;
        staging.deleteRecursively();
        staging = juce::File();
        if (auto done = std::exchange (completion, {})) done (std::move (result));
    }

    void performWhenReady (std::function<void()> action)
    {
        if (ready) action();
        else whenReady = std::move (action);
    }

    static Result readData (NSURL* selected, juce::String* fingerprint = nullptr)
    {
        Access access (selected);
        NSError* error = nil;
        NSNumber* ubiquitous = nil;
        [selected getResourceValue:&ubiquitous forKey:NSURLIsUbiquitousItemKey error:nil];
        if (ubiquitous.boolValue)
            [[NSFileManager defaultManager] startDownloadingUbiquitousItemAtURL:selected error:&error];
        __block NSData* data = nil;
        __block NSString* failure = nil;
        auto* coordinator = [[NSFileCoordinator alloc] initWithFilePresenter:nil];
        [coordinator coordinateReadingItemAtURL:selected options:0 error:&error byAccessor:^(NSURL* coordinated) {
            NSNumber* size = nil;
            [coordinated getResourceValue:&size forKey:NSURLFileSizeKey error:nil];
            if (size == nil || size.unsignedLongLongValue == 0 || size.unsignedLongLongValue > maximumProjectBytes)
                failure = @"The selected project is empty or too large.";
            else
                data = [NSData dataWithContentsOfURL:coordinated options:0 error:nil];
        }];
        Result result;
        result.file = file (selected);
        if (error != nil || data == nil)
            result.error = failure != nil ? string (failure) : "The project could not be downloaded or read. Check your connection and try again.";
        else
        {
            result.data = juce::MemoryBlock (data.bytes, data.length);
            if (fingerprint != nullptr)
                *fingerprint = digest (data);
        }
        return result;
    }

    void readURL (NSURL* selected)
    {
        auto self = shared_from_this();
        const auto operation = generation;
        dispatch_async (queue, ^{
            juce::String fingerprint;
            auto result = readData (selected, &fingerprint);
            dispatch_async (dispatch_get_main_queue(), ^{
                if (self->generation != operation) return;
                if (result.error.isEmpty())
                {
                    self->pendingURL = selected;
                    self->pendingBaseline = fingerprint;
                }
                self->finish (result);
            });
        });
    }

    void showOpenPicker (juce::Component& component)
    {
        auto* parent = presenter (component);
        if (parent == nil) { finish ({ {}, {}, "The Files picker could not be opened." }); return; }
        auto* type = [UTType typeWithIdentifier:@"com.ofsound.ksh.project"];
        picker = [[UIDocumentPickerViewController alloc] initForOpeningContentTypes:@[type != nil ? type : UTTypeData] asCopy:NO];
        picker.directoryURL = url (projectsIn (cloudRoot != juce::File() ? cloudRoot : localRoot));
        picker.allowsMultipleSelection = NO;
        delegate = [[KSHProjectPickerDelegate alloc] init];
        std::weak_ptr<State> weak = shared_from_this();
        delegate.picked = ^(NSURL* selected) {
            auto self = weak.lock();
            if (!self) return;
            if (selected == nil) { self->finish ({ {}, {}, {}, true }); return; }
            self->readURL (selected);
        };
        picker.delegate = delegate;
        [parent presentViewController:picker animated:YES completion:nil];
    }
};

IOSProjectLibrary::IOSProjectLibrary() : state (std::make_shared<State>())
{
   #if KSH_IOS_ICLOUD_ENABLED
    state->observeAccount();
   #endif
    state->initialise();
}
IOSProjectLibrary::~IOSProjectLibrary() = default;
juce::File IOSProjectLibrary::directory() const { return state->cloudRoot != juce::File() ? projectsIn (state->cloudRoot) : localDirectory(); }
juce::File IOSProjectLibrary::localDirectory() const { return projectsIn (state->localRoot); }
juce::String IOSProjectLibrary::localLabel (bool standalone) const
{
    if (state->migrationFailed) return "Import incomplete - reopen KSH to retry";
    if (state->localRoot != state->privateRoot) return "Shared on This Device / KSH";
    if (!standalone) return "Private to This AUv3 / KSH";
    return juce::SystemStats::getDeviceDescription().startsWithIgnoreCase ("iPhone") ? "On My iPhone / KSH" : "On My iPad / KSH";
}
juce::File IOSProjectLibrary::currentFile() const { return file (state->currentURL); }
bool IOSProjectLibrary::busy() const { return static_cast<bool> (state->completion); }
juce::Array<juce::File> IOSProjectLibrary::files (const juce::File& directory) const
{
    juce::Array<juce::File> result;
    for (const auto& f : state->cloudProjects)
        if (f.getParentDirectory() == directory) result.add (f);
    for (const auto& f : directory.findChildFiles (juce::File::findFiles | juce::File::ignoreHiddenFiles, false, "*.kshproject"))
        result.addIfNotAlreadyThere (f);
    return result;
}

juce::Result coordinatePresetAccess (const juce::File& target, bool writing,
                                                   const std::function<juce::Result (const juce::File&)>& access)
{
    auto* selected = url (target);
    if (!writing)
    {
        NSNumber* ubiquitous = nil;
        [selected getResourceValue:&ubiquitous forKey:NSURLIsUbiquitousItemKey error:nil];
        if (ubiquitous.boolValue)
            [[NSFileManager defaultManager] startDownloadingUbiquitousItemAtURL:selected error:nil];
    }
    auto* coordinator = [[NSFileCoordinator alloc] initWithFilePresenter:nil];
    __block auto result = juce::Result::fail (writing ? "The preset could not be saved."
                                                     : "The preset could not be downloaded or read.");
    NSError* error = nil;
    auto accessor = ^(NSURL* coordinated) { result = access (file (coordinated)); };
    if (writing)
        [coordinator coordinateWritingItemAtURL:selected options:0 error:&error byAccessor:accessor];
    else
        [coordinator coordinateReadingItemAtURL:selected options:0 error:&error byAccessor:accessor];
    return result;
}

bool IOSProjectLibrary::hasCloudScales() const { return state->cloudRoot != juce::File(); }

juce::Array<juce::File> IOSProjectLibrary::scaleFiles (bool cloud) const
{
    if (cloud && !hasCloudScales()) return {};
    const auto folder = scalesIn (cloud ? state->cloudRoot : state->localRoot);
    auto files = ScalePresetLibrary (folder).files();
    const auto additional = cloud ? state->cloudScales
        : state->localRoot == state->privateRoot || state->migrationFailed ? ScalePresetLibrary().files() : juce::Array<juce::File>();
    for (const auto& f : additional)
        files.addIfNotAlreadyThere (f);
    std::sort (files.begin(), files.end(), [] (const auto& a, const auto& b)
    {
        const auto order = a.getFileName().compareNatural (b.getFileName());
        return order == 0 ? a.getFullPathName() < b.getFullPathName() : order < 0;
    });
    return files;
}

void IOSProjectLibrary::openScale (const juce::File& selected, std::function<void (juce::Result, ScaleMapping)> done)
{
    const auto folder = selected.getParentDirectory();
    const bool cloud = hasCloudScales() && folder == scalesIn (state->cloudRoot);
    if (!cloud && folder != scalesIn (state->localRoot) && folder != ScalePresetLibrary::defaultDirectory())
    {
        done (juce::Result::fail ("That scale preset is unavailable."), {});
        return;
    }
    auto self = state;
    const auto discovery = self->discoveryGeneration;
    const auto source = selected;
    dispatch_async (self->queue, ^{
        ScaleMapping mapping {};
        const auto result = ScalePresetLibrary (folder).open (source, mapping);
        dispatch_async (dispatch_get_main_queue(), ^{
            if (cloud && self->discoveryGeneration != discovery)
                done (juce::Result::fail ("The iCloud account changed. Open the scale again."), {});
            else
                done (result, mapping);
        });
    });
}

void IOSProjectLibrary::saveScale (bool cloud, const juce::String& name, const ScaleMapping& mapping,
                                   std::function<void (juce::Result)> done)
{
    if (cloud && !hasCloudScales())
    {
        done (juce::Result::fail ("The iCloud scale folder is unavailable."));
        return;
    }
    auto self = state;
    const auto folder = scalesIn (cloud ? self->cloudRoot : self->localRoot);
    const auto discovery = self->discoveryGeneration;
    const auto title = name;
    const auto scale = mapping;
    dispatch_async (self->queue, ^{
        const auto result = ScalePresetLibrary (folder).saveAs (title, scale);
        dispatch_async (dispatch_get_main_queue(), ^{
            if (cloud && self->discoveryGeneration != discovery)
                done (juce::Result::fail ("The iCloud account changed. Check the scale folder before saving again."));
            else
                done (result);
        });
    });
}

juce::Array<juce::File> IOSProjectLibrary::colorFiles (bool cloud) const
{
    if (cloud && !hasCloudScales()) return {};
    auto files = ColorPresetLibrary (colorsIn (cloud ? state->cloudRoot : state->localRoot)).files();
    if (cloud)
        for (const auto& item : state->cloudColors)
            files.addIfNotAlreadyThere (item);
    std::sort (files.begin(), files.end(), [] (const auto& a, const auto& b) { return a.getFileName().compareNatural (b.getFileName()) < 0; });
    return files;
}

void IOSProjectLibrary::openColors (const juce::File& selected, std::function<void (juce::Result, ColorPreset)> done)
{
    auto self = state;
    const auto file = selected;
    const auto folder = file.getParentDirectory();
    const bool cloud = hasCloudScales() && folder == colorsIn (self->cloudRoot);
    if (!cloud && folder != colorsIn (self->localRoot))
    {
        done (juce::Result::fail ("That color scheme is unavailable."), {});
        return;
    }
    const auto discovery = self->discoveryGeneration;
    dispatch_async (self->queue, ^{
        ColorPreset preset;
        const auto result = ColorPresetLibrary (folder, true).open (file, preset);
        dispatch_async (dispatch_get_main_queue(), ^{
            if (cloud && self->discoveryGeneration != discovery)
                done (juce::Result::fail ("The iCloud account changed. Open the color scheme again."), {});
            else
                done (result, preset);
        });
    });
}

void IOSProjectLibrary::saveColors (bool cloud, const juce::String& name, const ColorPreset& colors,
                                   std::function<void (juce::Result)> done)
{
    if (cloud && !hasCloudScales())
    {
        done (juce::Result::fail ("The iCloud Colors folder is unavailable."));
        return;
    }
    auto self = state;
    const auto folder = colorsIn (cloud ? self->cloudRoot : self->localRoot);
    const auto discovery = self->discoveryGeneration;
    const auto title = name;
    const auto preset = colors;
    dispatch_async (self->queue, ^{
        const auto result = ColorPresetLibrary (folder, true).saveAs (title, preset);
        dispatch_async (dispatch_get_main_queue(), ^{
            if (cloud && self->discoveryGeneration != discovery)
                done (juce::Result::fail ("The iCloud account changed. Check the Colors folder before saving again."));
            else
                done (result);
        });
    });
}

void IOSProjectLibrary::cancel (bool notify) { state->cancel (notify); }
void IOSProjectLibrary::acceptFile (const juce::File& accepted)
{
    // Only the editor can accept a fully validated load or a save of the same document epoch.
    if (state->pendingURL != nil && file (state->pendingURL) == accepted)
    {
        state->currentURL = state->pendingURL;
        state->baseline = state->pendingBaseline;
        state->pendingURL = nil;
        state->pendingBaseline.clear();
    }
}
void IOSProjectLibrary::chooseOpen (juce::Component& component, Completion done)
{
    if (!state->begin (std::move (done))) return;
    auto self = state;
    juce::Component::SafePointer<juce::Component> safe (&component);
    state->performWhenReady ([self, safe] {
        if (safe == nullptr) self->finish ({ {}, {}, {}, true });
        else self->showOpenPicker (*safe);
    });
}
void IOSProjectLibrary::read (const juce::File& f, Completion done)
{
    if (state->begin (std::move (done)))
        state->readURL (file (state->currentURL) == f ? state->currentURL : url (f));
}
void IOSProjectLibrary::readPreview (const juce::File& f, Completion done)
{
    auto* selected = file (state->currentURL) == f ? state->currentURL : url (f);
    dispatch_async (dispatch_get_global_queue (QOS_CLASS_UTILITY, 0), ^{
        auto result = State::readData (selected);
        dispatch_async (dispatch_get_main_queue(), ^{ done (result); });
    });
}
void IOSProjectLibrary::save (const juce::File& f, juce::MemoryBlock data, bool createOnly, Completion done)
{
    if (!state->begin (std::move (done))) return;
    auto self = state;
    auto* payload = bytes (data);
    if (!createOnly && (file (state->currentURL) != f || state->baseline.isEmpty()))
    {
        state->finish ({ {}, {}, "Reopen this project before saving, or use Save As to keep a copy." });
        return;
    }
    auto* selected = createOnly ? url (f) : state->currentURL;
    const auto expected = state->baseline;
    const auto operation = state->generation;
    const bool local = f.isAChildOf (state->localRoot) && state->localRoot == state->privateRoot;
    const auto destination = f;
    dispatch_async (state->queue, ^{
        Result result;
        result.file = destination;
        if (createOnly)
            result.error = destination.getParentDirectory().createDirectory().getErrorMessage();
        __block bool saved = false;
        __block juce::String failure;
        auto write = ^(NSURL* target) {
            if (createOnly)
            {
                const auto targetFile = file (target);
                juce::TemporaryFile temporary (targetFile);
                const auto& staged = temporary.getFile();
                if (![payload writeToURL:url (staged) options:0 error:nil])
                    return;
                saved = ::renamex_np (staged.getFullPathName().toRawUTF8(), targetFile.getFullPathName().toRawUTF8(), RENAME_EXCL) == 0;
                if (!saved && errno == EEXIST)
                    failure = "That project name is already in use.";
                return;
            }
            NSNumber* size = nil;
            [target getResourceValue:&size forKey:NSURLFileSizeKey error:nil];
            auto* previous = size != nil && size.unsignedLongLongValue <= maximumProjectBytes
                               ? [NSData dataWithContentsOfURL:target options:0 error:nil] : nil;
            if ((!local && [NSFileVersion unresolvedConflictVersionsOfItemAtURL:target].count > 0) || digest (previous) != expected)
            {
                failure = "This project changed on another device or app. Use Save As to keep your edits, then reopen the original.";
                return;
            }
            saved = [payload writeToURL:target options:NSDataWritingAtomic error:nil];
        };
        if (result.error.isEmpty())
        {
            NSError* error = nil;
            if (local)
                write (selected);
            else
            {
                Access access (selected);
                auto* coordinator = [[NSFileCoordinator alloc] initWithFilePresenter:nil];
                const auto options = createOnly ? NSFileCoordinatorWritingOptions (0) : NSFileCoordinatorWritingForReplacing;
                [coordinator coordinateWritingItemAtURL:selected options:options error:&error byAccessor:write];
            }
            if (!saved)
                result.error = failure.isNotEmpty() ? failure
                    : error != nil ? string (error.localizedDescription) : "The project could not be saved. Check file access or use Save As.";
        }
        dispatch_async (dispatch_get_main_queue(), ^{
            if (self->generation != operation) return;
            if (result.error.isEmpty())
            {
                self->pendingURL = selected;
                self->pendingBaseline = digest (payload);
            }
            self->finish (result);
        });
    });
}
void IOSProjectLibrary::share (juce::Component& component, const juce::String& name, juce::MemoryBlock data, Completion done)
{
    if (!state->begin (std::move (done))) return;
    auto* parent = presenter (component);
    if (parent == nil) { state->finish ({ {}, {}, "The share sheet could not be opened." }); return; }
    state->staging = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("KSH-share", {}, false);
    auto staged = state->staging.getChildFile (juce::File::createLegalFileName (name).isEmpty() ? "Untitled Project" : juce::File::createLegalFileName (name)).withFileExtension ("kshproject");
    if (state->staging.createDirectory().failed() || !staged.replaceWithData (data.getData(), data.getSize()))
    { state->finish ({ {}, {}, "The project copy could not be written." }); return; }
    state->activity = [[UIActivityViewController alloc] initWithActivityItems:@[url (staged)] applicationActivities:nil];
    state->activity.popoverPresentationController.sourceView = parent.view;
    state->activity.popoverPresentationController.sourceRect = CGRectMake (parent.view.bounds.size.width / 2, parent.view.bounds.size.height / 2, 1, 1);
    std::weak_ptr<State> weak = state;
    const auto operation = state->generation;
    state->activity.completionWithItemsHandler = ^(UIActivityType, BOOL completed, NSArray*, NSError* error) {
        if (auto self = weak.lock(); self && self->generation == operation)
            self->finish ({ {}, {}, string (error.localizedDescription), !completed && error == nil });
    };
    [parent presentViewController:state->activity animated:YES completion:nil];
}
void IOSProjectLibrary::restoreAccess (const juce::PropertySet& settings)
{
    juce::MemoryBlock bookmark;
    if (!bookmark.fromBase64Encoding (settings.getValue ("projectBookmark"))) return;
    BOOL stale = NO;
    auto* restored = [NSURL URLByResolvingBookmarkData:bytes (bookmark) options:0 relativeToURL:nil bookmarkDataIsStale:&stale error:nil];
    // Never resume saving to an obsolete private copy after switching libraries.
    // A collision may have changed its imported name, so require Save As.
    if (state->localRoot != state->privateRoot && file (restored).isAChildOf (state->privateRoot)) return;
    if (restored != nil)
    {
        state->currentURL = restored;
        state->baseline = settings.getValue ("projectContentDigest");
    }
}
void IOSProjectLibrary::saveAccess (juce::PropertySet& settings) const
{
    Access access (state->currentURL);
    auto* bookmark = [state->currentURL bookmarkDataWithOptions:0 includingResourceValuesForKeys:nil relativeToURL:nil error:nil];
    settings.setValue ("projectBookmark", bookmark == nil ? juce::String() : juce::MemoryBlock (bookmark.bytes, bookmark.length).toBase64Encoding());
    settings.setValue ("projectContentDigest", state->baseline);
}
}
