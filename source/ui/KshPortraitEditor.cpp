#include "KshPortraitEditor.h"
#include "KshNativeEditor.h"

namespace ksh::ui
{
namespace
{
    using R = juce::Rectangle<float>;
    using P = Palette;
    R tile (R r, int column, int columns, int row = 0, int rows = 1)
    {
        const float w = r.getWidth() / static_cast<float> (columns);
        const float h = r.getHeight() / static_cast<float> (rows);
        return { r.getX() + w * static_cast<float> (column), r.getY() + h * static_cast<float> (row), w, h };
    }
    double now() { return juce::Time::getMillisecondCounterHiRes(); }
    constexpr std::array rates { "4n", "4nt", "8n", "8nt", "16n", "16nt", "32n", "32nt" };
    constexpr std::array durations { 1, 2, 4, 8, 16 };
    constexpr std::array synthKeys { MelodicPatch::tilt, MelodicPatch::focus, MelodicPatch::impact,
        MelodicPatch::attack, MelodicPatch::decay, MelodicPatch::sustain, MelodicPatch::release,
        MelodicPatch::filter, MelodicPatch::filterResonance, MelodicPatch::reverb, MelodicPatch::delay, MelodicPatch::level };
}

// Use the same layout pass for hit testing and painting. Gutters belong to
// their nearest control, including the space between the sixteen pads.
struct PortraitEditor::Canvas
{
    juce::Graphics* g;
    Point point;
    Target& result;
    void hit (Rect r, Target t) const
    {
        if (!g && r.contains (point)) result = t;
    }
    void fill (Rect r, Colour ink, float radius = 10) const
    {
        if (!g || r.isEmpty()) return;
        g->setColour (ink);
        g->fillRoundedRectangle (r, radius);
    }
    void ring (Rect r, Colour ink) const
    {
        if (!g) return;
        g->setColour (ink);
        g->drawRoundedRectangle (r, 11, 2);
    }
    void label (Rect r, String s, float size = 16, Colour ink = P::text) const
    {
        if (g) text (*g, s, r, size, ink, true);
    }
    void button (Rect r, Target t, String s, bool on = false, Colour ink = P::accent) const
    {
        hit (r, t);
        fill (r.reduced (3), on ? ink : P::surface);
        label (r.reduced (4), s, 16, on ? ink.contrasting() : t.action == Action::none ? P::faint : P::text);
    }
    void fader (Rect r, Target t, String title, String value, Colour ink) const
    {
        hit (r, t);
        fill (r.reduced (3), P::surface);
        auto inner = r.reduced (7, 6);
        auto bar = inner.removeFromBottom (5);
        label (inner.removeFromTop (inner.getHeight() * 0.43f), title, 14, P::muted);
        label (inner, value, 20);
        fill (bar, P::border, 2);
        const auto ratio = static_cast<float> (t.value - t.minimum) / static_cast<float> (juce::jmax (1, t.maximum - t.minimum));
        fill (bar.withWidth (bar.getWidth() * juce::jlimit (0.0f, 1.0f, ratio)), ink, 2);
    }
};

PortraitEditor::PortraitEditor (NativeEditor& editor) : host (editor), c (editor.controller), p (c.state.playback)
{
    setOpaque (true);
    setComponentID ("portrait");
    auto& prefs = host.samplePreferences();
    follow = prefs.getBoolValue ("portraitFollow", false);
    values = prefs.getBoolValue ("portraitValues", false);
    fixed = prefs.getBoolValue ("portraitFixed", true);
    velocity = juce::jlimit (1, 127, prefs.getIntValue ("portraitVelocity", 100));
}

PortraitEditor::~PortraitEditor()
{
    deactivate();
}

void PortraitEditor::activate()
{
    if (!attached)
    {
        host.cancelCompactGestures();
        host.setTempoOpen (false);
        if (host.patternPicker.isVisible()) host.patternPicker.dismiss();
        juce::PopupMenu::dismissAllActiveMenus();
        c.commit();
        c.copySource = -1;
        c.poll();
        attached = true;
        setLookAndFeel (&host.getLookAndFeel());
        host.projectBrowser.portraitPhone = true;
        addChildComponent (host.projectBrowser);
        addChildComponent (host.discardChanges);
        resized();
        reconcile();
        if (host.jamTarget)
        {
            settings = false;
            page = Page::play;
        }
        startTimerHz (30);
    }
    setVisible (true);
    repaint();
}

void PortraitEditor::deactivate()
{
    if (!attached) return;
    stopTimer();
    cancelTouch();
    attached = false;
    host.projectBrowser.portraitPhone = false;
    host.addChildComponent (host.projectBrowser);
    host.addChildComponent (host.discardChanges);
    setVisible (false);
    host.sync();
}

void PortraitEditor::visibilityChanged()
{
    if (!isVisible()) cancelTouch();
}

void PortraitEditor::resized()
{
    cancelTouch();
    if (!attached) return;
    firstPattern = std::min (firstPattern, Constants::sourceCount - slots());
    firstTrack = std::min (firstTrack, std::max (0, p.channelCount - slots()));
    host.projectBrowser.setBounds (getLocalBounds());
    host.projectBrowser.setTrackArea (getLocalBounds(), true);
    host.discardChanges.setBounds (getLocalBounds());
}

int PortraitEditor::length() const
{
    return c.source() < 0 ? 0 : p.sourceSettings[static_cast<size_t> (c.source())].stepCount;
}

int PortraitEditor::slots() const { return getWidth() >= 370 ? 6 : 5; }

void PortraitEditor::selectTrack (int index)
{
    track = juce::jlimit (0, juce::jmax (0, p.channelCount - 1), index);
    firstTrack = juce::jlimit (0, juce::jmax (0, p.channelCount - slots()), (track / slots()) * slots());
    inspected = -1;
}

void PortraitEditor::reconcile()
{
    const bool replaced = epoch != c.state.documentEpoch;
    if (replaced)
    {
        epoch = c.state.documentEpoch;
        selectTrack (0);
        firstRow = firstBlock = block = 0;
        settings = overview = false;
        page = Page::grid;
    }
    if (replaced || lastSource != c.source())
    {
        lastSource = c.source();
        firstStep = overviewStart = 0;
        firstPattern = juce::jlimit (0, Constants::sourceCount - slots(), (lastSource / slots()) * slots());
        inspected = -1;
    }
    if (inspected >= 0 && owner ({ track, inspected }) != Location { track, inspected }) inspected = -1;
    if (track >= p.channelCount) selectTrack (0);
    if (overviewStart >= length() || replaced) overviewStart = 0;
    if (inspected >= length()) inspected = -1;
    firstStep = juce::jlimit (0, std::max (0, length() - 1) / 16 * 16, firstStep);
    block = juce::jlimit (0, std::max (0, p.song.count - 1), block);
    firstBlock = juce::jlimit (0, std::max (0, p.song.count - 1), firstBlock);
    firstRow = juce::jlimit (0, std::max (0, p.channelCount - 1), firstRow);
}

void PortraitEditor::timerCallback()
{
    if (!isShowing()) return;
    c.processor.emitPendingNoteHitsForUi();
    c.poll();
    if (touch && !current()) cancelTouch();
    reconcile();
    const int tempo = juce::roundToInt (c.processor.getStandaloneTempoBpm());
    const bool playing = c.processor.isStandaloneTransportPlaying();
    const bool recording = c.processor.isPatternRecordingEnabled();
    const bool jam = host.jamTarget && c.processor.pollJamCapture();
    bool dirty = revision != c.state.revision || lastStep != c.playingStep || tempo != lastTempo
        || playing != lastPlaying || recording != lastRecording || capturing != jam;
    lastStep = c.playingStep;
    lastTempo = tempo;
    lastPlaying = playing;
    lastRecording = recording;
    capturing = jam;
    revision = c.state.revision;
    if (follow && !touch && inspected < 0 && playing && lastStep > 0 && lastStep <= length())
        firstStep = (lastStep - 1) / 16 * 16;
    for (auto& flash : flashes)
        if (flash > 0 && flash <= now()) { flash = 0; dirty = true; }
    // A source hit may be off-grid due to swing, nudge, splits or a short loop.
    const auto time = now();
    const auto& hits = c.sourceFlashes[static_cast<size_t> (track)];
    const bool lit = std::any_of (hits.begin(), hits.end(), [time] (double until) { return until > time; });
    dirty = dirty || lit || flashing;
    flashing = lit;
    if (touch && !touch->dragged && touch->target.action == Action::step && now() - touch->started >= 370)
    {
        inspect (touch->target.index);
        touch.reset();
        dirty = true;
    }
    if (dirty) repaint();
}

void PortraitEditor::inspect (int key)
{
    selectTrack (key / Constants::maxSteps);
    inspected = key % Constants::maxSteps;
    firstStep = inspected / 16 * 16;
    overview = false;
}

PortraitEditor::String PortraitEditor::name (int index) const
{
    const auto& channel = p.channels[static_cast<size_t> (index)];
    if (!channel.label.empty() && channel.label != std::to_string (index + 1)) return String (channel.label);
    if (channel.controller) return "CC" + String (channel.ccNumber);
    if (!channel.sound.enabled) return juce::MidiMessage::getMidiNoteName (channel.note, true, true, 4);
    return String (channel.soundName()) + (channel.sound.selected == TrackSound::fxModule ? " " + String (index + 1) : "");
}

PortraitEditor::Colour PortraitEditor::colour (int index) const { return P::channel (index, c.drumColors); }

Location PortraitEditor::owner (Location loc) const
{
    const auto loop = c.loop (loc.channel);
    if (loc.step < loop.loopStart || loc.step >= loop.loopStart + loop.loopLength || loc.step >= length()) return {};
    if (c.cell (loc).enabled) return loc;
    for (int s = loc.step - 1; s >= loop.loopStart; --s)
    {
        const Location earlier { loc.channel, s };
        const auto& cell = c.cell (earlier);
        if (!cell.enabled) continue;
        if (s + cell.span > loc.step && c.canFitSpan (earlier, cell.span)) return earlier;
        break;
    }
    return loc;
}

void PortraitEditor::paint (juce::Graphics& g)
{
    g.fillAll (P::app);
    Target unused;
    render (&g, {}, unused);
}

PortraitEditor::Target PortraitEditor::targetAt (Point point)
{
    Target result;
    render (nullptr, point, result);
    return result;
}

void PortraitEditor::render (juce::Graphics* graphics, Point point, Target& result)
{
    Canvas v { graphics, point, result };
    auto area = getLocalBounds().toFloat().reduced (getWidth() < 370 ? 5.0f : 10.0f, 3);
    auto header = area.removeFromTop (getHeight() < 700 ? 46.0f : 54.0f);
    const bool jam = host.jamTarget.has_value();
    const bool running = c.processor.isStandaloneTransportPlaying() || c.processor.isStandaloneLaunchPending();
    const auto menu = header.removeFromLeft (52);
    v.hit (menu, { Action::menu });
    if (settings) v.label (menu, "Done", 16, P::accent);
    else if (graphics) phoneMenu::drawIcon (*graphics, phoneMenu::gear, menu.withSizeKeepingCentre (26, 26), P::accent);
    v.button (header.removeFromLeft (48), c.canUndo() ? Target { Action::undo } : Target {}, "Undo");
    if (getWidth() >= 360)
        v.button (header.removeFromLeft (48), c.canRedo() ? Target { Action::redo } : Target {}, "Redo");
    const auto transport = header.removeFromRight (60);
    v.hit (transport, { Action::transport });
    v.fill (transport.reduced (3), jam ? P::recording : P::accent);
    if (jam) v.label (transport, "End");
    else if (running) v.fill (transport.withSizeKeepingCentre (17, 17), P::accent.contrasting(), 3);
    else if (graphics)
    {
        const auto centre = transport.getCentre();
        juce::Path triangle;
        triangle.addTriangle (centre.x - 7, centre.y - 10, centre.x + 10, centre.y, centre.x - 7, centre.y + 10);
        graphics->setColour (P::accent.contrasting());
        graphics->fillPath (triangle);
    }
    const auto rec = header.removeFromRight (46);
    v.hit (rec, { Action::record });
    v.fill (rec.reduced (3), c.processor.isPatternRecordingEnabled() ? P::recording : P::surface);
    v.fill (rec.withSizeKeepingCentre (18, 18), c.processor.isPatternRecordingEnabled() ? P::white : P::recording, 9);
    const int bpm = juce::roundToInt (c.processor.getStandaloneTempoBpm());
    v.button (header, { Action::tempo, 0, bpm, NativeEditor::minimumTempoBpm, NativeEditor::maximumTempoBpm }, String (bpm) + (header.getWidth() >= 83 ? " BPM" : ""));
    auto nav = area.removeFromBottom (getHeight() < 700 ? 48.0f : 59.0f);
    constexpr std::array tabs { "Grid", "Play", "Sounds", "Song" };
    constexpr std::array icons { phoneMenu::grid, phoneMenu::keyboard, phoneMenu::tracks, phoneMenu::twoNotes };
    for (int i = 0; i < 4; ++i)
    {
        auto r = tile (nav, i, 4);
        v.hit (r, { Action::tab, i });
        const auto ink = !settings && static_cast<int> (page) == i ? P::accent : P::muted;
        v.label (r.removeFromBottom (21), tabs[static_cast<size_t> (i)], 15, ink);
        if (graphics) phoneMenu::drawIcon (*graphics, icons[static_cast<size_t> (i)], r.withSizeKeepingCentre (25, 25), ink);
    }
    if (settings) return options (v, area);

    auto patterns = area.removeFromTop (46);
    const auto patternBank = patterns.removeFromLeft (72);
    v.hit (patternBank, { Action::bank });
    v.label (patternBank, c.source() >= 0 && (c.source() < firstPattern || c.source() >= firstPattern + slots())
                              ? "Pat " + String (c.source() + 1) : String ("Pattern"), 16, P::muted);
    for (int i = 0; i < slots(); ++i)
    {
        const int index = firstPattern + i;
        if (index >= Constants::sourceCount) break;
        const auto r = tile (patterns, i, slots());
        v.button (r, { Action::pattern, index }, String (index + 1), c.source() == index);
        if (graphics && c.source() != index && patternOccupied (p, static_cast<size_t> (index)))
            v.fill (r.withSizeKeepingCentre (4, 4).withY (r.getBottom() - 10), P::accent, 2);
    }
    if (page == Page::song) return song (v, area);
    if (page == Page::play) return pads (v, area);
    if (c.source() < 0 || length() <= 0)
    {
        v.label (area, "Choose a pattern to edit");
        return;
    }
    if (!overview || page == Page::sounds)
    {
        auto tracks = area.removeFromTop (getHeight() < 700 ? 46.0f : 54.0f);
        for (int i = 0; i < slots(); ++i)
        {
            const int index = firstTrack + i;
            if (index >= p.channelCount) break;
            const auto r = tile (tracks, i, slots());
            v.button (r, { Action::track, index }, name (index), track == index, colour (index));
            if (track != index)
                v.fill (r.withSizeKeepingCentre (20, 3).withY (r.getBottom() - 9), colour (index), 1);
        }
    }
    if (page == Page::sounds) return sounds (v, area);
    grid (v, area);
}

void PortraitEditor::grid (Canvas& v, Rect area)
{
    const int count = length();
    const auto ink = colour (track);
    const bool cc = c.isControllerTrack (track);
    if (overview)
    {
        auto controls = area.removeFromBottom (48);
        v.button (controls.removeFromRight (80), { Action::done }, "Focus", true);
        const int columns = overviewColumns();
        const int rows = juce::jlimit (1, 8, static_cast<int> (area.getHeight() / 44));
        const int start = overviewStart;
        v.button (tile (controls, 0, 3), { Action::rowBank, rows }, "Tracks");
        v.button (tile (controls, 1, 3), { Action::page, -columns }, "Back");
        v.button (tile (controls, 2, 3), { Action::page, columns }, "Next");
        for (int j = 0; j < rows && j + firstRow < p.channelCount; ++j)
        {
            const int ch = j + firstRow;
            auto row = tile (area, 0, 1, j, rows);
            v.button (row.removeFromLeft (54), { Action::track, ch }, name (ch), ch == track, colour (ch));
            for (int i = 0; i < columns && start + i < count; ++i)
            {
                const Location loc { ch, start + i };
                const auto cell = tile (row, i, columns);
                if (owner (loc) != loc) continue;
                v.button (cell, { Action::step, loc.key() }, String (loc.step + 1), c.cell (loc).enabled, colour (ch));
                if (c.playingStep == loc.step + 1) v.ring (cell.reduced (2), P::white);
            }
        }
        return;
    }
    const float side = std::min (area.getWidth(), area.getHeight() - 111);
    auto square = area.removeFromTop (side).withSizeKeepingCentre (side, side);
    for (int i = 0; i < 16; ++i)
    {
        const auto hit = tile (square, i % 4, 4, i / 4, 4);
        const auto r = hit.reduced (4);
        const Location loc { track, firstStep + i };
        const auto anchor = owner (loc);
        if (!anchor.valid() || anchor != loc)
        {
            v.fill (r, anchor.valid() ? ink.withAlpha (0.15f) : P::shell);
            if (anchor.valid()) v.label (r, "Span", 14, ink);
            continue;
        }
        v.hit (hit, { Action::step, loc.key() });
        const auto& cell = c.cell (loc);
        const int value = cellValue (cell, Layer::velocity, cc);
        const bool selected = inspected == loc.step;
        v.fill (r, cell.enabled ? P::surface.interpolatedWith (ink, 0.26f) : P::surface, 12);
        auto body = r.reduced (6, 4);
        auto top = body.removeFromTop (18);
        v.label (top.removeFromLeft (21), String (loc.step + 1), 15, cell.enabled ? P::white : P::muted);
        if (c.playingStep == loc.step + 1) v.fill (top.removeFromRight (9).withSizeKeepingCentre (8, 8), P::play, 4);
        if (cell.enabled)
        {
            if (cell.probability < 100) v.label (top, String (cell.probability) + "%", 12);
            for (int part = 0; part < cell.roll; ++part)
            {
                auto bar = tile (body, part, cell.roll).reduced (cell.roll > 1 ? 1.0f : 0.0f, 1);
                const int level = cell.roll > 1 ? splitValue (cell, part, cc) : value;
                v.fill (bar.removeFromBottom (std::max (3.0f, bar.getHeight() * static_cast<float> (level) / 127)), ink, 4);
            }
            if (values || selected)
            {
                auto tag = body.withSizeKeepingCentre (34, 20);
                v.fill (tag, P::app.withAlpha (0.82f), 6);
                v.label (tag, String (value), 15, P::white);
            }
        }
        if (c.sourceFlashes[static_cast<size_t> (track)][static_cast<size_t> (loc.step)] > now())
            v.fill (r, P::white.withAlpha (0.32f), 12);
        if (selected || c.playingStep == loc.step + 1) v.ring (r, selected ? P::white : P::play);
    }
    auto bar = area.removeFromTop (44);
    if (count > 16)
        v.button (bar.removeFromLeft (78), { Action::page, 16 }, String (firstStep + 1) + " - " + String (std::min (firstStep + 16, count)));
    if (inspected >= 0)
    {
        const Location loc { track, inspected };
        const auto& cell = c.cell (loc);
        v.button (bar.removeFromRight (72), { Action::done }, "Done", true, ink);
        v.label (bar, name (track) + "   /   Step " + String (inspected + 1), 17);
        const std::array titles { cc ? "CC" : "Vel", "Prob", "Span", "Split", "Cycle" };
        const std::array data { cellValue (cell, Layer::velocity, cc), cell.probability, cell.span, cell.roll, cell.cycle };
        int span = 1;
        while (span < count - inspected && c.canFitSpan (loc, span + 1)) ++span;
        const std::array limits { 127, 100, span, Constants::maxRoll, 8 };
        for (size_t i = 0; i < data.size(); ++i)
        {
            const int index = static_cast<int> (i);
            const String value = i == 4 && data[i] == 1 ? String ("All") : String (data[i]) + (i == 1 ? "%" : i == 4 ? "x" : "");
            v.fader (tile (area, index, 5), { Action::parameter, index, data[i], i == 1 || (i == 0 && cc) ? 0 : 1, limits[i] }, titles[i], value, ink);
        }
        return;
    }
    v.button (bar.removeFromRight (94), { Action::overview }, "Overview");
    const auto mix = c.trackMix();
    v.button (bar.removeFromLeft (58), { Action::mute }, "Mute", mix.muted[static_cast<size_t> (track)], ink);
    v.button (bar.removeFromLeft (56), { Action::solo }, "Solo", mix.solo[static_cast<size_t> (track)], ink);
    if (bar.getWidth() > 100) v.label (bar, "Hold to edit", 14, P::muted);
    v.hit (area, { Action::preview });
    v.fill (area.reduced (3), P::shell);
    const int rows = std::min (4, p.channelCount);
    const int start = std::min (track / 4 * 4, p.channelCount - rows);
    for (int j = 0; j < rows; ++j)
    {
        const int ch = start + j;
        auto row = tile (area.reduced (8, 5), 0, 1, j, rows);
        v.label (row.removeFromLeft (52), name (ch), 13, ch == track ? ink : P::muted);
        for (int i = 0; i < count; ++i)
        {
            const auto r = tile (row, i, count).reduced (count > 32 ? 0.5f : 1.3f, 2);
            v.fill (r, c.cell ({ ch, i }).enabled ? colour (ch) : P::raised, 2);
            if (i + 1 == c.playingStep) v.fill (r, P::white.withAlpha (0.45f), 2);
        }
    }
}

void PortraitEditor::pads (Canvas& v, Rect area)
{
    const bool jam = host.jamTarget.has_value();
    const auto controls = area.removeFromBottom (64);
    v.button (tile (controls, 0, 2), { Action::jam }, jam ? capturing ? "Finish Jam" : "Cancel Jam" : "Jam", jam, P::recording);
    v.button (tile (controls, 1, 2), { Action::fixed }, fixed ? "Fixed " + String (velocity) : String ("Touch velocity"), fixed);
    v.label (area.removeFromTop (42), jam ? capturing ? "Finish on the next downbeat" : "Play a pad to start" : "Play tracks", 18);
    const auto mix = c.trackMix();
    for (int i = 0; i < p.channelCount; ++i)
    {
        const auto index = static_cast<size_t> (i);
        const auto r = tile (area, i % 4, 4, 3 - i / 4, 4);
        const auto ink = colour (i);
        const bool lit = flashes[index] > now();
        const auto depth = juce::jlimit (0.0f, 1.0f, (v.point.y - r.getY()) / r.getHeight());
        v.hit (r, { Action::pad, i, juce::roundToInt (127 - depth * 110) });
        v.fill (r.reduced (4), lit ? ink : P::surface.interpolatedWith (ink, 0.18f), 12);
        v.label (r.reduced (6), name (i), 18, lit ? ink.contrasting() : P::white);
        v.label (r.withHeight (30), mix.suppressed (index) ? "Mute" : String (i + 1), 14, lit ? ink.contrasting() : ink);
        v.fill (r.reduced (15).withHeight (4).withY (r.getBottom() - 17), ink, 2);
    }
}

void PortraitEditor::sounds (Canvas& v, Rect area)
{
    const auto& ch = p.channels[static_cast<size_t> (track)];
    const auto& sound = ch.sound;
    const auto ink = colour (track);
    auto controls = area.removeFromTop (54);
    v.button (controls.removeFromRight (92), { Action::audition }, "Listen", true, ink);
    if (ch.controller)
    {
        v.label (area, "Rotate for MIDI CC routing", 18);
        return;
    }
    if (sound.enabled)
    {
        v.button (controls, { Action::sample }, ch.userSample.matches (sound) ? String (ch.userSample.name) : "Browse samples");
        const auto kits = area.removeFromBottom (50);
        for (int i = 0; i < TrackSound::kitCount; ++i)
            v.button (tile (kits, i, TrackSound::kitCount), { Action::kit, i }, "Kit " + String (i + 1));
        const auto& patch = sound.current();
        const std::array data { patch.sampleIndex, patch.semitones, patch.decayAmount, patch.tone, patch.saturation,
            sound.room, sound.echo, sound.balance, sound.level, patch.filterEnvelope, sound.sync, juce::roundToInt (sound.resonancePercent()) };
        constexpr std::array<size_t, 12> order { 0, 1, 2, 3, 11, 9, 4, 5, 6, 10, 7, 8 };
        for (int i = 0; i < 12; ++i)
        {
            const auto index = order[static_cast<size_t> (i)];
            const auto lane = sound.laneFor (index);
            const auto r = tile (area, i % 3, 3, i / 3, 4);
            if (index == 0 && ch.userSample.matches (sound))
                v.button (r, { Action::sample }, "User");
            else
            {
                const auto value = index == 10 ? String (TrackSound::divisions[static_cast<size_t> (sound.sync)]) : String (data[index] + (index == 0 ? 1 : 0));
                v.fader (r, { Action::sound, lane.control, data[index], lane.low, lane.high }, lane.label, value, ink);
            }
        }
    }
    else
    {
        v.button (controls, { Action::synthPower }, p.melodic.enabled ? "Synth on" : "Synth off", p.melodic.enabled, ink);
        v.fader (area.removeFromTop (68), { Action::note, 0, ch.note, 0, 127 }, "Track note", juce::MidiMessage::getMidiNoteName (ch.note, true, true, 4), ink);
        constexpr std::array titles { "Tilt", "Focus", "Tone", "Attack", "Decay", "Sustain", "Release", "Filter", "Res", "Reverb", "Delay", "Level" };
        for (size_t i = 0; i < synthKeys.size(); ++i)
        {
            const int index = static_cast<int> (i);
            const auto key = synthKeys[i];
            const int value = p.melodic.patch.values[key];
            v.fader (tile (area, index % 3, 3, index / 3, 4), { Action::synth, index, value, key == MelodicPatch::filter ? -100 : 0, 100 }, titles[i], String (value), ink);
        }
    }
}

void PortraitEditor::song (Canvas& v, Rect area)
{
    const auto& song = p.song;
    auto bar = area.removeFromTop (54);
    v.button (tile (bar, 0, 2), { Action::songPower }, song.enabled ? "Song on" : "Song off", song.enabled);
    v.button (tile (bar, 1, 2), { Action::append }, "+ Pattern " + String (c.source() + 1));
    if (!song.count)
    {
        v.label (area, "Choose a pattern above and tap + Pattern", 16, P::muted);
        return;
    }
    const auto edit = area.removeFromBottom (54);
    v.button (tile (edit, 0, 4), { Action::earlier }, "Earlier");
    v.button (tile (edit, 1, 4), { Action::later }, "Later");
    v.button (tile (edit, 2, 4), { Action::duration }, "Length");
    v.button (tile (edit, 3, 4), { Action::remove }, "Remove");
    auto pages = area.removeFromBottom (44);
    const int rows = std::max (1, static_cast<int> (area.getHeight() / 59));
    v.button (tile (pages, 0, 2), { Action::scroll, -rows }, "Previous");
    v.button (tile (pages, 1, 2), { Action::scroll, rows }, "Next");
    const int currentBlock = song.enabled && c.playingStep > 0 ? p.timeline.at (song, c.playingGlobalStep).block : -1;
    for (int i = 0; i < rows && firstBlock + i < song.count; ++i)
    {
        const int index = firstBlock + i;
        const auto& item = song.blocks[static_cast<size_t> (index)];
        auto r = tile (area, 0, 1, i, rows);
        v.hit (r, { Action::block, index });
        v.fill (r.reduced (3), index == block ? P::raised : P::surface);
        if (index == block) v.ring (r.reduced (3), P::accent);
        v.label (r.removeFromLeft (45), String (index + 1), 16, index == currentBlock ? P::play : P::muted);
        v.label (r.removeFromLeft (96), "Pattern " + String (item.source + 1));
        v.label (r.removeFromRight (70), String (item.quarters * 0.25, item.quarters % 4 == 0 ? 0 : 2) + "x");
        const auto source = static_cast<size_t> (item.source);
        const int steps = p.sourceSettings[source].stepCount;
        for (int ch = 0; ch < p.channelCount; ++ch)
            for (int s = 0; s < steps; ++s)
                if (p.sources[source][static_cast<size_t> (ch)][static_cast<size_t> (s)].enabled)
                    v.fill (tile (r.reduced (3, 9), s, steps, ch, p.channelCount), colour (ch), 0);
    }
}

void PortraitEditor::editSong (Target t)
{
    auto song = p.song;
    if (t.action == Action::append)
    {
        if (song.count == Song::capacity || c.source() < 0) return;
        block = song.count++;
        song.blocks[static_cast<size_t> (block)] = { c.source(), 4 };
        if (song.count == 1) song.enabled = true;
    }
    else if (t.action == Action::songPower) song.enabled = song.count && !song.enabled;
    else if (block >= song.count) return;
    else if (t.action == Action::remove)
    {
        std::move (song.blocks.begin() + block + 1, song.blocks.begin() + song.count, song.blocks.begin() + block);
        if (!--song.count) song.enabled = false;
    }
    else if (t.action == Action::duration)
    {
        auto& q = song.blocks[static_cast<size_t> (block)].quarters;
        const auto next = std::upper_bound (durations.begin(), durations.end(), q);
        q = next == durations.end() ? durations.front() : *next;
    }
    else
    {
        const int dest = block + (t.action == Action::earlier ? -1 : 1);
        if (!juce::isPositiveAndBelow (dest, song.count)) return;
        std::swap (song.blocks[static_cast<size_t> (block)], song.blocks[static_cast<size_t> (dest)]);
        block = dest;
    }
    c.command ("song", song.json(), "Edit song");
    reconcile();
    firstBlock = std::max (0, block - 2);
}

void PortraitEditor::options (Canvas& v, Rect area)
{
    auto& processor = c.processor;
    v.label (area.removeFromTop (42), host.projectTitle() + (processor.isDocumentModified() ? " *" : ""), 19);
    auto projects = area.removeFromTop (50);
    constexpr std::array names { "New", "Load", "Save", "Save As" };
    for (int i = 0; i < 4; ++i)
        v.button (tile (projects, i, 4), { Action::project, i == 3 ? 5 : i }, names[static_cast<size_t> (i)]);
    v.label (area.removeFromBottom (34), "Drag values vertically. Swipe tracks and patterns.", 14, P::muted);
    auto row = [area] (int i) { return tile (area, 0, 1, i, 5); };
    v.button (tile (row (0), 0, 2), { Action::metronome }, "Metronome", processor.isStandaloneMetronomeEnabled());
    const int level = processor.getMetronomeVolume();
    v.fader (tile (row (0), 1, 2), { Action::clickLevel, 0, level, 0, 100 }, "Click volume", String (level) + "%", P::accent);
    const int quantize = processor.getPatternRecordingQuantizeStrength();
    v.button (tile (row (1), 0, 2), { Action::quantize }, "Quantize " + String (quantize) + "%");
    v.fader (tile (row (1), 1, 2), { Action::length, 0, length(), 1, Constants::maxSteps }, "Pattern steps", String (touch && touch->target.action == Action::length ? touch->last : length()), P::accent);
    v.button (tile (row (2), 0, 2), { Action::fixed }, "Fixed velocity", fixed);
    v.fader (tile (row (2), 1, 2), { Action::velocity, 0, velocity, 1, 127 }, "Pad velocity", String (velocity), P::accent);
    v.button (tile (row (3), 0, 2), { Action::values }, "Step values", values);
    v.button (tile (row (3), 1, 2), { Action::follow }, "Follow pages", follow);
    const bool mpc = host.samplePreferences().getBoolValue ("mpcSwingScale", false);
    v.fader (tile (row (4), 0, 2), { Action::swing, 0, p.swing, 0, mpc ? 100 : 99 }, mpc ? "MPC swing" : "Swing",
             (mpc ? String (50 + p.swing * 0.25, 2) : String (p.swing)) + "%", P::accent);
    v.button (tile (row (4), 1, 2), { Action::rate }, "Rate   " + host.rate.getButtonText());
}

void PortraitEditor::cancelTouch()
{
    const auto old = std::exchange (touch, std::nullopt);
    if (old && old->editing && c.editing()) c.cancel();
}

bool PortraitEditor::current() const
{
    if (!touch || touch->epoch != c.processor.getUiBridge().getDocumentEpoch() || touch->source != c.source()
        || (touch->editing && !c.editing())) return false;
    const auto t = touch->target;
    if (t.action == Action::step || t.action == Action::parameter)
    {
        const auto loc = t.action == Action::step ? Location { t.index / Constants::maxSteps, t.index % Constants::maxSteps }
                                                  : Location { track, inspected };
        return loc.valid() && owner (loc) == loc && c.cell (loc) == touch->expected;
    }
    return true;
}

void PortraitEditor::mouseDown (const juce::MouseEvent& e)
{
    if (!attached || host.isProjectDialogOpen()) return;
    if (touch && touch->finger == e.source.getIndex()) cancelTouch();
    c.poll();
    reconcile();
    const auto t = targetAt (e.position);
    if (t.action == Action::pad)
    {
        // Pads fire on touch-down, independently for every finger.
        host.triggerPad (t.index, fixed ? velocity : t.value, e.eventTime);
        flashes[static_cast<size_t> (t.index)] = now() + 120;
        repaint();
        return;
    }
    if (t.action == Action::none || touch || c.editing()) return;
    if (host.jamTarget && t.action != Action::jam && t.action != Action::transport && t.action != Action::tab) return;
    const Location loc = t.action == Action::step ? Location { t.index / Constants::maxSteps, t.index % Constants::maxSteps }
                                                 : Location { track, inspected };
    const auto cell = loc.valid() ? c.cell (loc) : Cell {};
    touch = Touch { t, e.position, e.source.getIndex(), c.source(), epoch, now(), cell, cell, false, false, false, t.action == Action::step ? cellValue (cell, Layer::velocity, c.isControllerTrack (loc.channel)) : t.value };
}

void PortraitEditor::mouseDrag (const juce::MouseEvent& e)
{
    if (!touch || touch->finger != e.source.getIndex()) return;
    if (!current()) return cancelTouch();
    const auto delta = e.position - touch->start;
    if (!touch->dragged)
    {
        if (delta.getDistanceFromOrigin() < 7) return;
        touch->dragged = true;
        touch->horizontal = std::abs (delta.x) > std::abs (delta.y);
    }
    auto t = touch->target;
    if (t.action == Action::step)
    {
        if (touch->horizontal) return;
        const bool cc = c.isControllerTrack (t.index / Constants::maxSteps);
        t.value = cellValue (touch->initial, Layer::velocity, cc);
        t.minimum = cc ? 0 : 1;
        t.maximum = 127;
    }
    if (t.maximum <= t.minimum) return;
    const auto scale = juce::jlimit (0.5f, 20.0f, 144.0f / static_cast<float> (t.maximum - t.minimum));
    const int value = juce::jlimit (t.minimum, t.maximum, t.value + juce::roundToInt (-delta.y / scale));
    if (value == touch->last || (!touch->editing && value == t.value)) return;
    touch->last = value;
    if (t.action != Action::velocity && t.action != Action::clickLevel && t.action != Action::length && !touch->editing)
    {
        if (t.action == Action::swing) c.begin ("Swing", "swing");
        else c.begin ("Adjust " + String (t.action == Action::tempo ? "tempo" : t.action == Action::step || t.action == Action::parameter ? "step" : "sound"));
        touch->editing = true;
        if (!current()) return cancelTouch();
    }
    adjust (t, value);
    repaint();
}

void PortraitEditor::adjust (Target t, int value)
{
    if (t.action == Action::step || t.action == Action::parameter)
    {
        const bool step = t.action == Action::step;
        const Location loc = step ? Location { t.index / Constants::maxSteps, t.index % Constants::maxSteps } : Location { track, inspected };
        const auto& before = touch->initial;
        Cell next = before;
        const int field = step ? 0 : t.index;
        if (field < 2)
            next = withInspectorOffset (before, field == 0 ? Layer::velocity : Layer::chance, value - t.value, c.isControllerTrack (loc.channel));
        if (field == 2)
        {
            if (!c.canFitSpan (loc, value)) return;
            next.span = value;
        }
        if (field == 3) next.roll = value;
        if (field == 4 && before.cycle != value)
        {
            next.cycle = value;
            next.cycleMask = 1;
        }
        next.enabled = true;
        touch->expected = next;
        c.editCell (loc, next);
        c.flush();
    }
    else if (t.action == Action::sound) c.command ("channel_sound", { track + 1, t.index, value });
    else if (t.action == Action::synth)
    {
        auto next = p.melodic;
        next.patch.set (synthKeys[static_cast<size_t> (t.index)], value);
        c.command ("melodic", next.json());
    }
    else if (t.action == Action::note) c.command ("channel_note", { track + 1, value });
    else if (t.action == Action::swing) c.command ("swing", { value });
    else if (t.action == Action::tempo) c.command ("standalone_tempo", { value });
    else if (t.action == Action::velocity) velocity = value;
    else if (t.action == Action::clickLevel) c.processor.setMetronomeVolume (value);
}

void PortraitEditor::mouseUp (const juce::MouseEvent& e)
{
    if (!touch || touch->finger != e.source.getIndex()) return;
    if (!current()) return cancelTouch();
    const auto old = *std::exchange (touch, std::nullopt);
    const auto t = old.target;
    if (old.editing) c.commit();
    else if (old.dragged)
    {
        const float dx = e.position.x - old.start.x;
        const int dir = dx < 0 ? 1 : -1;
        if (t.action == Action::length && old.last != t.value && c.source() >= 0)
            c.command ("source_steps", { c.source() + 1, old.last }, "Pattern length");
        else if (t.action == Action::velocity) host.samplePreferences().setValue ("portraitVelocity", velocity);
        else if (old.horizontal && std::abs (dx) > 32)
        {
            if (t.action == Action::track) firstTrack = juce::jlimit (0, std::max (0, p.channelCount - slots()), firstTrack + dir * slots());
            if (t.action == Action::pattern) firstPattern = juce::jlimit (0, Constants::sourceCount - slots(), firstPattern + dir * slots());
            if (t.action == Action::step || t.action == Action::preview) tap ({ Action::page, dir * (overview ? overviewColumns() : 16) });
        }
    }
    else if (targetAt (e.position) == t)
    {
        if (t.action == Action::step && e.getLengthOfMousePress() >= 370) inspect (t.index);
        else tap (t);
    }
    reconcile();
    repaint();
}

void PortraitEditor::tap (Target t)
{
    auto& prefs = host.samplePreferences();
    auto& processor = c.processor;
    switch (t.action)
    {
        case Action::menu: settings = !settings; break;
        case Action::tab:
            settings = false;
            page = host.jamTarget ? Page::play : static_cast<Page> (t.index);
            break;
        case Action::undo: c.undo(); break;
        case Action::redo: c.redo(); break;
        case Action::transport:
            if (host.jamTarget) host.toggleJam();
            else if (processor.isStandaloneTransportPlaying() || processor.isStandaloneLaunchPending()) host.stop.onClick();
            else host.play.onClick();
            break;
        case Action::record: if (c.source() >= 0) host.record.onClick(); break;
        case Action::jam: host.toggleJam(); break;
        case Action::fixed: prefs.setValue ("portraitFixed", fixed = !fixed); break;
        case Action::values: prefs.setValue ("portraitValues", values = !values); break;
        case Action::follow: prefs.setValue ("portraitFollow", follow = !follow); break;
        case Action::metronome: processor.setStandaloneMetronomeEnabled (!processor.isStandaloneMetronomeEnabled()); break;
        case Action::quantize: processor.setPatternRecordingQuantizeStrength ((processor.getPatternRecordingQuantizeStrength() + 25) % 125); break;
        case Action::project: settings = false; if (host.projectAction) host.projectAction (t.index); break;
        case Action::bank: firstPattern = firstPattern + slots() >= Constants::sourceCount ? 0 : std::min (firstPattern + slots(), Constants::sourceCount - slots()); break;
        case Action::pattern: c.selectSource (t.index); break;
        case Action::track:
            selectTrack (t.index);
            if (overview) firstStep = overviewStart / 16 * 16;
            overview = false;
            break;
        case Action::preview:
        case Action::overview:
            overview = true;
            firstRow = std::max (0, std::min (track - 2, p.channelCount - 8));
            overviewStart = firstStep / overviewColumns() * overviewColumns();
            break;
        case Action::done:
            if (overview) firstStep = overviewStart / 16 * 16;
            overview = false;
            inspected = -1;
            break;
        case Action::rowBank: firstRow = firstRow + t.index >= p.channelCount ? 0 : firstRow + t.index; break;
        case Action::page:
            if (overview)
                overviewStart = wrap (overviewStart + t.index, ((length() + overviewColumns() - 1) / overviewColumns()) * overviewColumns());
            else
                firstStep = wrap (firstStep + t.index, ((length() + 15) / 16) * 16);
            inspected = -1;
            break;
        case Action::step:
        {
            const Location loc { t.index / Constants::maxSteps, t.index % Constants::maxSteps };
            c.begin ("Toggle step");
            auto cell = c.cell (loc);
            cell.enabled = !cell.enabled;
            c.editCell (loc, cell);
            c.commit();
            if (!overview && inspected >= 0) inspected = cell.enabled ? loc.step : -1;
            break;
        }
        case Action::mute: c.toggleMute (track); break;
        case Action::solo: c.toggleSolo (track); break;
        case Action::kit: host.chooseKit (t.index); break;
        case Action::sample: if (c.browseSamples) c.browseSamples (track); break;
        case Action::audition: host.triggerPad (track, velocity); break;
        case Action::synthPower:
        {
            auto next = p.melodic;
            next.enabled = !next.enabled;
            c.command ("melodic", next.json(), "Toggle synth");
            break;
        }
        case Action::block: block = t.index; break;
        case Action::scroll:
            firstBlock = juce::jlimit (0, std::max (0, p.song.count - std::abs (t.index)), firstBlock + t.index);
            block = firstBlock;
            break;
        case Action::append:
        case Action::songPower:
        case Action::earlier:
        case Action::later:
        case Action::duration:
        case Action::remove: editSong (t); break;
        case Action::rate:
            if (c.source() >= 0)
            {
                const auto& rate = p.sourceSettings[static_cast<size_t> (c.source())].rate;
                const auto it = std::find (rates.begin(), rates.end(), rate);
                const auto next = it == rates.end() || it + 1 == rates.end() ? rates.front() : *(it + 1);
                c.begin ("Change rate", "rate");
                c.command ("source_rate", { c.source() + 1, next });
                c.commit();
            }
            break;
        case Action::swing:
        case Action::none:
        case Action::pad:
        case Action::velocity:
        case Action::length:
        case Action::sound:
        case Action::note:
        case Action::synth:
        case Action::tempo:
        case Action::clickLevel:
        case Action::parameter: break;
    }
}
}
