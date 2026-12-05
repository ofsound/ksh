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
        static juce::File defaultDirectory();

    private:
       #if JUCE_IOS
        static juce::Result coordinateAccess (const juce::File&, bool writing,
                                              const std::function<juce::Result (const juce::File&)>&);
       #endif
        static juce::Result readPreset (const juce::File&, ScaleMapping&);
        juce::File root;
    };
}
