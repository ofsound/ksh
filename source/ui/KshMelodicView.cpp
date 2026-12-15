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
        Patch::width, Patch::reverb, Patch::delay, Patch::level };
    constexpr std::array labels { "Resonance", "Harmonics", "Drive", "Filter", "Width", "Reverb", "Delay", "Level" };
    constexpr std::array pitchControls { Patch::octaveShift, Patch::semitones };
    constexpr std::array pitchNames { "Octave", "Semitone" };
}

MelodicView::MelodicView (EditorController& editor, juce::PropertiesFile& prefs)
    : controller (editor), browser (prefs, editor.processor, true)
{
    setWantsKeyboardFocus (true);
    setTitle ("Melodic synth");
    addChildComponent (browser);
    browser.onDismiss = [this] (const juce::File& folder)
    {
        lastFolder = folder;
        if (isShowing()) grabKeyboardFocus();
    };
    for (auto* button : { &power, &solo, &undo, &redo, &presets, &load, &save, &done })
    {
        addAndMakeVisible (button);
        button->setTitle (button->getButtonText());
    }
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
    presets.getProperties().set ("dropdown", true);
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
            dial.setTooltip ("Right-click or touch and hold for filter style. Double-click to reset.");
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
        envelopeDrag.reset();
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
    undo.setEnabled (controller.canUndo());
    redo.setEnabled (controller.canRedo());
    juce::String title = "Custom";
    for (const auto& entry : factory)
        if (entry.patch == settings.patch)
            title = entry.name;
    if (current != juce::File())
        title = selected.name + (selected.patch == settings.patch ? "" : " *");
    presets.setButtonText (title);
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
    juce::StringArray names;
    int selectedIndex = -1;
    for (const auto& entry : factory)
    {
        if (entry.patch == controller.state.playback.melodic.patch) selectedIndex = names.size();
        names.add (entry.name);
    }
    factoryList.open (std::move (names), selectedIndex, [this] (int index)
    {
        current = juce::File();
        selected = {};
        apply ({ true, factory[static_cast<size_t> (index)].patch }, "Load Melodic preset");
    });
}

void MelodicView::browse (bool saving)
{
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
    place (undo, 46);
    place (redo, 46);
    done.setBounds (header.removeFromRight (compact ? 60 : 84).reduced (2, 0));
    save.setBounds (header.removeFromRight (compact ? 56 : 76).reduced (2, 0));
    load.setBounds (header.removeFromRight (compact ? 56 : 76).reduced (2, 0));
    presets.setBounds (header.reduced (6, 0));
    area.removeFromTop (10);
    auto left = area.removeFromLeft (area.getWidth() * 46 / 100);
    area.removeFromLeft (10);
    const int dialHeight = std::clamp (area.getHeight() / 3, 64, 148);
    auto tone = left.removeFromBottom (std::max (dialHeight, left.getHeight() - left.getWidth()));
    tone = tone.withSizeKeepingCentre (tone.getWidth(), std::min (tone.getHeight(), 152));
    for (int i = 0; i < 3; ++i)
        dials[static_cast<size_t> (i)].setBounds (tone.removeFromLeft (tone.getWidth() / (3 - i)));
    spectrum = left.withTrimmedBottom (4).toFloat().reduced (3);
    envelope = area.toFloat().reduced (3).withHeight (spectrum.getHeight() * 0.5f);
    area.setTop (juce::roundToInt (envelope.getBottom()));
    const bool shortPanel = area.getHeight() < 182;
    const int minimumControls = shortPanel ? 84 : 126;
    auto strip = area.removeFromBottom (std::min (dialHeight, std::max (42, area.getHeight() - minimumControls)));
    for (int i = 3; i < 8; ++i)
        dials[static_cast<size_t> (i)].setBounds (strip.removeFromLeft (strip.getWidth() / (8 - i)));
    const int spare = std::max (0, area.getHeight() - minimumControls);
    area.removeFromTop (spare / 6);
    if (shortPanel)
    {
        auto values = area.removeFromTop (42).toFloat();
        envelopeTabs = values.removeFromLeft (100);
        envelopeValues = values;
    }
    else
    {
        envelopeTabs = area.removeFromTop (42).toFloat().withSizeKeepingCentre (160, 42);
        envelopeValues = area.removeFromTop (42 + std::min (30, spare / 3)).toFloat();
    }
    auto pitch = area.withSizeKeepingCentre (area.getWidth(), 42);
    for (size_t i = 0; i < pitchControls.size(); ++i)
    {
        auto group = pitch.removeFromLeft (area.getWidth() / 2).reduced (3, 0);
        group = group.withSizeKeepingCentre (std::min (group.getWidth(), 240), 42);
        pitchButtons[2 * i].setBounds (group.removeFromLeft (42));
        pitchButtons[2 * i + 1].setBounds (group.removeFromRight (42));
        pitchLabels[i] = group;
    }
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
        static constexpr float travel = 0.23f;

        // The hold is illustrative. Give time stages independent lengths,
        // borrowing space from the hold only when long ramps need it.
        static float endPosition (float duration)
        {
            return duration + 0.45f - 0.8f * std::max (0.0f, duration - 0.5f);
        }
        static float durationAt (float end)
        {
            return end - 0.45f + 4 * std::max (0.0f, end - 0.95f);
        }

        EnvelopeGraph (juce::Rectangle<float> box, const Patch& patch)
        {
            plot = box.reduced (21, 14).withTrimmedTop (box.getHeight() < 145 ? 0 : 23);
            const auto norm = [&] (Patch::Control c) { return static_cast<float> (patch.values[c]) * 0.01f; };
            const float a = 0.02f + travel * norm (Patch::attack);
            const float d = 0.02f + travel * norm (Patch::decay);
            const float r = 0.02f + travel * norm (Patch::release);
            const float end = endPosition (a + d + r);
            const float y = 1 - std::sqrt (norm (Patch::sustain));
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
                consider (at (i, 0.5f), static_cast<int> (i) + 4);
            }
            if (result >= 0) return result;
            if (pos.x >= nodes[2].x && pos.x <= nodes[3].x && std::abs (pos.y - nodes[2].y) <= 22)
                return 2;
            for (auto i : ramps)
                for (int j = 0; j <= 32; ++j)
                    consider (at (i, static_cast<float> (j) / 32), static_cast<int> (i) + 4);
            return result;
        }
    };
}

