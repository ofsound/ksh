#include "KshNativeEditor.h"
#include "../platform/KshScalePresetLibrary.h"

namespace ksh::ui
{
namespace
{
    using Patch = MelodicPatch;
    struct Factory
    {
        const char* name;
        Patch patch;
    };
    constexpr std::array factory {
        Factory { "Prism Keys", {} },
        Factory { "Felt", { { 19, 64, 93, 25, 7, 49, 12, 32, 38, 22, 72 } } },
        Factory { "Wire Bells", { { 71, 34, 99, 78, 0, 66, 0, 67, 84, 9, 69 } } },
        Factory { "Mist", { { 34, 74, 69, 68, 65, 63, 77, 74, 98, 4, 57 } } },
        Factory { "Reed Choir", { { 46, 83, 90, 74, 35, 60, 85, 52, 57, 31, 60 } } },
        Factory { "Charcoal Bass", { { 17, 27, 79, 30, 3, 38, 68, 23, 0, 55, 74 } } },
        Factory { "Dust Pluck", { { 60, 46, 51, 49, 0, 29, 0, 21, 61, 25, 72 } } },
        Factory { "Halo", { { 66, 22, 97, 33, 52, 67, 50, 82, 80, 7, 58 } } }
    };
    constexpr std::array controls { Patch::resonance, Patch::harmonics, Patch::drive, Patch::filter,
        Patch::attack, Patch::decay, Patch::sustain, Patch::release, Patch::width, Patch::reverb, Patch::delay, Patch::level };
    constexpr std::array labels { "Resonance", "Harmonics", "Drive", "Filter", "Attack", "Decay", "Sustain", "Release", "Width", "Reverb", "Delay", "Level" };
    constexpr std::array pitchControls { Patch::octaveShift, Patch::semitones };
    constexpr std::array pitchNames { "Octave", "Semitone" };
    constexpr bool blackKey (size_t index)
    {
        constexpr std::array black { false, true, false, true, false, false, true, false, true, false, true, false };
        return black[index % 12];
    }
}

MelodicView::MelodicView (EditorController& editor, juce::PropertiesFile& prefs)
    : controller (editor), browser (prefs, editor.processor, true)
{
    setAlwaysOnTop (true);
    setWantsKeyboardFocus (true);
    setTitle ("Melodic synth");
    addChildComponent (browser);
    browser.onDismiss = [this] (const juce::File& folder)
    {
        lastFolder = folder;
        if (isShowing()) grabKeyboardFocus();
    };
    for (auto* button : { &power, &solo, &play, &undo, &redo, &presets, &load, &save, &done })
    {
        addAndMakeVisible (button);
        button->setTitle (button->getButtonText());
    }
    play.setVisible (controller.processor.hasStandaloneTransport());
    play.onClick = [this] { if (togglePlay) togglePlay(); };
    power.setToggleable (true);
    power.setTooltip ("Play all Note tracks and incoming MIDI through Melodic.");
    power.onClick = [this]
    {
        auto settings = controller.state.playback.melodic;
        settings.enabled = !settings.enabled;
        apply (settings, "Toggle Melodic");
    };
    solo.setToggleable (true);
    solo.setTitle ("Solo Melodic");
    solo.setTooltip ("Hear Melodic alone until you leave this view.");
    solo.onClick = [this]
    {
        if (!controller.state.playback.melodic.enabled)
            power.onClick();
        controller.processor.setMelodicSolo (!controller.processor.isMelodicSolo());
        sync();
    };
    for (size_t i = 0; i < pitchButtons.size(); ++i)
    {
        auto& button = pitchButtons[i];
        addAndMakeVisible (button);
        button.setButtonText (i % 2 ? "+" : "-");
        button.setTitle (juce::String (pitchNames[i / 2]) + (i % 2 ? " up" : " down"));
        button.onClick = [this, i]
        {
            auto settings = controller.state.playback.melodic;
            settings.patch.values[pitchControls[i / 2]] += i % 2 ? 1 : -1;
            apply (settings, pitchButtons[i].getTitle());
        };
    }
    undo.getProperties().set ("icon", "undo");
    redo.getProperties().set ("icon", "redo");
    undo.setTitle ("Undo");
    redo.setTitle ("Redo");
    undo.onClick = [this] { controller.undo(); sync(); };
    redo.onClick = [this] { controller.redo(); sync(); };
    done.onClick = [this] { setVisible (false); };
    presets.setTitle ("Factory presets");
    presets.onClick = [this] { factoryMenu(); };
    load.onClick = [this] { browse (false); };
    save.onClick = [this] { browse (true); };
    for (size_t i = 0; i < dials.size(); ++i)
    {
        auto& dial = dials[i];
        addAndMakeVisible (dial);
        dial.moduleDial = false;
        dial.configure (controls[i] == Patch::filter ? TrackSound::filter : TrackSound::drive, labels[i]);
        if (controls[i] == Patch::filter)
        {
            dial.setTooltip ("Hold or right-click for filter style. Double-click to type.");
            dial.chooseType = [this] (int style)
            {
                auto settings = controller.state.playback.melodic;
                settings.patch.values[Patch::filterType] = style;
                apply (settings, "Melodic filter style");
            };
        }
        dial.setDoubleClickReturnValue (true, Patch {}.values[controls[i]]);
        dial.wheelController = &controller;
        dial.onDragStart = [this, i] { controller.begin ("Melodic " + juce::String (labels[i])); };
        dial.onDragEnd = [this] { controller.commit(); sync(); };
        dial.onValueChange = [this, i]
        {
            auto settings = controller.state.playback.melodic;
            settings.patch.values[controls[i]] = juce::roundToInt (dials[i].getValue());
            apply (settings, "Melodic " + juce::String (labels[i]));
        };
    }
}

MelodicView::~MelodicView()
{
    controller.processor.setMelodicSolo (false);
    releaseKeys();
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
        epoch = controller.state.documentEpoch;
        current = juce::File();
        selected = {};
        xyPointer.reset();
        releaseKeys();
    }
    browser.refreshCurrentProject();
    const auto& settings = controller.state.playback.melodic;
    if (!settings.enabled)
        controller.processor.setMelodicSolo (false);
    solo.setToggleState (controller.processor.isMelodicSolo(), juce::dontSendNotification);
    for (size_t i = 0; i < pitchControls.size(); ++i)
    {
        const int limit = i == 0 ? 3 : 12;
        const int value = settings.patch.values[pitchControls[i]];
        pitchButtons[i * 2].setEnabled (value > -limit);
        pitchButtons[i * 2 + 1].setEnabled (value < limit);
    }
    power.setToggleState (settings.enabled, juce::dontSendNotification);
    power.setButtonText (settings.enabled ? "Melodic On" : "Melodic Off");
    play.setButtonText (controller.processor.isStandaloneTransportPlaying() ? "Stop" : "Play");
    undo.setEnabled (controller.canUndo());
    redo.setEnabled (controller.canRedo());
    juce::String title = "Custom";
    for (const auto& entry : factory)
        if (entry.patch == settings.patch)
            title = entry.name;
    if (current != juce::File())
        title = selected.name + (selected.patch == settings.patch ? "" : " *");
    presets.setButtonText (title + juce::String::fromUTF8 ("  ▾"));
    for (size_t i = 0; i < dials.size(); ++i)
    {
        dials[i].accent = Palette::accent;
        if (controls[i] == Patch::filter)
            dials[i].effectType = settings.patch.values[Patch::filterType];
        dials[i].setValue (settings.patch.values[controls[i]], juce::dontSendNotification);
    }
    repaint();
}

