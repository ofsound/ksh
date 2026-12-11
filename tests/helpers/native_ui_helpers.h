#pragma once

#include <ui/KshPatternGrid.h>

namespace ksh::ui
{
    inline PatternGrid* findPatternGrid (juce::Component& editor)
    {
        if (auto* viewport = editor.findChildWithID ("patternGridViewport"))
            return dynamic_cast<PatternGrid*> (viewport->getChildComponent (0));
        return nullptr;
    }

    inline juce::Rectangle<int> gridBoundsInEditor (const PatternGrid& grid)
    {
        return grid.getParentComponent()->getBounds();
    }
}
