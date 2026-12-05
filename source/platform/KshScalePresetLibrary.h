#pragma once

#include "../engine/KshScale.h"
#include <juce_graphics/juce_graphics.h>

namespace ksh
{
   #if JUCE_IOS || JUCE_MAC
    juce::Result coordinatePresetAccess (const juce::File&, bool writing,
                                         const std::function<juce::Result (const juce::File&)>&);
   #endif

    class ScalePresetLibrary
    {
    public:
        explicit ScalePresetLibrary (juce::File directory = defaultDirectory()) : root (std::move (directory)) {}

        [[nodiscard]] juce::Array<juce::File> files() const;
        [[nodiscard]] juce::Result saveAs (const juce::String& name, const ScaleMapping&) const;
        [[nodiscard]] juce::Result open (const juce::File&, ScaleMapping&) const;
        static juce::File defaultDirectory();

    private:
        static juce::Result readPreset (const juce::File&, ScaleMapping&);
        juce::File root;
    };

    struct ColorPreset
    {
        bool blue = true;
        std::array<std::optional<juce::Colour>, 2> accents;
        int backgroundBrightness = 0, backgroundTint = 0, textBrightness = 0;
        std::array<juce::Colour, Constants::maxChannels> tracks;
        bool operator== (const ColorPreset&) const = default;
    };

    class ColorPresetLibrary
    {
    public:
        explicit ColorPresetLibrary (juce::File directory, bool coordinate = false)
            : root (std::move (directory)), coordinated (coordinate) {}
        juce::Array<juce::File> files() const;
        juce::Result saveAs (const juce::String& name, const ColorPreset&) const;
        juce::Result open (const juce::File&, ColorPreset&) const;
        static juce::File defaultDirectory() { return ScalePresetLibrary::defaultDirectory().getSiblingFile ("Colors"); }
    private:
        juce::File root;
        [[maybe_unused]] bool coordinated;
    };
}
