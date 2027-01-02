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
    void stepPreset (int direction);
    juce::String presetTitle() const;
    static void paintSpectrum (juce::Graphics&, juce::Rectangle<float>, const MelodicPatch&, bool portrait);
    static void paintEnvelopePreview (juce::Graphics&, juce::Rectangle<float>, const MelodicPatch&, juce::Colour, int active);
    void bindDials (const std::function<void (SoundDial&, int)>&);
    void setPhoneHeader (bool);
    void setBackVisible (bool visible) { back.setVisible (visible); }
    void sync();
    void updatePlayback (bool force = false);
    void resized() override;
    void paint (juce::Graphics&) override;
    void visibilityChanged() override;
    bool keyPressed (const juce::KeyPress&) override;
    void mouseEnter (const juce::MouseEvent& e) override { mouseMove (e); }
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    juce::Rectangle<float> envelopeBounds() const { return envelope; }
    juce::Rectangle<float> envelopeValueBounds() const { return envelopeValues; }
    juce::Rectangle<float> spectrumBounds() const { return spectrum; }
    juce::Rectangle<int> waveformBounds() const;
    void paintPortraitWave (juce::Graphics&, juce::Rectangle<float>, const MelodicPatch&, double, juce::Component&);
    bool browsing() const { return browser.isVisible(); }
    std::function<void(bool)> onVisibility;
    SoundAction recordMod { true };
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
    TrackPlaybackButton power { "Melodic" }, solo { "S" };
    juce::TextButton voiceMenu, undo, redo, load { "Load" }, save { "Save" }, back { "Back" };
    juce::TextButton previousPreset, nextPreset, presetName;
    juce::File localPresets() const;
    std::array<juce::TextButton, 4> pitchButtons;
    std::array<SoundDial, 17> dials;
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
    WheelSteps slopeWheel;
    juce::Point<float> slopePointer;
    int slopeHandle = -1;
    double slopeTime = 0;
    void paintEnvelope (juce::Graphics&);
    void editEnvelope (const juce::MouseEvent&);
    juce::Rectangle<float> spectrum;
    TouchDrag xyDrag;
    juce::File current, lastFolder;
    MelodicPreset selected;
    uint64_t epoch = 0;
    void apply (MelodicSettings, const juce::String&);
    void browse (bool);
};
}