void MelodicView::factoryMenu()
{
    juce::PopupMenu menu;
    menu.addSectionHeader ("Factory presets");
    int id = 0;
    for (const auto& entry : factory)
        menu.addItem (++id, entry.name, true, entry.patch == controller.state.playback.melodic.patch);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (presets).withParentComponent (this)
                         .withStandardItemHeight (42).withMinimumWidth (180),
                         [safe = SafePointer<MelodicView> (this)] (int result)
    {
        if (!safe || result <= 0) return;
        safe->current = juce::File();
        safe->selected = {};
        safe->apply ({ true, factory[static_cast<size_t> (result - 1)].patch }, "Load Melodic preset");
    });
}

void MelodicView::browse (bool saving)
{
    releaseKeys();
    juce::File local, cloud;
   #if JUCE_IOS
    const auto library = controller.processor.getIOSProjectLibrary();
    local = library->localDirectory().getSiblingFile ("Melodic");
    if (library->directory() != library->localDirectory())
        cloud = library->directory().getSiblingFile ("Melodic");
   #elif JUCE_MAC
    local = MacProjectFiles::documentsDirectory().getChildFile ("ofsound/KSH/Melodic");
    if (auto colors = MacProjectFiles::iCloudColorsDirectory(); colors != juce::File())
        cloud = colors.getSiblingFile ("Melodic");
   #else
    local = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("ofsound/KSH/Melodic");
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
                  lastFolder == juce::File() ? local : lastFolder, { {}, cloud, {}, false });
}

