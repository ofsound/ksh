#include "KshNativeEditor.h"
#include "../platform/KshScalePresetLibrary.h"

namespace ksh::ui
{
namespace
{
    using Patch = MelodicPatch;
    struct DialSpec
    {
        Patch::Control value;
        const char* label;
        TrackSound::Control dial = TrackSound::volume;
        Patch::Control menu = Patch::count;
    };
    constexpr std::array controls {
        DialSpec { Patch::material, "Material" },
        DialSpec { Patch::impact, "Tone" },
        DialSpec { Patch::motion, "Motion" },
        DialSpec { Patch::filter, "Filter", TrackSound::filter, Patch::filterType },
        DialSpec { Patch::filterResonance, "Filter Res" },
        DialSpec { Patch::filterEnv, "Filter Env", TrackSound::filterEnv },
        DialSpec { Patch::drive, "Drive", TrackSound::drive, Patch::driveType },
        DialSpec { Patch::reverb, "Reverb", TrackSound::reverb, Patch::reverbType },
        DialSpec { Patch::delay, "Delay", TrackSound::delay, Patch::delayFeedback },
        DialSpec { Patch::division, "Sync", TrackSound::division },
        DialSpec { Patch::width, "Width" },
        DialSpec { Patch::level, "Level" },
        DialSpec { Patch::attack, "Attack" },
        DialSpec { Patch::decay, "Decay" },
        DialSpec { Patch::sustain, "Sustain" },
        DialSpec { Patch::release, "Release" },
        DialSpec { Patch::glide, "Glide", TrackSound::glideTime }
    };
    constexpr size_t bottomDials = controls.size() - 5;
    constexpr std::array voices { "Poly", "Mono", "Legato" };
    constexpr std::array ports { "Steps", "Overlap", "Always" };
    constexpr std::array pitchControls { Patch::octaveShift, Patch::semitones, Patch::semitones, Patch::octaveShift };
    constexpr std::array pitchNames { "Octave down", "Semitone down", "Semitone up", "Octave up" };
}

// Render a separate voice off the message and audio threads. The timer coalesces
// edits and publishes completed peaks only after the worker has stopped.
class MelodicView::PluckPreview final : private juce::Timer, private juce::Thread
{
public:
    explicit PluckPreview (MelodicView& owner) : juce::Thread ("KSH pluck preview"), view (owner) {}

    ~PluckPreview() override
    {
        stopTimer();
        stopThread (-1);
    }

    void request (const Patch& patch, double tempo)
    {
        tempo = patch.precise (Patch::delay) > 0 ? std::clamp (tempo, 20.0, 300.0) : 120.0;
        if (wanted && *wanted == patch && std::abs (bpm - tempo) < 0.1) return;
        wanted = patch;
        bpm = tempo;
        dirty = true;
        // Keep the current render alive. Only the newest pending edit needs a turn.
        if (!isTimerRunning())
        {
            startTimerHz (60);
            startRender();
        }
    }

    juce::Component::SafePointer<juce::Component> portrait;
    void paint (juce::Graphics& g, juce::Rectangle<float> box) const
    {
        g.setColour (juce::Colours::black.withAlpha (0.32f));
        g.fillRoundedRectangle (box.translated (0, 2), 7);
        g.setColour (Palette::surface);
        g.fillRoundedRectangle (box, 7);
        g.setColour (Palette::accent.withAlpha (0.26f));
        g.drawRoundedRectangle (box, 7, 1);
        box.reduce (7, 3);
        const auto mid = box.getCentreY();
        g.setColour (Palette::accent.withAlpha (0.28f));
        g.drawHorizontalLine (juce::roundToInt (mid), box.getX(), box.getRight());
        g.setColour (Palette::accent);
        const int w = juce::roundToInt (box.getWidth());
        for (int x = 0; x < w; ++x)
        {
            const auto a = static_cast<size_t> (x) * peaks.size() / static_cast<size_t> (w);
            const auto b = static_cast<size_t> (x + 1) * peaks.size() / static_cast<size_t> (w);
            auto range = peaks[a];
            for (size_t i = a + 1; i < b; ++i)
            {
                range.high = std::max (range.high, peaks[i].high);
                range.low = std::min (range.low, peaks[i].low);
            }
            const float h = box.getHeight() * 0.44f;
            if (range.high > range.low) g.drawVerticalLine (juce::roundToInt (box.getX()) + x, mid - range.high * h, mid - range.low * h);
        }
    }

private:
    MelodicView& view;
    std::optional<Patch> wanted;
    Patch rendering;
    double bpm = 120, renderBpm = 120;
    bool dirty = false;
    struct Peak { float low = 0, high = 0; };
    std::array<Peak, 512> peaks {}, rendered {};

    void timerCallback() override
    {
        if (isThreadRunning()) return;
        peaks = rendered;
        view.repaint (view.waveformBounds());
        if (portrait && portrait->isShowing()) portrait->repaint();
        if (dirty) startRender();
        else stopTimer();
    }

    void startRender()
    {
        rendering = *wanted;
        renderBpm = bpm;
        dirty = false;
        if (!startThread (juce::Thread::Priority::low)) stopTimer();
    }

    void run() override
    {
        constexpr int rate = 48000, gate = 6000, block = 512;
        const MelodicSettings settings { true, rendering };
        const auto& values = rendering.values;
        const double tail = std::max (values[Patch::reverb] ? 2.0 : 0.0,
            values[Patch::delay] ? 4.0 * TrackSound::delaySeconds (renderBpm, values[Patch::division]) : 0.0);
        const int frames = gate + juce::roundToInt (rate * (rendering.seconds (Patch::release) + tail + 0.025));
        MelodicSynth synth;
        synth.prepare (rate);
        juce::AudioBuffer<float> audio (2, block);
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::noteOn (1, 48, 0.85f), 0);
        rendered.fill ({});
        float scale = 0.01f;
        for (int offset = 0; offset < frames; offset += block)
        {
            if (threadShouldExit()) return;
            if (offset <= gate && gate < offset + block)
                midi.addEvent (juce::MidiMessage::noteOff (1, 48), gate - offset);
            audio.clear();
            synth.render (audio, settings, midi, {}, false, renderBpm);
            midi.clear();
            for (int i = 0; i < std::min (block, frames - offset); ++i)
            {
                auto& peak = rendered[static_cast<size_t> (offset + i) * rendered.size() / static_cast<size_t> (frames)];
                peak.low = std::min ({ peak.low, audio.getSample (0, i), audio.getSample (1, i) });
                peak.high = std::max ({ peak.high, audio.getSample (0, i), audio.getSample (1, i) });
                scale = std::max ({ scale, peak.high, -peak.low });
            }
        }
        // Preserve the output level when fitting the shape to the preview.
        const float amplitude = static_cast<float> (values[Patch::level]) * 0.01f / scale;
        for (auto& peak : rendered)
        {
            peak.low *= amplitude;
            peak.high *= amplitude;
        }
    }
};

