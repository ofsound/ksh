#pragma once

#include "../source/platform/StandaloneSync.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace ksh
{
    class StandaloneLink : public StandaloneSync
       #if !JUCE_IOS
        , public LinkControls
       #endif
    {
    public:
        static std::unique_ptr<StandaloneLink> create (double initialTempo, juce::PropertySet*);
       #if JUCE_IOS
        virtual void openSettings (juce::Component& anchor) = 0;
       #endif
        virtual void setForeground (bool) = 0;
        virtual void setOutputLatency (double seconds) = 0;
    };
}
