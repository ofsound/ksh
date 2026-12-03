#include "KshScalePresetLibrary.h"

#if JUCE_MAC || JUCE_IOS || JUCE_LINUX || JUCE_BSD
 #include <unistd.h>
 #include <cerrno>
#endif

namespace ksh
{
    namespace
    {
        constexpr auto extension = ".kshscale";
        constexpr auto format = "ksh-scale";
        constexpr auto maximumBytes = 8192;
    }

    juce::File ScalePresetLibrary::defaultDirectory()
    {
        auto directory = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory);
       #if JUCE_MAC || JUCE_IOS
        directory = directory.getChildFile ("Application Support");
       #endif
        return directory.getChildFile ("ofsound").getChildFile ("KSH").getChildFile ("Scales");
    }

    juce::Array<juce::File> ScalePresetLibrary::files() const
    {
        auto presets = root.findChildFiles (juce::File::findFiles | juce::File::ignoreHiddenFiles, false, "*.kshscale");
        std::sort (presets.begin(), presets.end(), [] (const auto& a, const auto& b)
        {
            return a.getFileName().compareNatural (b.getFileName()) < 0;
        });
        return presets;
    }

    juce::Result ScalePresetLibrary::saveAs (const juce::String& name, const ScaleMapping& mapping) const
    {
        const auto title = name.trim();
        if (title.isEmpty())
            return juce::Result::fail ("Enter a scale name.");
        if (title.startsWithChar ('.') || title.endsWithChar ('.') || title.length() > 48
            || juce::File::createLegalFileName (title) != title)
            return juce::Result::fail ("Choose a name with up to 48 characters and no path separators.");

        if (root.createDirectory().failed())
            return juce::Result::fail ("The scale library is unavailable.");
        const auto destination = root.getChildFile (title + extension);
        const auto duplicate = juce::Result::fail ("A scale already uses that name.");
        if (destination.exists())
            return duplicate;

        const auto data = nlohmann::json { { "format", format }, { "v", 1 }, { "rows", scaleRowsToJson (mapping) } }.dump();
        juce::TemporaryFile staged (destination, juce::TemporaryFile::useHiddenFile);
        if (!staged.getFile().replaceWithData (data.data(), data.size()))
            return juce::Result::fail ("The scale preset could not be written.");

       #if JUCE_MAC || JUCE_IOS || JUCE_LINUX || JUCE_BSD
        // Publish a complete preset without replacing a preset saved by another instance.
        if (::link (staged.getFile().getFullPathName().toRawUTF8(), destination.getFullPathName().toRawUTF8()) == 0)
            return juce::Result::ok();
        if (errno == EEXIST)
            return duplicate;
       #else
        static juce::InterProcessLock publishLock ("ofsound.KSH.ScalePresetLibrary");
        const juce::InterProcessLock::ScopedLockType lock (publishLock);
        if (lock.isLocked())
        {
            if (destination.exists())
                return duplicate;
            if (staged.overwriteTargetFileWithTemporary())
                return juce::Result::ok();
        }
       #endif
        return juce::Result::fail ("The scale preset could not be saved.");
    }

    juce::Result ScalePresetLibrary::open (const juce::File& file, ScaleMapping& mapping) const
    {
        juce::FileInputStream stream (file);
        if (file.getParentDirectory() != root || !file.hasFileExtension (extension) || !stream.openedOk())
            return juce::Result::fail ("That scale preset is unavailable.");

        juce::MemoryBlock data;
        const auto size = stream.readIntoMemoryBlock (data, maximumBytes + 1);
        if (size > 0 && size <= maximumBytes)
        {
            const auto* begin = static_cast<const char*> (data.getData());
            const auto document = nlohmann::json::parse (begin, begin + size, nullptr, false);
            if (document.is_object() && document.contains ("format") && document["format"] == format
                && document.contains ("v") && document["v"].is_number_integer() && document["v"] == 1
                && document.contains ("rows"))
            {
                if (auto parsed = parseScaleRows (document["rows"]))
                {
                    mapping = *parsed;
                    return juce::Result::ok();
                }
            }
        }
        return juce::Result::fail ("That scale preset is damaged or needs a newer version of KSH.");
    }
}