MelodicView::MelodicView (EditorController& editor, juce::PropertiesFile& prefs)
    : controller (editor), browser (prefs, editor.processor, true)
{
    setWantsKeyboardFocus (true);
    setTitle ("Melodic synth");
    previewWave = std::make_unique<PluckPreview> (*this);
    addChildComponent (browser);
    browser.onDismiss = [this] (const juce::File& folder)
    {
        lastFolder = folder;
        if (isShowing()) grabKeyboardFocus();
    };
    for (auto* button : std::initializer_list<juce::TextButton*> { &power, &solo, &recordMod, &undo, &redo, &load, &save, &back })
    {
        addAndMakeVisible (button);
        button->setTitle (button->getButtonText());
    }
    for (auto* button : std::initializer_list<juce::TextButton*> { &recordMod, &load, &save, &back })
        button->getProperties().set ("gridToolbarAction", true);
    undo.getProperties().set ("historySegment", 0);
    redo.getProperties().set ("historySegment", 1);
    recordMod.setTitle ("Record Melodic modulation");
    recordMod.setClickingTogglesState (true);
    recordMod.setColour (juce::TextButton::buttonOnColourId, Palette::recording);
    recordMod.setTooltip ("Record shared modulation during playback, including ADSR and both Noise Spectrum axes.");
    power.getProperties().set ("icon", "power");
    power.getProperties().set ("rackSwitch", true);
    solo.getProperties().set ("rackSwitch", true);
    power.setToggleable (true);
    power.setTooltip ("Play all Note tracks and incoming MIDI through Melodic.");
    power.onClick = [this]
    {
        auto settings = controller.state.playback.melodic;
        settings.enabled = !settings.enabled;
        settings.muted = false;
        apply (settings, "Toggle Melodic");
    };
    solo.setToggleable (true);
    solo.setTitle ("Solo Melodic");
    solo.setTooltip ("Hear Melodic alone until you leave this view.");
    solo.onClick = [this]
    {
        auto settings = controller.state.playback.melodic;
        if (!settings.enabled || settings.muted)
            apply ({ true, settings.patch }, "Enable Melodic");
        controller.processor.setMelodicSolo (!controller.processor.isMelodicSolo());
        sync();
    };
    for (size_t i = 0; i < pitchButtons.size(); ++i)
    {
        auto& button = pitchButtons[i];
        addAndMakeVisible (button);
        button.setMouseClickGrabsKeyboardFocus (false);
        constexpr std::array labels { "−12", "−1", "+1", "+12" };
        button.setButtonText (juce::String::fromUTF8 (labels[i]));
        button.setTitle (pitchNames[i]);
        button.onClick = [this, i]
        {
            auto settings = controller.state.playback.melodic;
            settings.patch.values[pitchControls[i]] += i < 2 ? -1 : 1;
            apply (settings, pitchButtons[i].getTitle());
        };
    }
    addAndMakeVisible (voiceMenu);
    voiceMenu.setTitle ("Voice and portamento");
    voiceMenu.setMouseClickGrabsKeyboardFocus (false);
    voiceMenu.getProperties().set ("gridToolbarAction", true);
    voiceMenu.setTooltip ("Choose Poly, Mono or Legato and when to glide. Steps follows marked notes and live key overlaps.");
    voiceMenu.onClick = [this]
    {
        const auto& values = controller.state.playback.melodic.patch.values;
        juce::PopupMenu menu;
        menu.addSectionHeader ("Voice");
        for (int i = 0; i < 3; ++i)
            menu.addItem (i + 1, voices[static_cast<size_t> (i)], true, values[Patch::voiceMode] == i);
        menu.addSectionHeader ("Portamento");
        for (int i = 0; i < 3; ++i)
            menu.addItem (i + 4, ports[static_cast<size_t> (i)], true, values[Patch::portamento] == i);
        menu.setLookAndFeel (&getLookAndFeel());
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&voiceMenu).withParentComponent (getTopLevelComponent())
                                .withDeletionCheck (*this).withMinimumWidth (160).withStandardItemHeight (42),
            [safe = SafePointer<MelodicView> (this), document = epoch] (int id)
            {
                if (!safe || !safe->isVisible() || !id || safe->controller.state.documentEpoch != document) return;
                auto settings = safe->controller.state.playback.melodic;
                settings.patch.values[id <= 3 ? Patch::voiceMode : Patch::portamento] = (id - 1) % 3;
                safe->apply (settings, id <= 3 ? "Voice mode" : "Portamento");
            });
    };
    undo.getProperties().set ("icon", "undo");
    redo.getProperties().set ("icon", "redo");
    undo.setTitle ("Undo");
    redo.setTitle ("Redo");
    undo.onClick = [this] { controller.undo(); sync(); };
    redo.onClick = [this] { controller.redo(); sync(); };
    back.onClick = [this] { setVisible (false); };
    for (auto* button : { &previousPreset, &nextPreset, &presetName })
        addAndMakeVisible (*button);
    previousPreset.setTitle ("Previous factory preset");
    nextPreset.setTitle ("Next factory preset");
    previousPreset.getProperties().set ("icon", "projectPrevious");
    nextPreset.getProperties().set ("icon", "projectNext");
    previousPreset.onClick = [this] { stepPreset (-1); };
    nextPreset.onClick = [this] { stepPreset (1); };
    presetName.setTitle ("Melodic preset name");
    presetName.getProperties().set ("controlButtonFontSize", 16.0f);
    presetName.onClick = load.onClick = [this] { browse (false); };
    save.onClick = [this] { browse (true); };
    static_assert (controls.size() == std::tuple_size_v<decltype (dials)>);
    for (size_t i = 0; i < dials.size(); ++i)
    {
        auto& dial = dials[i];
        addAndMakeVisible (dial);
        const auto spec = controls[i];
        dial.configure (spec.dial, spec.label);
        dial.sculpted = i < 3 || (spec.value >= Patch::attack && spec.value <= Patch::release);
        if (i >= bottomDials)
        {
            dial.linearWheel = true;
            dial.formatValue = [stage = spec.value] (double value)
            {
                if (stage == Patch::glide)
                {
                    return juce::String (juce::roundToInt (Patch::glideMs (value))) + " ms";
                }
                if (stage == Patch::sustain)
                    return value <= 0 ? juce::String ("Silent") : juce::String (20 * std::log10 (value * 0.01), 1) + " dB";
                Patch patch;
                patch.set (stage, value);
                const auto seconds = patch.seconds (stage);
                return seconds < 0.01f ? juce::String (seconds * 1000, 2) + " ms"
                     : seconds < 1 ? juce::String (seconds * 1000, 1) + " ms" : juce::String (seconds, 2) + " s";
            };
        }
        if (spec.value == Patch::filterResonance)
            dial.shortCaption = "Filt Res";
        if (spec.value == Patch::motion)
            dial.setRange (-100, 100, 0.1);
        if (spec.value == Patch::glide)
            dial.setTooltip ("Time to reach the next pitch. Choose when to glide in the Voice menu beside Transpose.");
        if (spec.value == Patch::material)
        {
            dial.setTooltip ("Blend from pure through hollow to bright while keeping the harmonics in tune.");
            dial.formatValue = [] (double value)
            {
                constexpr std::array names { "Pure", "Soft", "Hollow", "Full", "Bright" };
                return juce::String (names[static_cast<size_t> ((value + 12) / 25)]) + " " + juce::String (value, 1);
            };
        }
        if (spec.value == Patch::impact)
            dial.setTooltip ("Move from airy sustain through a pluck to a hard, ringing hit.");
        if (spec.value == Patch::motion)
            dial.setTooltip ("Turn left for a bright attack that softens, right for overtones that swell after the attack.");
        if (spec.value == Patch::filterResonance)
            dial.setTooltip ("Emphasize the cutoff or tighten the bandpass width.");
        if (spec.value == Patch::filterEnv)
            dial.chooseType = [this] (int index)
            {
                auto settings = controller.state.playback.melodic;
                settings.patch.filterTimeIndex = index;
                apply (settings, "Filter envelope duration");
            };
        const auto change = [this] (Patch::Control key, double value, const juce::String& label)
        {
            auto settings = controller.state.playback.melodic;
            settings.patch.set (key, value);
            if (captureControls && captureControls (settings.patch, { key }))
            {
                updatePlayback();
                return;
            }
            apply (settings, "Melodic " + label);
        };
        if (spec.menu != Patch::count)
            dial.chooseType = [change, spec] (int value) { change (spec.menu, value, spec.label); };
        dial.setDoubleClickReturnValue (true, Patch {}.values[controls[i].value]);
        dial.wheelController = &controller;
        dial.onDragStart = [this, i] { controller.begin ("Melodic " + juce::String (controls[i].label)); };
        dial.onDragEnd = [this] { if (endControlGesture) endControlGesture(); else controller.commit(); sync(); };
        dial.onValueChange = [change, spec, &dial] { change (spec.value, dial.getValue(), spec.label); };
    }
}

