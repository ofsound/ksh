#pragma once

#include "KshLayout.h"
#include "KshStyle.h"
#include "../platform/KshScalePresetLibrary.h"

namespace ksh::ui
{
    class ScaleInspector : public juce::Component
    {
    public:
        explicit ScaleInspector (EditorController&);

        std::function<void()> onDismiss;
        std::function<void (const ScaleMapping&, const juce::String&, bool preset)> onApply;
        // Empty means the original all-tracks inspector.
        juce::Range<int> trackRange;
        void reset();
        void sync();
        bool isPresetMenuTarget (const juce::Component*) const;
        void setAreas (juce::Rectangle<int> inspectorBounds, juce::Rectangle<int> compactFormBounds = {}, bool wide = false);
        void resized() override;
        void paint (juce::Graphics&) override;
        bool keyPressed (const juce::KeyPress&) override;

    private:
        void showFactoryPresets();
        void showUserPresets();
        void showMenu (juce::PopupMenu&, juce::TextButton&, std::function<void (int)>);
        void setSaving (bool);
        void savePreset();
        void openPreset (const juce::File&);
        void transpose (int);
        void apply (const ScaleMapping&, const juce::String& action, bool preset);
        void setStatus (const juce::String&, bool error = false);

        EditorController& controller;
       #if JUCE_IOS
        juce::TextButton saveLocation { "On This Device" };
        bool saveToCloud = false;
        uint64_t presetRequest = 0;
       #else
        ScalePresetLibrary library;
       #endif
        static constexpr std::array offsets { -12, -1, 1, 12 };
        std::array<juce::TextButton, offsets.size()> transposes;
        juce::TextButton factory { "Custom" }, open { "OPEN" }, saveAs { "SAVE AS" },
                         save { "SAVE" }, cancel { "Cancel" };
        juce::TextEditor name;
        juce::Label status;
        juce::TimedCallback saveFlash { [this] { saveFlash.stopTimer(); saveAs.setButtonText ("SAVE AS"); } };
        juce::Rectangle<int> inspectorArea, compactFormArea, caption, presetsCaption, transposeCaption;
        bool saving = false, wideMode = false;
        uint64_t saveEpoch = 0, menuGeneration = 0;
        uint64_t namedScaleEpoch = 0;
        std::optional<std::pair<juce::String, ScaleMapping>> namedScale;
    };
}
