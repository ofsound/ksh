#pragma once
#include "../engine/KshMelodic.h"
#include <juce_core/juce_core.h>

namespace ksh
{
struct MelodicPreset
{
    MelodicPatch patch;
    juce::String name, author, description, created, modified;

    static juce::Result installFactory (const juce::File& local);
    static juce::Result removeFromFactory (const juce::File& local, const juce::File& file);
    static juce::Array<juce::File> files (const juce::File&);
    juce::Result read (const juce::File&, bool cloud = false);
    juce::Result write (const juce::File&, bool replace, bool cloud = false) const;
};
}