void MelodicView::bindDials (const std::function<void (SoundDial&, int)>& bind)
{
    for (size_t i = 0; i < controls.size(); ++i)
    {
        const auto key = controls[i].value;
        const auto found = std::ranges::find (MelodicRack::controls, key);
        if (found != MelodicRack::controls.end())
            bind (dials[i], MelodicRack::lanes[static_cast<size_t> (found - MelodicRack::controls.begin())].control);
    }
}

MelodicView::~MelodicView()
{
    controller.processor.setMelodicSolo (false);
}

void MelodicView::open()
{
    sync();
    setVisible (true);
    toFront (true);
}

void MelodicView::apply (MelodicSettings settings, const juce::String& label)
{
    if (settings != controller.state.playback.melodic)
        controller.command ("melodic", settings.json(), label);
    sync();
}

void MelodicView::sync()
{
    if (epoch != controller.state.documentEpoch)
    {
        controller.processor.setMelodicSolo (false);
        recordMod.setToggleState (false, juce::dontSendNotification);
        epoch = controller.state.documentEpoch;
        slopeHandle = -1;
        current = juce::File();
        selected = {};
        xyDrag.pointer.reset();
        envelopeDrag.reset();
    }
    browser.refreshCurrentProject();
    presetName.setButtonText (presetTitle());
    const auto& settings = controller.state.playback.melodic;
    if (!settings.enabled || settings.muted)
        controller.processor.setMelodicSolo (false);
    solo.setToggleState (controller.processor.isMelodicSolo(), juce::dontSendNotification);
    for (size_t i = 0; i < pitchControls.size(); ++i)
    {
        const int limit = pitchControls[i] == Patch::octaveShift ? 3 : 12;
        const int value = settings.patch.values[pitchControls[i]];
        pitchButtons[i].setEnabled (i < 2 ? value > -limit : value < limit);
    }
    const auto& values = settings.patch.values;
    voiceMenu.setButtonText (juce::String (voices[static_cast<size_t> (values[Patch::voiceMode])]) + " / " + ports[static_cast<size_t> (values[Patch::portamento])]);
    power.setToggleState (settings.enabled, juce::dontSendNotification);
    power.setDescription (settings.enabled ? "Melodic On" : "Melodic Off");
    undo.setEnabled (controller.canUndo());
    redo.setEnabled (controller.canRedo());
    updatePlayback (true);
}

void MelodicView::updatePlayback (bool force)
{
    // Keep playback and held Mod values out of preset saves and base patch edits.
    const auto& state = controller.state.playback;
    const auto patch = playbackPatch && (recordMod.getToggleState() || !controller.editing())
                         ? playbackPatch() : state.melodic.patch;
    if (isVisible()) previewWave->request (patch, state.tempo);
    if (isVisible() && notePulse.update (controller.processor.takeMelodicHit(), juce::Time::getMillisecondCounterHiRes()))
        repaint (waveformBounds());
    if (!force && patch == displayedPatch) return;
    displayedPatch = patch;
    for (size_t i = 0; i < dials.size(); ++i)
    {
        dials[i].accent = Palette::accent;
        if (controls[i].value == Patch::filterEnv)
            dials[i].syncEffect (patch.filterTimeIndex, Palette::accent);
        if (controls[i].menu != Patch::count)
            dials[i].syncEffect (patch.values[controls[i].menu], Palette::accent);
        dials[i].setValue (patch.precise (controls[i].value), juce::dontSendNotification);
    }
    repaint();
}

juce::File MelodicView::localPresets() const
{
   #if JUCE_IOS
    return controller.processor.getIOSProjectLibrary()->localDirectory().getSiblingFile ("Melodic");
   #elif JUCE_MAC
    return MacProjectFiles::documentsDirectory().getChildFile ("ofsound/KSH/Melodic");
   #else
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("ofsound/KSH/Melodic");
   #endif
}

