#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace ksh
{
    juce::Rectangle<float> iosKeyboardFrame (const juce::Component&);
    juce::Rectangle<float> iosSafeArea (const juce::Component&);
}