void MelodicView::paintEnvelope (juce::Graphics& g)
{
    const auto& patch = controller.state.playback.melodic.patch;
    const EnvelopeGraph graph (envelope, patch);
    const auto accent = Palette::accent;
    const auto pointColour = Palette::orangeAccent;
    const auto plot = graph.plot;
    g.setColour (Palette::app);
    g.fillRoundedRectangle (envelope, 9);
    g.setColour (accent.withAlpha (0.35f));
    g.drawRoundedRectangle (envelope, 9, 1);
    if (envelope.getHeight() >= 145)
        text (g, "Amp", envelope.reduced (12, 5).removeFromTop (22), 17, accent, true, juce::Justification::centredLeft);

    g.setColour (accent.withAlpha (0.7f));
    for (const float dx : { -1.0f, 1.0f })
        for (const float dy : { -1.0f, 1.0f })
        {
            const auto p = plot.getCentre() + juce::Point<float> (dx * (plot.getWidth() / 2 + 8), dy * (plot.getHeight() / 2 + 5));
            g.drawLine (p.x, p.y, p.x - dx * 12, p.y, 1.5f);
            g.drawLine (p.x, p.y, p.x, p.y - dy * 10, 1.5f);
        }
    juce::Path line;
    line.startNewSubPath (graph.nodes[0]);
    for (size_t i = 0; i < 4; ++i)
        for (int j = 1; j <= 64; ++j)
            line.lineTo (graph.at (i, static_cast<float> (j) / 64));
    g.setColour (accent);
    g.strokePath (line, juce::PathStrokeType (2.7f, juce::PathStrokeType::curved));
    const int active = envelopeDrag ? envelopeDrag->handle : -1;
    for (const auto i : graph.ramps)
    {
        auto square = juce::Rectangle<float> (10, 10).withCentre (graph.nodes[graph.ends[i]]);
        g.setColour (pointColour);
        if (active == static_cast<int> (i) || i == 3) g.fillRect (square);
        else g.drawRect (square, 2);
        const auto p = graph.at (i, 0.5f);
        juce::Path diamond;
        diamond.addQuadrilateral (p.x, p.y - 5, p.x + 5, p.y, p.x, p.y + 5, p.x - 5, p.y);
        g.setColour (Palette::app);
        g.fillPath (diamond);
        g.setColour (active == 4 + static_cast<int> (i) ? Palette::text : pointColour);
        g.strokePath (diamond, juce::PathStrokeType (1.7f));
    }
    const bool slopes = envelopeDrag ? active >= 4 : showingSlopes;
    auto tabs = envelopeTabs;
    for (const bool slope : { false, true })
    {
        auto tab = tabs.removeFromLeft (envelopeTabs.getWidth() / 2);
        text (g, slope ? "Slope" : "Time", tab, 17, slope == slopes ? Palette::text : Palette::muted, true);
        if (slope == slopes)
        {
            g.setColour (accent);
            g.fillRect (tab.removeFromBottom (2).reduced (8, 0));
        }
    }
    auto fields = envelopeValues;
    g.setColour (Palette::border);
    g.drawLine (fields.getX(), fields.getY(), fields.getRight(), fields.getY());
    const bool tall = fields.getHeight() > 52;
    for (size_t i = 0; i < 4; ++i)
    {
        if (slopes && i == 2) continue;
        const auto stage = graph.stages[i];
        const auto seconds = patch.seconds (stage);
        const int level = patch.values[Patch::sustain];
        const auto value = slopes ? juce::String (graph.slopes[i]) + "%"
                         : i == 2 ? (level == 0 ? juce::String::fromUTF8 ("−∞ dB") : juce::String (20 * std::log10 (level * 0.01), 1) + " dB")
                         : seconds < 0.01f ? juce::String (seconds * 1000, 2) + " ms"
                         : seconds < 1 ? juce::String (juce::roundToInt (seconds * 1000)) + " ms" : juce::String (seconds, 2) + " s";
        auto field = fields.removeFromLeft (envelopeValues.getWidth() / (slopes ? 3.0f : 4.0f));
        const auto name = juce::String::charToString ("ADSR"[i]);
        text (g, name, field.removeFromTop (field.getHeight() * 0.48f), tall ? 17 : 14, Palette::muted, true);
        text (g, value, field, tall ? 20 : 16, active >= 0 && active % 4 == static_cast<int> (i) ? Palette::text : accent, true);
    }
}