juce::String MelodicView::presetTitle() const
{
    if (current == juce::File() || epoch != controller.state.documentEpoch) return "Current Sound";
    return selected.name + (selected.patch == controller.state.playback.melodic.patch ? "" : " *");
}

void MelodicView::stepPreset (int direction)
{
    if (browser.isVisible() || controller.editing()) return;
    controller.poll();
    sync();
    const auto local = localPresets();
    const auto status = MelodicPreset::installFactory (local);
    const auto bank = local.getChildFile ("Factory");
    const auto files = MelodicPreset::files (bank);
    int index = files.indexOf (current);
    if (index < 0 && direction < 0) index = 0;
    for (int remaining = files.size(); remaining > 0; --remaining)
    {
        index = (index + direction + files.size()) % files.size();
        MelodicPreset preset;
        if (preset.read (files[index]).failed()) continue;
        current = files[index];
        selected = preset;
        lastFolder = bank;
        apply ({ true, preset.patch }, "Load Melodic preset");
        return;
    }
    juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Factory presets",
        status.failed() ? status.getErrorMessage() : "No readable sounds in Local Presets / Factory.", {}, getTopLevelComponent());
}

void MelodicView::browse (bool saving)
{
    const auto local = localPresets();
    const auto bank = local.getChildFile ("Factory");
    const auto installed = MelodicPreset::installFactory (local);
    juce::File cloud;
   #if JUCE_IOS
    const auto library = controller.processor.getIOSProjectLibrary();
    if (library->directory() != library->localDirectory())
        cloud = library->directory().getSiblingFile ("Melodic");
   #elif JUCE_MAC
    if (auto colors = MacProjectFiles::iCloudColorsDirectory(); colors != juce::File())
        cloud = colors.getSiblingFile ("Melodic");
   #endif
    using Details = ProjectBrowser::Details;
    const auto patch = controller.state.playback.melodic.patch;
    std::optional<Details> initial;
    if (saving)
        initial = Details { selected.name.isEmpty() ? "New Sound" : selected.name, selected.author, selected.description };
    const auto safe = SafePointer<MelodicView> (this);
    const auto submit = [safe, saving, patch, cloud, document = epoch] (const juce::File& file, const Details& details, ProjectBrowser::Completion doneSaving)
    {
        if (!safe) return;
        const bool replace = file == safe->current;
        const auto now = juce::Time::getCurrentTime().toISO8601 (true);
        const MelodicPreset item { patch, details.name, details.author, details.description, replace ? safe->selected.created : now, now };
        juce::Thread::launch ([safe, saving, item, file, replace, cloud, document, doneSaving]
        {
            auto preset = item;
            const bool coordinated = cloud != juce::File() && file.isAChildOf (cloud);
            const auto result = saving ? preset.write (file, replace, coordinated) : preset.read (file, coordinated);
            juce::MessageManager::callAsync ([safe, saving, file, preset, result, document, doneSaving]
            {
                if (!safe) return;
                if (result.wasOk() && document == safe->controller.processor.getUiBridge().getDocumentEpoch())
                {
                    safe->current = file;
                    safe->selected = preset;
                    if (!saving)
                        safe->apply ({ true, preset.patch }, "Load Melodic preset");
                    safe->sync();
                }
                doneSaving (result.getErrorMessage());
            });
        });
    };
    const auto preview = [cloud] (const juce::File& file, std::function<void (std::optional<Details>)> callback)
    {
        juce::Thread::launch ([file, callback, cloud]
        {
            MelodicPreset preset;
            std::optional<Details> details;
            if (preset.read (file, cloud != juce::File() && file.isAChildOf (cloud)).wasOk())
                details = Details { preset.name, preset.author, preset.description, preset.created, preset.modified };
            juce::MessageManager::callAsync ([callback, details] { callback (details); });
        });
    };
    browser.open (local, current, initial, MelodicPreset::files, submit, {}, false, preview,
                  lastFolder.isDirectory() ? lastFolder : !saving && installed.wasOk() && bank.isDirectory() ? bank : local,
                  { {}, cloud, {}, false });
}

void MelodicView::setPhoneHeader (bool phone)
{
    const int height = phone ? Layout::compactHeaderHeight : 0;
    for (auto* button : std::initializer_list<juce::Button*> { &power, &solo, &recordMod, &undo, &redo, &load, &save, &back, &voiceMenu, &previousPreset, &nextPreset, &presetName })
        button->getProperties().set ("toolbarArtworkHeight", height);
    for (auto& button : pitchButtons)
        button.getProperties().set ("toolbarArtworkHeight", height);
}

