#include "KshMelodicPreset.h"
#include <BinaryData.h>
#include "KshScalePresetLibrary.h"

#if JUCE_IOS || JUCE_MAC
 #include <stdio.h>
#endif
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

        juce::Result publishPreset (const juce::File& destination, const std::string& data, const juce::String& kind)
        {
            const auto duplicate = juce::Result::fail ("A " + kind + " already uses that name.");
            if (destination.exists())
                return duplicate;

            juce::TemporaryFile staged (destination, juce::TemporaryFile::useHiddenFile);
            if (!staged.getFile().replaceWithData (data.data(), data.size()))
                return juce::Result::fail ("The " + kind + " preset could not be written.");

           #if JUCE_MAC || JUCE_IOS || JUCE_LINUX || JUCE_BSD
            // Publish a complete preset without replacing one saved by another instance.
            const auto from = staged.getFile().getFullPathName();
            const auto to = destination.getFullPathName();
           #if JUCE_IOS || JUCE_MAC
            const auto published = ::renamex_np (from.toRawUTF8(), to.toRawUTF8(), RENAME_EXCL);
           #else
            const auto published = ::link (from.toRawUTF8(), to.toRawUTF8());
           #endif
            if (published == 0)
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
            return juce::Result::fail ("The " + kind + " preset could not be saved.");
        }

        juce::Array<juce::File> presetFiles (const juce::File& root, const juce::String& pattern)
        {
            auto files = root.findChildFiles (juce::File::findFiles | juce::File::ignoreHiddenFiles, false, pattern);
            std::sort (files.begin(), files.end(), [] (const auto& a, const auto& b)
            {
                return a.getFileName().compareNatural (b.getFileName()) < 0;
            });
            return files;
        }

        nlohmann::json readPresetDocument (const juce::File& file)
        {
            juce::FileInputStream stream (file);
            juce::MemoryBlock data;
            const auto size = stream.openedOk() ? stream.readIntoMemoryBlock (data, maximumBytes + 1) : 0;
            if (size <= 0 || size > maximumBytes)
                return {};
            const auto* begin = static_cast<const char*> (data.getData());
            return nlohmann::json::parse (begin, begin + size, nullptr, false);
        }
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
        return presetFiles (root, "*.kshscale");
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
        const auto data = nlohmann::json { { "format", format }, { "v", 1 }, { "rows", scaleTracksToJson (mapping) } }.dump();
       #if JUCE_IOS
        return coordinatePresetAccess (destination, true, [&] (const auto& target) { return publishPreset (target, data, "scale"); });
       #else
        return publishPreset (destination, data, "scale");
       #endif
    }

    juce::Result ScalePresetLibrary::open (const juce::File& file, ScaleMapping& mapping) const
    {
        if (file.getParentDirectory() != root || !file.hasFileExtension (extension))
            return juce::Result::fail ("That scale preset is unavailable.");
       #if JUCE_IOS
        return coordinatePresetAccess (file, false, [&] (const auto& source) { return readPreset (source, mapping); });
       #else
        return readPreset (file, mapping);
       #endif
    }

    juce::Result ScalePresetLibrary::readPreset (const juce::File& file, ScaleMapping& mapping)
    {
        if (!file.existsAsFile())
            return juce::Result::fail ("That scale preset is unavailable.");
        const auto document = readPresetDocument (file);
        if (document.is_object() && document.contains ("format") && document["format"] == format
            && document.contains ("v") && document["v"].is_number_integer() && document["v"] == 1
            && document.contains ("rows"))
        {
            if (auto parsed = parseScaleTracks (document["rows"]))
            {
                mapping = *parsed;
                return juce::Result::ok();
            }
        }
        return juce::Result::fail ("That scale preset is damaged or needs a newer version of KSH.");
    }

    juce::Array<juce::File> ColorPresetLibrary::files() const { return presetFiles (root, "*.kshcolors"); }

    juce::Result ColorPresetLibrary::saveAs (const juce::String& name, const ColorPreset& colors) const
    {
        const auto title = name.trim();
        if (title.isEmpty() || title.startsWithChar ('.') || title.endsWithChar ('.') || title.length() > 48
            || juce::File::createLegalFileName (title) != title)
            return juce::Result::fail ("Enter a name with up to 48 characters and no path separators.");
        if (root.createDirectory().failed())
            return juce::Result::fail ("The Colors folder is unavailable.");
        auto accents = nlohmann::json::array();
        for (const auto& accent : colors.accents)
            accents.push_back (accent ? nlohmann::json (accent->getARGB()) : nlohmann::json (nullptr));
        auto tracks = nlohmann::json::array();
        for (const auto color : colors.tracks)
            tracks.push_back (color.getARGB());
        const auto data = nlohmann::json {
            { "format", "ksh-colors" }, { "v", 1 }, { "blue", colors.blue },
            { "backgroundBrightness", colors.backgroundBrightness }, { "backgroundTint", colors.backgroundTint },
            { "textBrightness", colors.textBrightness }, { "accents", accents }, { "tracks", tracks }
        }.dump();
        const auto destination = root.getChildFile (title + ".kshcolors");
       #if JUCE_IOS || JUCE_MAC
        if (coordinated)
            return coordinatePresetAccess (destination, true, [&] (const auto& target) { return publishPreset (target, data, "color scheme"); });
       #endif
        return publishPreset (destination, data, "color scheme");
    }

    juce::Result ColorPresetLibrary::open (const juce::File& file, ColorPreset& colors) const
    {
        if (file.getParentDirectory() != root || !file.hasFileExtension (".kshcolors"))
            return juce::Result::fail ("That color scheme is unavailable.");
        const auto read = [&colors] (const juce::File& source)
        {
            const auto doc = readPresetDocument (source);
            const auto invalid = juce::Result::fail ("That color scheme is damaged or needs a newer version of KSH.");
            if (!doc.is_object() || !doc.contains ("format") || doc["format"] != "ksh-colors"
                || !doc.contains ("v") || !doc["v"].is_number_integer() || doc["v"] != 1
                || !doc.contains ("blue") || !doc["blue"].is_boolean())
                return invalid;
            ColorPreset preset;
            const auto integer = [&doc] (const char* key, int low, int high, int& value)
            {
                const auto entry = doc.find (key);
                if (entry == doc.end() || !entry->is_number_integer()
                    || (entry->is_number_unsigned() ? entry->get<uint64_t>() > static_cast<uint64_t> (high) : *entry < low || *entry > high))
                    return false;
                value = entry->get<int>();
                return true;
            };
            if (!integer ("backgroundBrightness", -100, 100, preset.backgroundBrightness)
                || !integer ("backgroundTint", -100, 100, preset.backgroundTint)
                || !integer ("textBrightness", -40, 100, preset.textBrightness))
                return invalid;
            const auto accents = doc.find ("accents"), tracks = doc.find ("tracks");
            if (accents == doc.end() || !accents->is_array() || accents->size() != preset.accents.size()
                || tracks == doc.end() || !tracks->is_array() || tracks->size() != preset.tracks.size())
                return invalid;
            const auto color = [] (const nlohmann::json& value) -> std::optional<juce::Colour>
            {
                if (!value.is_number_unsigned() || value > 0xffffffffu)
                    return {};
                return juce::Colour (value.get<juce::uint32>()).withAlpha (1.0f);
            };
            for (size_t i = 0; i < preset.accents.size(); ++i)
                if (!(*accents)[i].is_null())
                {
                    preset.accents[i] = color ((*accents)[i]);
                    if (!preset.accents[i])
                        return invalid;
                }
            for (size_t i = 0; i < preset.tracks.size(); ++i)
                if (const auto track = color ((*tracks)[i]))
                    preset.tracks[i] = *track;
                else
                    return invalid;
            preset.blue = doc["blue"].get<bool>();
            colors = preset;
            return juce::Result::ok();
        };
       #if JUCE_IOS || JUCE_MAC
        if (coordinated)
            return coordinatePresetAccess (file, false, read);
       #endif
        return read (file);
    }
}

