#pragma once
#include <juce_core/juce_core.h>
#include <cerrno>
#include <cstdio>

#if JUCE_IOS || JUCE_MAC
namespace ksh
{
// Publish exclusively. A retry after termination or a concurrent AUv3
// instance must never replace a project or preset.
inline bool importLibraryFolder (const juce::File& source, const juce::File& destination)
{
    if (source.isSymbolicLink() || !source.exists()) return true;
    if (destination.isSymbolicLink() || !source.isDirectory() || destination.createDirectory().failed())
        return false;

    bool complete = true;
    for (const auto& item : source.findChildFiles (juce::File::findFilesAndDirectories, false))
    {
        if (item.isSymbolicLink()) continue;
        const auto target = destination.getChildFile (item.getFileName());
        if (item.isDirectory())
        {
            complete &= importLibraryFolder (item, target);
            continue;
        }
        if (!item.hasFileExtension (".kshproject;.kshmelodic;.kshscale;.kshcolors") && item.getFileName() != ".factory-v1")
            continue;

        juce::TemporaryFile staged (target);
        if (!item.copyFileTo (staged.getFile()))
        {
            complete = false;
            continue;
        }
        for (int suffix = 0;; ++suffix)
        {
            const auto candidate = suffix == 0 ? target : destination.getChildFile (
                item.getFileNameWithoutExtension() + " (Imported " + juce::String (suffix) + ")" + item.getFileExtension());
            if (::renamex_np (staged.getFile().getFullPathName().toRawUTF8(), candidate.getFullPathName().toRawUTF8(), RENAME_EXCL) == 0)
                break;
            if (errno != EEXIST)
            {
                complete = false;
                break;
            }
            if (!candidate.isSymbolicLink() && candidate.existsAsFile() && candidate.hasIdenticalContentTo (staged.getFile()))
                break;
        }
    }
    return complete;
}

inline bool importPrivateLibrary (const juce::File& documents, const juce::File& support,
                                  const juce::File& shared, const juce::String& bundle)
{
    const auto receipt = shared.getChildFile (".imported-" + bundle + "-v1");
    if (receipt.existsAsFile()) return true;
    if (shared.createDirectory().failed() || !importLibraryFolder (documents, shared)) return false;
    for (const auto* folder : { "Scales", "Colors" })
        if (!importLibraryFolder (support.getChildFile (folder), shared.getChildFile (folder))) return false;
    return receipt.create().wasOk();
}
}
#endif