void MelodicView::resized()
{
    auto area = getLocalBounds().reduced (getHeight() < 500 ? 8 : 18);
    const bool compact = area.getWidth() < 1200;
    const bool narrow = area.getWidth() < 880;
    const int side = compact ? 42 : Layout::touchTarget;
    for (auto& button : pitchButtons)
    {
        button.getProperties().set ("gridToolbarAction", !compact);
        button.getProperties().set ("controlButtonFontSize", compact ? 12.0f : 18.0f);
    }
    if (!compact) area.setTop (Layout::toolbarPadding + Layout::toolbarCaptionSpace);
    auto header = area.removeFromTop (side);
    const auto place = [&] (juce::TextButton& button, int w) { button.setBounds (header.removeFromLeft (w).reduced (2, 0)); };
    place (power, side + 4);
    place (solo, side + 4);
    header.removeFromLeft (compact ? 4 : 12);
    const int groupGap = compact ? 4 : 16;
    place (recordMod, narrow ? 74 : compact ? 80 : 96);
    header.removeFromLeft (groupGap);
    auto history = header.removeFromLeft (2 * side + 8).reduced (2, 0);
    undo.setBounds (history.removeFromLeft (side + 2));
    redo.setBounds (history.withTrimmedLeft (-1));
    const bool phone = static_cast<int> (load.getProperties()["toolbarArtworkHeight"]) > 0;
    const int fileWidth = phone ? 58 : narrow ? 46 : compact ? 54 : 76;
    const int pitchWidth = 4 * side + 4 + 2 * groupGap;
    const int glideWidth = compact ? 76 : 96;
    const int filesWidth = fileWidth * (back.isVisible() ? 3 : 2);
    const int voiceWidth = compact ? 120 : 162;
    const bool wrap = header.getWidth() < pitchWidth + glideWidth + voiceWidth + filesWidth + 2 * side + 134;
    auto presetRow = wrap ? area.removeFromTop (side + 4).withTrimmedTop (4) : juce::Rectangle<int>();
    header.removeFromLeft (groupGap);
    for (size_t i = 0; i < pitchButtons.size(); ++i)
    {
        if (i == 2) header.removeFromLeft (4);
        pitchButtons[i].setBounds (header.removeFromLeft (side));
    }
    header.removeFromLeft (groupGap);
    const bool wrapVoice = wrap && header.getWidth() < voiceWidth + glideWidth;
    if (wrapVoice) header = presetRow;
    voiceMenu.getProperties().set ("controlButtonFontSize", compact ? 12.0f : 16.0f);
    place (voiceMenu, voiceWidth);
    dials.back().getProperties().set ("headerGlide", !compact);
    dials.back().setBounds (header.removeFromLeft (glideWidth));
    if (wrap && !wrapVoice) header = presetRow;
    for (auto* button : { &back, &save, &load })
        if (button->isVisible()) button->setBounds (header.removeFromRight (fileWidth).reduced (2, 0));
    auto navigator = header.withTrimmedLeft (std::max (0, header.getWidth() - 380));
    previousPreset.setBounds (navigator.removeFromLeft (side));
    nextPreset.setBounds (navigator.removeFromRight (side));
    presetName.setBounds (navigator.reduced (2, 0));
    area.removeFromTop (10);
    const int dialHeight = std::clamp (area.getHeight() / 3, 64, 148);
    if (!compact)
        area.reduce (0, std::max ({ 0, (area.getHeight() - 400) / 8, (area.getHeight() - 620) / 2 }));
    const auto dialRow = area;
    const int graphHeight = area.getHeight() - dialHeight - 4;
    const int xySize = std::min (area.getWidth() / 3, graphHeight);
    auto left = area.removeFromLeft (std::max (xySize, std::min (200, area.getWidth() / 3)));
    area.removeFromLeft (10);
    spectrum = left.removeFromTop (xySize).withSizeKeepingCentre (xySize, xySize).toFloat().reduced (3);
    envelope = area.toFloat().reduced (3).withHeight (static_cast<float> (graphHeight - 6) * 0.5f);
    area.setTop (juce::roundToInt (envelope.getBottom()));
    auto strip = area.removeFromBottom (std::min (dialHeight, std::max (42, area.getHeight() - 60)));
    // Centre the three timbre controls under the spectrum on wide layouts.
    strip = strip.withX (dialRow.getX()).withWidth (dialRow.getWidth());
    const int filterGap = compact ? 5 : 18;
    const int driveGap = compact ? 10 : 28;
    const int timbreWidth = std::max (left.getWidth(), (strip.getWidth() - filterGap - driveGap) / 4);
    auto timbre = strip.removeFromLeft (timbreWidth);
    for (size_t i = 0; i < 3; ++i)
        dials[i].setBounds (timbre.removeFromLeft (timbre.getWidth() / static_cast<int> (3 - i)));
    strip.removeFromLeft (filterGap);
    int dialSpace = strip.getWidth() - driveGap;
    for (size_t i = 3; i < bottomDials; ++i)
    {
        if (controls[i].value == Patch::drive) strip.removeFromLeft (driveGap);
        const int width = dialSpace / static_cast<int> (bottomDials - i);
        dials[i].setBounds (strip.removeFromLeft (width));
        dialSpace -= width;
    }
    const int gap = std::clamp (area.getHeight() - 52, 0, compact ? 6 : 12);
    auto fields = area.withTrimmedTop (gap);
    fields.setHeight (std::min (fields.getHeight(), dialHeight));
    // The full-size dial leaves 6 px more padding below the ring than above
    // the label. Centre the visible pair while preserving tight layouts.
    const int opticalOffset = fields.getHeight() == 148 ? 3 : 0;
    const auto centredTop = (envelope.getBottom() + spectrum.getBottom() - fields.getHeight()) * 0.5f;
    fields.setY (std::max (fields.getY(), juce::roundToInt (centredTop) + opticalOffset));
    envelopeValues = fields.toFloat();
    for (size_t i = bottomDials; i < dials.size() - 1; ++i)
        dials[i].setBounds (fields.removeFromLeft (fields.getWidth() / static_cast<int> (dials.size() - 1 - i)));
    browser.setBounds (getLocalBounds());
}

namespace
{
    struct EnvelopeGraph
    {
        using Point = juce::Point<float>;
        juce::Rectangle<float> plot;
        std::array<Point, 5> nodes;
        std::array<int, 4> slopes;
        static constexpr std::array stages { Patch::attack, Patch::decay, Patch::sustain, Patch::release };
        static constexpr std::array bends { Patch::attackSlope, Patch::decaySlope, Patch::count, Patch::releaseSlope };
        static constexpr std::array ramps { 0u, 1u, 3u };
        static constexpr std::array ends { 1u, 2u, 3u, 4u };
        // Give short attacks and decays twice the drag travel near zero.
        // Invert the same curve for dragging so the handle follows the pointer.
        static float transientWidth (float x, float minimum)
        {
            return minimum + (0.33f - minimum) * (2 * x / (1 + x));
        }
        static float transientValue (float width, float minimum)
        {
            const float t = std::clamp ((width - minimum) / (0.33f - minimum), 0.0f, 1.0f);
            return t / (2 - t);
        }
        // Only attack can be instantaneous. Decay retains its minimum width.
        static constexpr std::array minimumWidths { 0.0f, 0.05f };
        bool hasSlope (size_t i) const { return nodes[i].x < nodes[i + 1].x; }

        // At maximum A + D + R (33% + 33% + 25%), keep 9% for sustain.
        static constexpr float hold = 0.24f, compressionStart = 0.66f, compression = 0.6f;
        static constexpr float releaseTravel = 0.23f;
        static float endPosition (float duration)
        {
            return duration + hold - compression * std::max (0.0f, duration - compressionStart);
        }
        static float durationAt (float end)
        {
            return end - hold + compression / (1 - compression) * std::max (0.0f, end - hold - compressionStart);
        }

        EnvelopeGraph (juce::Rectangle<float> box, const Patch& patch)
        {
            plot = box.reduced (21, 14);
            const auto norm = [&] (Patch::Control c) { return static_cast<float> (patch.precise (c)) * 0.01f; };
            const float a = transientWidth (norm (Patch::attack), minimumWidths[0]);
            const float d = transientWidth (norm (Patch::decay), minimumWidths[1]);
            const float r = 0.02f + releaseTravel * norm (Patch::release);
            const float end = endPosition (a + d + r);
            // A square root puts the first 1% step ten percent above silence.
            // Keep the low end linear and preserve the upper curve.
            const float sustain = norm (Patch::sustain);
            const float y = 1 - (sustain < 0.16f ? sustain * 2.5f : std::sqrt (sustain));
            nodes = { plot.getBottomLeft(), plot.getRelativePoint (a, 0.0f), plot.getRelativePoint (a + d, y),
                      plot.getRelativePoint (end - r, y), plot.getRelativePoint (end, 1.0f) };
            // Stored bends describe vertical deflection. Display slopes in
            // stage direction, so positive values always move faster at first.
            slopes = { patch.values[Patch::attackSlope], -patch.values[Patch::decaySlope], 0, -patch.values[Patch::releaseSlope] };
        }

