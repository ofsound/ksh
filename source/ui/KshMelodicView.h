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
    void bindDials (const std::function<void (SoundDial&, int)>&);
    void setBackVisible (bool visible) { back.setVisible (visible); }
    void sync();
    void updatePlayback (bool force = false);
    void resized() override;
    void paint (juce::Graphics&) override;
    void visibilityChanged() override;
    bool keyPressed (const juce::KeyPress&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    juce::Rectangle<float> envelopeBounds() const { return envelope; }
    juce::Rectangle<float> envelopeValueBounds() const { return envelopeValues; }
    juce::Rectangle<float> spectrumBounds() const { return spectrum; }
    juce::Rectangle<int> waveformBounds() const;
    bool browsing() const { return browser.isVisible(); }
    std::function<void(bool)> onVisibility;
    juce::TextButton recordMod { "Record Mod" };
    std::function<MelodicPatch()> playbackPatch;
    std::function<bool (const MelodicPatch&, std::initializer_list<MelodicPatch::Control>)> captureControls;
    std::function<void()> endControlGesture;
    std::function<void (bool spectrum)> showModMenu;

private:
    EditorController& controller;
    MelodicPatch displayedPatch;
    SoundHitPulse notePulse;
    ProjectBrowser browser;
    class PluckPreview;
    std::unique_ptr<PluckPreview> previewWave;
    juce::TextButton power { "Melodic" }, undo, redo, previousPreset { "<" }, nextPreset { ">" }, presets, load { "Load" }, save { "Save" }, back { "Back" };
    ChoiceList factoryList { presets };
    juce::TextButton solo { "Solo" };
    std::array<juce::TextButton, 4> pitchButtons;
    std::array<SoundDial, 16> dials;
    juce::Rectangle<float> envelope, envelopeValues;
    struct EnvelopeDrag
    {
        int pointer, handle;
        MelodicPatch original;
        bool readout;
        bool decayMoved = false, sustainMoved = false;
        DragDistance horizontal {}, vertical {};
    };
    std::optional<EnvelopeDrag> envelopeDrag;
    int hoveredNode = -1;
    void paintEnvelope (juce::Graphics&);
    void editEnvelope (const juce::MouseEvent&);
    juce::Rectangle<float> spectrum;
    std::optional<int> xyPointer;
    juce::File current, lastFolder;
    MelodicPreset selected;
    uint64_t epoch = 0;
    void apply (MelodicSettings, const juce::String&);
    void factoryMenu();
    void loadFactory (int index);
    void stepFactory (int delta);
    void browse (bool);
};
}