void MelodicView::editEnvelope (const juce::MouseEvent& e)
{
    auto settings = controller.state.playback.melodic;
    if (!envelopeDrag)
    {
        controller.finishWheelEdit();
        if (xyPointer || controller.editing()) return;
        const bool readout = envelopeValues.contains (e.position);
        int handle = -1;
        if (readout)
        {
            const float x = (e.position.x - envelopeValues.getX()) / envelopeValues.getWidth();
            const auto column = std::min<size_t> (static_cast<size_t> (x * (showingSlopes ? 3 : 4)), showingSlopes ? 2 : 3);
            handle = showingSlopes ? 4 + static_cast<int> (EnvelopeGraph::ramps[column]) : static_cast<int> (column);
        }
        else
            handle = EnvelopeGraph (envelope, settings.patch).hit (e.position);
        if (handle < 0) return;
        envelopeDrag = EnvelopeDrag { e.source.getIndex(), handle, settings.patch, readout };
        controller.begin ("Melodic envelope");
        repaint();
        return;
    }
    if (envelopeDrag->pointer != e.source.getIndex()) return;
    const auto& original = envelopeDrag->original;
    const EnvelopeGraph graph (envelope, original);
    const auto handle = envelopeDrag->handle;
    const auto i = static_cast<size_t> (handle % 4);
    const auto drag = e.position - e.mouseDownPosition;
    const auto change = [&] (Patch::Control control, float delta, int minimum = 0)
    {
        settings.patch.values[control] = std::clamp (original.values[control] + juce::roundToInt (delta), minimum, 100);
    };
    if (handle >= 4)
    {
        const float direction = envelopeDrag->readout && i != 0 ? 1.0f : -1.0f;
        change (graph.bends[i], direction * drag.y * 200 / std::clamp (graph.plot.getHeight(), 100.0f, 220.0f), -100);
    }
    else if (envelopeDrag->readout)
        change (graph.stages[i], -drag.y * 0.75f);
    else
    {
        if (i != 2)
        {
            float dx = drag.x / graph.plot.getWidth();
            if (i == 3)
            {
                const float end = (graph.nodes[4].x - graph.plot.getX()) / graph.plot.getWidth();
                dx = graph.durationAt (end + dx) - graph.durationAt (end);
            }
            change (graph.stages[i], dx * 100 / graph.travel);
        }
        if (i == 1 || i == 2)
        {
            const float level = std::clamp ((graph.plot.getBottom() - graph.nodes[2].y - drag.y) / graph.plot.getHeight(), 0.0f, 1.0f);
            settings.patch.values[Patch::sustain] = juce::roundToInt (100 * level * level);
        }
    }
    apply (settings, "Melodic envelope");
}

void MelodicView::paint (juce::Graphics& g)
{
    g.fillAll (Palette::shell);
    paintEnvelope (g);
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
}

void MelodicView::mouseDown (const juce::MouseEvent& e)
{
    if (envelopeTabs.contains (e.position))
    {
        showingSlopes = e.position.x >= envelopeTabs.getCentreX();
        repaint();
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
        if (xyPointer || controller.editing()) return;
        xyPointer = e.source.getIndex();
        controller.begin ("Spectrum XY");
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
    if (xyPointer == e.source.getIndex())
    {
        auto settings = controller.state.playback.melodic;
        auto& p = settings.patch.values;
        p[Patch::tilt] = std::clamp (juce::roundToInt (100 * (e.position.x - spectrum.getX()) / spectrum.getWidth()), 0, 100);
        p[Patch::focus] = std::clamp (juce::roundToInt (100 * (spectrum.getBottom() - e.position.y) / spectrum.getHeight()), 0, 100);
        apply (settings, "Spectrum XY");
    }
}

void MelodicView::mouseUp (const juce::MouseEvent& e)
{
    if (xyPointer == e.source.getIndex() || (envelopeDrag && envelopeDrag->pointer == e.source.getIndex()))
    {
        envelopeDrag.reset();
        xyPointer.reset();
        controller.commit();
        sync();
    }
}

void MelodicView::visibilityChanged()
{
    if (onVisibility) onVisibility (isVisible());
    if (!isVisible())
    {
        controller.processor.setMelodicSolo (false);
        if (xyPointer || envelopeDrag)
        {
            envelopeDrag.reset();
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