        Point at (size_t i, float t) const
        {
            const auto a = nodes[i], b = nodes[i + 1];
            return { a.x + t * (b.x - a.x), a.y + Patch::curve (t, slopes[i]) * (b.y - a.y) };
        }

        int hit (Point pos) const
        {
            float best = 22 * 22;
            int result = -1;
            const auto consider = [&] (Point p, int id)
            {
                const float distance = pos.getDistanceSquaredFrom (p);
                if (distance < best) { best = distance; result = id; }
            };
            for (auto i : ramps)
            {
                consider (nodes[ends[i]], static_cast<int> (i));
                if (hasSlope (i))
                    consider (at (i, 0.5f), static_cast<int> (i) + 4);
            }
            if (result >= 0) return result;
            if (pos.x >= nodes[2].x && pos.x <= nodes[3].x && std::abs (pos.y - nodes[2].y) <= 22)
                return 2;
            for (auto i : ramps)
                if (hasSlope (i))
                    for (int j = 0; j <= 32; ++j)
                        consider (at (i, static_cast<float> (j) / 32), static_cast<int> (i) + 4);
            return result;
        }
    };
}

juce::Rectangle<int> MelodicView::waveformBounds() const
{
    auto inner = envelope.toNearestInt().reduced (envelope.getHeight() < 140 ? 6 : 12);
    auto wave = inner.removeFromRight (std::min (200, inner.getWidth() / 4));
    return wave.removeFromTop (std::min (72, inner.getHeight() / 2));
}

static juce::Path envelopePath (const EnvelopeGraph& graph)
{
    juce::Path line;
    line.startNewSubPath (graph.nodes[0]);
    for (size_t i = 0; i < 4; ++i)
        for (int j = 1; j <= 64; ++j)
            line.lineTo (graph.at (i, static_cast<float> (j) / 64));
    return line;
}

void MelodicView::paintPortraitWave (juce::Graphics& g, juce::Rectangle<float> box, const MelodicPatch& patch, double tempo, juce::Component& owner)
{
    previewWave->portrait = &owner;
    previewWave->request (patch, tempo);
    previewWave->paint (g, box);
}

void MelodicView::paintEnvelopePreview (juce::Graphics& g, juce::Rectangle<float> box, const MelodicPatch& patch, juce::Colour ink, int active)
{
    const EnvelopeGraph graph (box.expanded (10, 4), patch);
    g.setColour (ink);
    g.strokePath (envelopePath (graph), juce::PathStrokeType (2.5f, juce::PathStrokeType::curved));
    for (int i = 0; i < 4; ++i)
    {
        g.setColour (i == active ? Palette::text : ink);
        const float size = i == active ? 9.0f : 5.0f;
        g.fillEllipse (box.withSizeKeepingCentre (size, size).withCentre (graph.nodes[static_cast<size_t> (i + 1)]));
    }
}

void MelodicView::paintEnvelope (juce::Graphics& g)
{
    const EnvelopeGraph graph (envelope, displayedPatch);
    const auto accent = Palette::accent;
    g.setColour (Palette::app);
    g.fillRoundedRectangle (envelope, 9);
    g.setColour (accent.withAlpha (0.35f));
    g.drawRoundedRectangle (envelope, 9, 1);
    // Keep the editable curve and handles above the inset even at high sustain.
    previewWave->paint (g, waveformBounds().toFloat());
    const auto wave = waveformBounds().toFloat();
    const float inset = std::min (12.0f, wave.getHeight() * 0.32f);
    const auto led = wave.getTopRight().translated (-inset, inset);
    const auto light = juce::Rectangle<float> (8, 8).withCentre (led);
    g.setColour (Palette::surface);
    g.fillEllipse (light.expanded (1.5f));
    g.setColour (accent.withAlpha (0.25f * notePulse.intensity));
    g.fillEllipse (light.expanded (std::min (6.0f, inset - 4.0f)));
    g.setColour (Palette::border.interpolatedWith (accent.brighter (0.6f), notePulse.intensity));
    g.fillEllipse (light);
    const auto line = envelopePath (graph);
    g.setColour (Palette::app);
    g.strokePath (line, juce::PathStrokeType (5.5f, juce::PathStrokeType::curved));
    g.setColour (accent);
    g.strokePath (line, juce::PathStrokeType (2.7f, juce::PathStrokeType::curved));
    const int active = envelopeDrag ? envelopeDrag->handle : -1;
    for (const auto i : graph.ramps)
    {
        const auto centre = graph.nodes[graph.ends[i]];
        const bool lit = (envelopeDrag ? active : hoveredNode) == static_cast<int> (i);
        const auto node = juce::Rectangle<float> (12, 12).withCentre (centre);
        if (lit)
        {
            g.setGradientFill (juce::ColourGradient (accent.withAlpha (0.65f), centre, accent.withAlpha (0.0f),
                                                      centre.translated (14, 0), true));
            g.fillEllipse (node.expanded (8));
        }
        g.setColour (Palette::app);
        g.fillEllipse (node.expanded (1.3f));
        juce::ColourGradient bevel (accent.interpolatedWith (juce::Colours::white, lit ? 0.65f : 0.38f), centre.translated (-2, -3),
                                    accent.darker (0.4f), centre.translated (4, 5), true);
        bevel.addColour (0.55, accent);
        g.setGradientFill (bevel);
        g.fillEllipse (node);
        g.setColour (juce::Colours::white.withAlpha (lit ? 0.95f : 0.55f));
        g.drawEllipse (node.reduced (0.5f), 1.0f);

        if (!graph.hasSlope (i)) continue;
        const auto square = juce::Rectangle<float> (9.2f, 9.2f).withCentre (graph.at (i, 0.5f));
        const bool slopeLit = (envelopeDrag ? active : hoveredNode) == static_cast<int> (i) + 4;
        if (slopeLit)
        {
            const auto mid = square.getCentre();
            g.setGradientFill (juce::ColourGradient (accent.withAlpha (0.65f), mid, accent.withAlpha (0.0f), mid.translated (14, 0), true));
            g.fillEllipse (square.expanded (10));
        }
        g.setColour (slopeLit ? accent : Palette::app);
        g.fillRect (square);
        g.setColour (slopeLit ? accent.interpolatedWith (juce::Colours::white, 0.75f) : accent);
        g.drawRect (square, 1.7f);
    }

}