void MelodicView::resized()
{
    auto area = getLocalBounds().reduced (getHeight() < 500 ? 8 : 18);
    auto header = area.removeFromTop (44);
    const auto place = [&] (juce::TextButton& button, int w) { button.setBounds (header.removeFromLeft (w).reduced (2, 0)); };
    const bool compact = getWidth() < 850;
    place (power, compact ? 100 : 112);
    place (solo, compact ? 58 : 72);
    if (play.isVisible()) place (play, compact ? 58 : 74);
    place (undo, 46);
    place (redo, 46);
    done.setBounds (header.removeFromRight (compact ? 60 : 84).reduced (2, 0));
    save.setBounds (header.removeFromRight (compact ? 56 : 76).reduced (2, 0));
    load.setBounds (header.removeFromRight (compact ? 56 : 76).reduced (2, 0));
    presets.setBounds (header.reduced (6, 0));
    area.removeFromTop (10);
    auto keys = area.removeFromBottom (std::clamp (getHeight() / 5, 54, 132)).toFloat();
    const float unit = keys.getWidth() / 14;
    for (size_t i = 0; i < keyboard.size(); ++i)
        keyboard[i] = blackKey (i) ? keys.withWidth (unit * 0.6f).withHeight (keys.getHeight() * 0.62f).translated (-unit * 0.3f, 0)
                                   : keys.removeFromLeft (unit).reduced (1, 0);
    area.removeFromBottom (10);
    auto left = area.removeFromLeft (area.getWidth() * 46 / 100);
    auto pitch = left.removeFromBottom (42);
    for (size_t i = 0; i < pitchControls.size(); ++i)
    {
        auto group = pitch.removeFromLeft (left.getWidth() / 2).reduced (3, 0);
        group = group.withSizeKeepingCentre (std::min (group.getWidth(), 218), 42);
        pitchButtons[2 * i].setBounds (group.removeFromLeft (42));
        pitchButtons[2 * i + 1].setBounds (group.removeFromRight (42));
        pitchLabels[i] = group;
    }
    spectrum = left.withTrimmedBottom (6).toFloat().reduced (3);
    area.removeFromLeft (10);
    for (int row = 0; row < 3; ++row)
    {
        auto strip = area.removeFromTop (area.getHeight() / (3 - row));
        for (int col = 0; col < 4; ++col)
            dials[static_cast<size_t> (row * 4 + col)].setBounds (strip.removeFromLeft (strip.getWidth() / (4 - col)));
    }
    browser.setBounds (getLocalBounds());
}

