#pragma once

#include "../engine/KshScale.h"
#include <juce_core/juce_core.h>

namespace ksh
{
    class ScalePresetLibrary
    {
    public:
        explicit ScalePresetLibrary (juce::File directory = defaultDirectory()) : root (std::move (directory)) {}

        [[nodiscard]] juce::Array<juce::File> files() const;
        [[nodiscard]] juce::Result saveAs (const juce::String& name, const ScaleMapping&) const;
        [[nodiscard]] juce::Result open (const juce::File&, ScaleMapping&) const;

    private:
        static juce::File defaultDirectory();
        juce::File root;
    };
}