void MelodicView::editEnvelope (const juce::MouseEvent& e)
{
    auto settings = controller.state.playback.melodic;
    if (!envelopeDrag)
    {
        controller.finishWheelEdit();
        if (xyDrag.pointer || controller.editing()) return;
        const bool readout = envelopeValues.contains (e.position);
        int handle = -1;
        if (readout)
        {
            const float x = (e.position.x - envelopeValues.getX()) / envelopeValues.getWidth();
            handle = std::clamp (static_cast<int> (x * 4), 0, 3);
        }
        else
            handle = EnvelopeGraph (envelope, displayedPatch).hit (e.position);
        if (handle < 0) return;
        envelopeDrag = EnvelopeDrag { e.source.getIndex(), handle, displayedPatch, readout };
        controller.begin ("Melodic envelope");
        repaint();
        return;
    }
    if (envelopeDrag->pointer != e.source.getIndex()) return;
    const auto& original = envelopeDrag->original;
    const EnvelopeGraph graph (envelope, original);
    const auto handle = envelopeDrag->handle;
    const auto i = static_cast<size_t> (handle % 4);
    const auto deltaPixels = e.position - e.mouseDownPosition;
    const juce::Point<float> drag { envelopeDrag->horizontal.update (deltaPixels.x, e),
                                    envelopeDrag->vertical.update (deltaPixels.y, e) };
    const auto change = [&] (Patch::Control control, float delta, int minimum = 0)
    {
        settings.patch.set (control, std::clamp (original.values[control] + juce::roundToInt (delta), minimum, 100));
    };
    if (handle >= 4)
    {
        change (graph.bends[i], -drag.y * 200 / std::clamp (graph.plot.getHeight(), 100.0f, 220.0f), -100);
    }
    else if (envelopeDrag->readout)
        change (graph.stages[i], -drag.y * 0.75f);
    else
    {
        const float dx = drag.x / graph.plot.getWidth();
        if (i < 2)
        {
            const float width = (graph.nodes[i + 1].x - graph.nodes[i].x) / graph.plot.getWidth();
            settings.patch.set (graph.stages[i], juce::roundToInt (100 * graph.transientValue (width + dx, graph.minimumWidths[i])));
        }
        else if (i == 3)
        {
            const float end = (graph.nodes[4].x - graph.plot.getX()) / graph.plot.getWidth();
            change (Patch::release, (graph.durationAt (end + dx) - graph.durationAt (end)) * 100 / graph.releaseTravel);
        }
        if (i == 1 || i == 2)
        {
            const float level = std::clamp ((graph.plot.getBottom() - graph.nodes[2].y - drag.y) / graph.plot.getHeight(), 0.0f, 1.0f);
            settings.patch.set (Patch::sustain, juce::roundToInt (level < 0.4f ? 40 * level : 100 * level * level));
        }
    }
    if (handle < 4 && captureControls)
    {
        const bool joint = handle == 1 && !envelopeDrag->readout;
        // Keep writing each touched axis even when it returns to its starting value.
        if (joint)
        {
            envelopeDrag->decayMoved |= settings.patch.values[Patch::decay] != original.values[Patch::decay];
            envelopeDrag->sustainMoved |= settings.patch.values[Patch::sustain] != original.values[Patch::sustain];
        }
        const bool captured = envelopeDrag->decayMoved && envelopeDrag->sustainMoved
            ? captureControls (settings.patch, { Patch::decay, Patch::sustain })
            : captureControls (settings.patch, { envelopeDrag->sustainMoved ? Patch::sustain : graph.stages[i] });
        if (captured)
        {
            updatePlayback();
            return;
        }
    }
    apply (settings, "Melodic envelope");
}

void MelodicView::paint (juce::Graphics& g)
{
    g.fillAll (Palette::shell);
    if (power.getY() >= 22)
    {
        const auto caption = [&g] (const juce::String& label, juce::Rectangle<int> buttons)
        {
            text (g, label, buttons.withY (Layout::toolbarPadding + 1).withHeight (18).toFloat(), labelFontSize, Palette::muted, true, juce::Justification::centredLeft);
        };
        caption ("Power", power.getBounds());
        caption ("Solo", solo.getBounds());
        caption ("Undo", undo.getBounds().getUnion (redo.getBounds()));
        const auto& tuning = controller.state.playback.melodic.patch.values;
        const int offset = 12 * tuning[Patch::octaveShift] + tuning[Patch::semitones];
        caption ("Transpose " + juce::String (offset > 0 ? "+" : "") + juce::String (offset) + " st", pitchButtons.front().getBounds().getUnion (pitchButtons.back().getBounds()));
        caption ("Voice", voiceMenu.getBounds());
        caption ("Glide", dials.back().getBounds().reduced (2, 0));
        if (presetName.getY() == power.getY()) caption ("Preset", presetName.getBounds());
    }
    paintEnvelope (g);
    paintSpectrum (g, spectrum, displayedPatch, false);
}

void MelodicView::paintSpectrum (juce::Graphics& g, juce::Rectangle<float> bounds, const MelodicPatch& patch, bool portrait)
{
    const auto& p = patch.values;
    const auto accent = Palette::accent;
    const auto point = bounds.getRelativePoint (static_cast<float> (p[Patch::tilt]) / 100, 1 - static_cast<float> (p[Patch::focus]) / 100);
    constexpr float glowScale = 0.30f;
    g.setGradientFill (juce::ColourGradient (Palette::app.interpolatedWith (accent, 0.32f * glowScale), point, Palette::app,
                                              point.translated (bounds.getWidth() * 0.62f, 0), true));
    g.fillRoundedRectangle (bounds, 10);
    g.setColour (accent.withAlpha (0.35f));
    g.drawRoundedRectangle (bounds, 10, 1);
    for (int i = 1; i < 8; ++i)
    {
        const float t = static_cast<float> (i) / 8;
        g.setColour (accent.withAlpha (i == 4 ? 0.26f : 0.1f));
        g.drawVerticalLine (juce::roundToInt (bounds.getRelativePoint (t, 0.0f).x), bounds.getY(), bounds.getBottom());
        g.drawHorizontalLine (juce::roundToInt (bounds.getRelativePoint (0.0f, t).y), bounds.getX(), bounds.getRight());
    }
    juce::Path curve;
    for (int i = 0; i <= 128; ++i)
    {
        const float t = static_cast<float> (i) / 128;
        const float octave = t * 10 - 5;
        const float db = static_cast<float> (patch.spectrumDb (octave));
        const auto pos = bounds.getRelativePoint (t, 0.5f - db / 84);
        if (i == 0) curve.startNewSubPath (pos);
        else curve.lineTo (pos);
    }
    g.setColour (accent.withAlpha (0.75f));
    g.strokePath (curve, juce::PathStrokeType (2));
    curve.lineTo (bounds.getBottomRight());
    curve.lineTo (bounds.getBottomLeft());
    curve.closeSubPath();
    g.setColour (accent.withAlpha (0.09f));
    g.fillPath (curve);
    if (portrait)
        text (g, "Noise", bounds.withHeight (22), 13, Palette::text, true);
    else
        text (g, "Noise Spectrum", bounds.reduced (12, 5).withHeight (22), 17, Palette::text, true, juce::Justification::centredLeft);
    g.setColour (accent.withAlpha (0.25f * glowScale));
    const float glow = portrait ? 22.0f : 32.0f;
    const float dot = portrait ? 12.0f : 18.0f;
    g.fillEllipse (bounds.withSizeKeepingCentre (glow, glow).withCentre (point));
    g.setColour (accent);
    g.fillEllipse (bounds.withSizeKeepingCentre (dot, dot).withCentre (point));
    g.setColour (juce::Colours::white);
    g.drawEllipse (bounds.withSizeKeepingCentre (dot, dot).withCentre (point), 1.5f);
}