void MelodicView::paint (juce::Graphics& g)
{
    g.fillAll (Palette::shell);
    const auto& settings = controller.state.playback.melodic;
    const auto& p = settings.patch.values;
    const auto accent = Palette::accent;
    for (size_t i = 0; i < pitchControls.size(); ++i)
    {
        const int value = p[pitchControls[i]];
        text (g, juce::String (pitchNames[i]) + (value > 0 ? " +" : " ") + juce::String (value),
              pitchLabels[i].toFloat(), 15, value ? accent : Palette::text, true);
    }
    const auto point = spectrum.getRelativePoint (static_cast<float> (p[Patch::tilt]) / 100, 1 - static_cast<float> (p[Patch::focus]) / 100);
    g.setGradientFill (juce::ColourGradient (Palette::app.interpolatedWith (accent, 0.32f), point, Palette::app,
                                              point.translated (spectrum.getWidth() * 0.62f, 0), true));
    g.fillRoundedRectangle (spectrum, 10);
    g.setColour (accent.withAlpha (0.35f));
    g.drawRoundedRectangle (spectrum, 10, 1);
    for (int i = 1; i < 8; ++i)
    {
        const float t = static_cast<float> (i) / 8;
        g.setColour (accent.withAlpha (i == 4 ? 0.26f : 0.1f));
        g.drawVerticalLine (juce::roundToInt (spectrum.getRelativePoint (t, 0.0f).x), spectrum.getY(), spectrum.getBottom());
        g.drawHorizontalLine (juce::roundToInt (spectrum.getRelativePoint (0.0f, t).y), spectrum.getX(), spectrum.getRight());
    }
    juce::Path curve;
    for (int i = 0; i <= 128; ++i)
    {
        const float t = static_cast<float> (i) / 128;
        const float octave = t * 10 - 5;
        const float db = static_cast<float> (settings.patch.spectrumDb (octave));
        const auto pos = spectrum.getRelativePoint (t, 0.5f - db / 84);
        if (i == 0) curve.startNewSubPath (pos);
        else curve.lineTo (pos);
    }
    g.setColour (accent.withAlpha (0.75f));
    g.strokePath (curve, juce::PathStrokeType (2));
    curve.lineTo (spectrum.getBottomRight());
    curve.lineTo (spectrum.getBottomLeft());
    curve.closeSubPath();
    g.setColour (accent.withAlpha (0.09f));
    g.fillPath (curve);
    auto labelsArea = spectrum.reduced (12, 5);
    text (g, "Spectrum XY", labelsArea.removeFromTop (22), 17, Palette::text, true, juce::Justification::centredLeft);
    text (g, "Focus", labelsArea.withHeight (18), 14, Palette::muted, true);
    auto bottom = labelsArea.removeFromBottom (20);
    text (g, "Scoop", bottom, 14, Palette::muted, true);
    text (g, "Dark", bottom, 14, Palette::text, true, juce::Justification::centredLeft);
    text (g, "Bright", bottom, 14, Palette::text, true, juce::Justification::centredRight);
    g.setColour (accent.withAlpha (0.25f));
    g.fillEllipse (spectrum.withSizeKeepingCentre (32, 32).withCentre (point));
    g.setColour (accent);
    g.fillEllipse (spectrum.withSizeKeepingCentre (18, 18).withCentre (point));
    g.setColour (juce::Colours::white);
    g.drawEllipse (spectrum.withSizeKeepingCentre (18, 18).withCentre (point), 1.5f);
    for (const bool black : { false, true })
        for (size_t i = 0; i < keyboard.size(); ++i)
            if (blackKey (i) == black)
            {
                const bool held = std::any_of (touches.begin(), touches.end(), [i] (auto t) { return t.second == static_cast<int> (i); });
                g.setColour (held ? accent : black ? Palette::app : Palette::text.withAlpha (0.86f));
                g.fillRoundedRectangle (keyboard[i], 4);
                if (i % 12 == 0)
                    text (g, i == 0 ? "C3" : "C4", keyboard[i].withTrimmedTop (keyboard[i].getHeight() - 22), 14, Palette::app, true);
            }
}

void MelodicView::mouseDown (const juce::MouseEvent& e)
{
    if (spectrum.contains (e.position))
    {
        controller.finishWheelEdit();
        if (xyPointer || controller.editing()) return;
        xyPointer = e.source.getIndex();
        controller.begin ("Spectrum XY");
    }
    else if (e.position.y >= keyboard[0].getY())
    {
        touches[e.source.getIndex()] = -1;
        if (!controller.state.playback.melodic.enabled)
            power.onClick();
    }
    mouseDrag (e);
}

void MelodicView::mouseDrag (const juce::MouseEvent& e)
{
    if (xyPointer == e.source.getIndex())
    {
        auto settings = controller.state.playback.melodic;
        auto& p = settings.patch.values;
        p[Patch::tilt] = std::clamp (juce::roundToInt (100 * (e.position.x - spectrum.getX()) / spectrum.getWidth()), 0, 100);
        p[Patch::focus] = std::clamp (juce::roundToInt (100 * (spectrum.getBottom() - e.position.y) / spectrum.getHeight()), 0, 100);
        apply (settings, "Spectrum XY");
    }
    else if (auto it = touches.find (e.source.getIndex()); it != touches.end())
    {
        it->second = -1;
        for (size_t i = 0; i < keyboard.size(); ++i)
            if (keyboard[i].contains (e.position))
            {
                it->second = static_cast<int> (i);
                if (blackKey (i)) break;
            }
        updateKeys();
    }
}

void MelodicView::mouseUp (const juce::MouseEvent& e)
{
    if (xyPointer == e.source.getIndex())
    {
        xyPointer.reset();
        controller.commit();
        sync();
    }
    if (touches.erase (e.source.getIndex()))
        updateKeys();
}

void MelodicView::updateKeys()
{
    uint32_t mask = 0;
    for (const auto& [pointer, key] : touches)
        if (key >= 0) mask |= 1u << key;
    controller.processor.setMelodicKeys (mask);
    repaint();
}

void MelodicView::releaseKeys()
{
    touches.clear();
    controller.processor.setMelodicKeys (0);
}

void MelodicView::visibilityChanged()
{
    if (!isVisible())
    {
        controller.processor.setMelodicSolo (false);
        releaseKeys();
        if (xyPointer)
        {
            xyPointer.reset();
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
