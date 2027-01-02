#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#if JUCE_IOS
#include "../engine/KshScale.h"
#include "KshScalePresetLibrary.h"

namespace ksh
{
    // Message-thread API. Cloud discovery and coordinated file IO run off the audio thread.
    // The processor owns this object so closing an AUv3 editor retains document access.
    class IOSProjectLibrary
    {
    public:
        struct Result
        {
            juce::File file;
            juce::MemoryBlock data;
            juce::String error;
            bool cancelled = false;
        };
        using Completion = std::function<void (Result)>;
        IOSProjectLibrary();
        ~IOSProjectLibrary();
        juce::File directory() const;
        juce::File localDirectory() const;
        juce::String localLabel (bool standalone) const;
        juce::File currentFile() const;
        juce::Array<juce::File> files (const juce::File& directory) const;
        bool busy() const;
        void cancel (bool notify = true);
        void acceptFile (const juce::File&);
        void chooseOpen (juce::Component&, Completion);
        void read (const juce::File&, Completion);
        void readPreview (const juce::File&, Completion);
        void save (const juce::File&, juce::MemoryBlock, bool createOnly, Completion);
        void share (juce::Component&, const juce::String& name, juce::MemoryBlock, Completion);
        void restoreAccess (const juce::PropertySet&);
        void saveAccess (juce::PropertySet&) const;
        bool hasCloudScales() const;
        juce::Array<juce::File> scaleFiles (bool cloud) const;
        void openScale (const juce::File&, std::function<void (juce::Result, ScaleMapping)>);
        void saveScale (bool cloud, const juce::String& name, const ScaleMapping&, std::function<void (juce::Result)>);
        juce::Array<juce::File> colorFiles (bool cloud) const;
        void openColors (const juce::File&, std::function<void (juce::Result, ColorPreset)>);
        void saveColors (bool cloud, const juce::String&, const ColorPreset&, std::function<void (juce::Result)>);

    private:
        struct State;
        std::shared_ptr<State> state;
    };
}
#endif