void MelodicView::mouseMove (const juce::MouseEvent& e)
{
    const int hit = !e.source.isTouch() && envelope.contains (e.position)
                  ? EnvelopeGraph (envelope, displayedPatch).hit (e.position) : -1;
    using Cursor = juce::MouseCursor;
    if (!envelopeDrag && !xyDrag.pointer)
        setMouseCursor (spectrum.contains (e.position) || hit == 1 ? Cursor::UpDownLeftRightResizeCursor
                        : hit == 0 || hit == 3 ? Cursor::LeftRightResizeCursor
                        : hit >= 2 || envelopeValues.contains (e.position) ? Cursor::UpDownResizeCursor
                        : Cursor::NormalCursor);
    const int node = hit == 2 ? -1 : hit;
    if (hoveredNode != node)
    {
        hoveredNode = node;
        repaint (envelope.getSmallestIntegerContainer());
    }
}

void MelodicView::mouseExit (const juce::MouseEvent&)
{
    slopeHandle = -1;
    if (hoveredNode >= 0)
    {
        hoveredNode = -1;
        repaint (envelope.getSmallestIntegerContainer());
    }
}

void MelodicView::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (!envelope.contains (e.position) || !WheelSteps::adjustment (e, wheel))
        return juce::Component::mouseWheelMove (e, wheel);
    if (envelopeDrag || xyDrag.pointer || wheel.isInertial || e.mods.isAnyMouseButtonDown()) return;
    // Keep a wheel gesture on its original curve as the handle moves away from the cursor.
    const double now = juce::Time::getMillisecondCounterHiRes();
    if (slopeHandle < 4 || now - slopeTime > 350 || slopePointer.getDistanceFrom (e.position) > 5)
    {
        slopePointer = e.position;
        slopeHandle = EnvelopeGraph (envelope, displayedPatch).hit (e.position);
    }
    if (slopeHandle < 4) return juce::Component::mouseWheelMove (e, wheel);
    slopeTime = now;
    const int delta = slopeWheel.readContinuous (e, wheel, 200, slopeHandle);
    if (!delta) return;
    const auto bend = EnvelopeGraph::bends[static_cast<size_t> (slopeHandle - 4)];
    controller.wheelEdit (*this, slopeHandle, "Melodic envelope", [this, bend, delta]
    {
        auto settings = controller.state.playback.melodic;
        settings.patch.set (bend, std::clamp (settings.patch.values[bend] + delta, -100, 100));
        apply (settings, "Melodic envelope");
    });
}

void MelodicView::mouseDown (const juce::MouseEvent& e)
{
    slopeHandle = -1;
    if (e.mods.isPopupMenu())
    {
        if (showModMenu && (spectrum.contains (e.position) || envelope.contains (e.position) || envelopeValues.contains (e.position)))
            showModMenu (spectrum.contains (e.position));
        return;
    }
    if (envelope.contains (e.position) || envelopeValues.contains (e.position))
    {
        editEnvelope (e);
        return;
    }
    if (spectrum.contains (e.position))
    {
        controller.finishWheelEdit();
        if (xyDrag.pointer || controller.editing()) return;
        xyDrag.start (e);
        controller.begin ("Noise Spectrum");
    }
    mouseDrag (e);
}

void MelodicView::mouseDrag (const juce::MouseEvent& e)
{
    if (envelopeDrag && envelopeDrag->pointer == e.source.getIndex())
    {
        editEnvelope (e);
        return;
    }
    if (xyDrag.pointer == e.source)
    {
        auto settings = controller.state.playback.melodic;
        auto& p = settings.patch.values;
        const auto point = xyDrag.position (e);
        p[Patch::tilt] = std::clamp (juce::roundToInt (100 * (point.x - spectrum.getX()) / spectrum.getWidth()), 0, 100);
        p[Patch::focus] = std::clamp (juce::roundToInt (100 * (spectrum.getBottom() - point.y) / spectrum.getHeight()), 0, 100);
        if (captureControls && captureControls (settings.patch, { Patch::tilt, Patch::focus }))
            updatePlayback();
        else
            apply (settings, "Noise Spectrum");
    }
}

void MelodicView::mouseUp (const juce::MouseEvent& e)
{
    if (xyDrag.pointer == e.source || (envelopeDrag && envelopeDrag->pointer == e.source.getIndex()))
    {
        envelopeDrag.reset();
        xyDrag.pointer.reset();
        if (endControlGesture) endControlGesture(); else controller.commit();
        sync();
        mouseMove (e);
    }
}

void MelodicView::visibilityChanged()
{
    if (isVisible())
    {
        controller.processor.takeMelodicHit();
        notePulse = {};
        updatePlayback (true);
    }
    if (onVisibility) onVisibility (isVisible());
    if (!isVisible())
    {
        recordMod.setToggleState (false, juce::dontSendNotification);
        hoveredNode = -1;
        controller.processor.setMelodicSolo (false);
        if (xyDrag.pointer || envelopeDrag)
        {
            envelopeDrag.reset();
            xyDrag.pointer.reset();
            controller.cancel();
        }
    }
}

bool MelodicView::keyPressed (const juce::KeyPress& key)
{
    if (browser.isVisible()) return browser.keyPressed (key);
    if (key != juce::KeyPress::escapeKey) return false;
    setVisible (false);
    return true;
}
}
