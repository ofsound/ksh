#pragma once
#include "KshProjectBrowser.h"
#include "KshSoundControls.h"
#include "../platform/KshMelodicPreset.h"

namespace ksh::ui
{
class MelodicView final : public juce::Component
{
public:
    MelodicView (EditorController&, juce::PropertiesFile&);
    ~MelodicView() override;
    void open();
    void sync();
    void resized() override;
    void paint (juce::Graphics&) override;
    void visibilityChanged() override;
    bool keyPressed (const juce::KeyPress&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    juce::Rectangle<float> envelopeBounds() const { return envelope; }
    juce::Rectangle<float> spectrumBounds() const { return spectrum; }
    bool browsing() const { return browser.isVisible(); }
    std::function<void(bool)> onVisibility;

private:
    EditorController& controller;
    ProjectBrowser browser;
    juce::TextButton power { "Melodic" }, undo, redo, presets, load { "Load" }, save { "Save" }, done { "Done" };
    ChoiceList factoryList { presets };
    juce::TextButton solo { "Solo" };
    std::array<juce::TextButton, 4> pitchButtons;
    std::array<juce::Rectangle<int>, 2> pitchLabels;
    std::array<SoundDial, 8> dials;
    juce::Rectangle<float> envelope, envelopeTabs, envelopeValues;
    bool showingSlopes = false;
    struct EnvelopeDrag
    {
        int pointer, handle;
        MelodicPatch original;
        bool readout;
    };
    std::optional<EnvelopeDrag> envelopeDrag;
    void paintEnvelope (juce::Graphics&);
    void editEnvelope (const juce::MouseEvent&);
    juce::Rectangle<float> spectrum;
    std::optional<int> xyPointer;
    juce::File current, lastFolder;
    MelodicPreset selected;
    uint64_t epoch = 0;
    void apply (MelodicSettings, const juce::String&);
    void factoryMenu();
    void browse (bool);
};
}