namespace ksh
{
    juce::Result MelodicPreset::installFactory (const juce::File& local)
    {
        // Keep the marker outside Factory so removing the entire bank also sticks.
        const auto installed = local.getChildFile (".factory-v1");
        const auto bank = local.getChildFile ("Factory");
        if (bank.isSymbolicLink()) return juce::Result::fail ("Factory must be a local folder.");
        if (installed.existsAsFile()) return juce::Result::ok();
        if (auto result = bank.createDirectory(); result.failed()) return result;
        int count = 0;
        for (int i = 0; i < BinaryData::namedResourceListSize; ++i)
        {
            const juce::String name (BinaryData::originalFilenames[i]);
            if (!name.endsWithIgnoreCase (".kshmelodic")) continue;
            ++count;
            const auto file = bank.getChildFile (name);
            if (file.exists() || file.isSymbolicLink()) continue;
            int size = 0;
            const auto* data = BinaryData::getNamedResource (BinaryData::namedResourceList[i], size);
            if (!data || size <= 0 || size > maximumBytes)
                return juce::Result::fail ("Unable to read the factory bank.");
            // Exclusive publication protects user edits and concurrent plugin instances.
            const auto result = publishPreset (file, std::string (data, static_cast<size_t> (size)), "Melodic");
            if (result.failed() && !file.existsAsFile()) return result;
        }
        if (!count) return juce::Result::fail ("No factory sounds were bundled.");
        const auto result = publishPreset (installed, "1", "Factory");
        return installed.existsAsFile() ? juce::Result::ok() : result;
    }

    juce::Result MelodicPreset::removeFromFactory (const juce::File& local, const juce::File& file)
    {
        const auto bank = local.getChildFile ("Factory");
        const auto removed = local.getChildFile ("Removed");
        if (file.getParentDirectory() != bank || !file.hasFileExtension (".kshmelodic")
            || bank.isSymbolicLink() || removed.isSymbolicLink() || file.isSymbolicLink() || !file.existsAsFile())
            return juce::Result::fail ("Choose a local factory sound.");
        if (auto result = removed.createDirectory(); result.failed()) return result;
        const auto destination = removed.getNonexistentChildFile (file.getFileNameWithoutExtension(), ".kshmelodic");
       #if JUCE_MAC || JUCE_IOS
        if (::renamex_np (file.getFullPathName().toRawUTF8(), destination.getFullPathName().toRawUTF8(), RENAME_EXCL) == 0)
       #else
        if (file.moveFileTo (destination))
       #endif
            return juce::Result::ok();
        return juce::Result::fail ("Could not move the sound to Removed.");
    }

    juce::Array<juce::File> MelodicPreset::files (const juce::File& folder)
    {
        return presetFiles (folder, "*.kshmelodic");
    }

    juce::Result MelodicPreset::read (const juce::File& file, [[maybe_unused]] bool cloud)
    {
        if (!file.hasFileExtension (".kshmelodic") || file.isSymbolicLink())
            return juce::Result::fail ("Choose a KSH Melodic preset.");
        const auto load = [this] (const juce::File& source)
        {
            const auto data = readPresetDocument (source);
            const auto invalid = juce::Result::fail ("Invalid or unsupported Melodic preset.");
            if (!data.is_object() || !data.contains ("format") || data["format"] != "ksh-melodic"
                || !data.contains ("v") || !data["v"].is_number_integer() || data["v"] != 1 || !data.contains ("patch"))
                return invalid;
            const auto sound = MelodicPatch::fromDocument (data);
            if (!sound)
                return invalid;
            for (const auto* field : { "name", "author", "description", "created", "modified" })
                if (!data.contains (field) || !data[field].is_string())
                    return invalid;
            const auto field = [&] (const char* key) { return juce::String::fromUTF8 (data[key].get_ref<const std::string&>().c_str()); };
            *this = { *sound, field ("name"), field ("author"), field ("description"), field ("created"), field ("modified") };
            return juce::Result::ok();
        };
       #if JUCE_MAC || JUCE_IOS
        if (cloud) return coordinatePresetAccess (file, false, load);
       #endif
        return load (file);
    }

    juce::Result MelodicPreset::write (const juce::File& file, bool replace, [[maybe_unused]] bool cloud) const
    {
        if (!file.hasFileExtension (".kshmelodic") || file.isSymbolicLink() || name.trim().isEmpty())
            return juce::Result::fail ("Choose a valid Melodic preset name.");
        nlohmann::json document {
            { "format", "ksh-melodic" }, { "v", 1 }, { "patch", patch.values }, { "filterTime", patch.filterTimeIndex },
            { "name", name.toStdString() }, { "author", author.toStdString() }, { "description", description.toStdString() },
            { "created", created.toStdString() }, { "modified", modified.toStdString() }
        };
        patch.writeFine (document);
        const auto data = document.dump();
        if (data.size() > maximumBytes)
            return juce::Result::fail ("Shorten the preset description.");
        if (auto result = file.getParentDirectory().createDirectory(); result.failed())
            return result;
        const auto save = [&] (const juce::File& target)
        {
            if (!replace || !target.exists())
                return publishPreset (target, data, "Melodic");
            if (!target.isSymbolicLink() && target.replaceWithData (data.data(), data.size()))
                return juce::Result::ok();
            return juce::Result::fail ("Unable to update this preset.");
        };
       #if JUCE_MAC || JUCE_IOS
        if (cloud) return coordinatePresetAccess (file, true, save);
       #endif
        return save (file);
    }
}
