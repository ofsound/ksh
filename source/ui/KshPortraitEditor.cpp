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
    constexpr int holdMs = 370;
    constexpr double rowSlideMs = 240;
    double now() { return juce::Time::getMillisecondCounterHiRes(); }
    constexpr std::array durations { 1, 2, 4, 8, 16 };
    constexpr std::array synthKeys { MelodicPatch::attack, MelodicPatch::decay, MelodicPatch::sustain, MelodicPatch::release,
        MelodicPatch::material, MelodicPatch::motion, MelodicPatch::impact, MelodicPatch::drive,
        MelodicPatch::filter, MelodicPatch::filterResonance, MelodicPatch::filterEnv, MelodicPatch::width,
        MelodicPatch::reverb, MelodicPatch::delay, MelodicPatch::glide, MelodicPatch::level };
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
        if (g) text (*g, s, r.reduced (4), 16, on ? ink.contrasting() : t.action == Action::none ? P::faint : P::text, on);
    }
    void dial (Rect r, Target t, const String& title, Colour ink) const
    {
        hit (r, t);
        if (!g) return;
        fill (r.reduced (3), P::surface);
        auto body = r.reduced (6);
        label (body.removeFromTop (18), title, 15, P::muted);
        const float radius = std::min (body.getHeight(), body.getWidth()) * 0.38f;
        const float fraction = static_cast<float> (t.value - t.minimum) / static_cast<float> (std::max (1, t.maximum - t.minimum));
        SoundDial::paintRing (*g, body, radius, fraction, t.minimum < 0, ink, true, false, true, t.action == Action::synth && t.index < 7);
    }
    void setting (Rect r, Target t, const String& title, const String& value) const
    {
        dial (r.withTrimmedBottom (40), t, title, P::accent);
        auto footer = r.removeFromBottom (40).reduced (3, 0);
        for (const int delta : { -1, 1 })
        {
            auto step = t;
            step.increment = delta;
            const bool enabled = t.value + delta >= t.minimum && t.value + delta <= t.maximum;
            button (delta < 0 ? footer.removeFromLeft (42) : footer.removeFromRight (42), enabled ? step : Target {}, "");
            const auto centre = delta < 0 ? footer.getX() - 21 : footer.getRight() + 21;
            const auto ink = enabled ? P::text : P::faint;
            fill ({ centre - 7, footer.getCentreY() - 1, 14, 2 }, ink, 1);
            if (delta > 0) fill ({ centre - 1, footer.getCentreY() - 7, 2, 14 }, ink, 1);
        }
        label (footer, value, 16);
    }
    void fader (Rect r, Target t, String title, String value, Colour ink) const
    {
        constexpr float barHeight = 5;
        hit (r, t);
        fill (r.reduced (3), P::surface);
        auto inner = r.reduced (7, 6);
        auto bar = inner.removeFromBottom (barHeight);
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
    fixed = prefs.getBoolValue ("portraitFixed", true);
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
        host.portraitOwnsPageLoop = true;
        setLookAndFeel (&host.getLookAndFeel());
        host.projectBrowser.portraitPhone = true;
        addChildComponent (host.projectBrowser);
        addChildComponent (host.discardChanges);
        resized();
        reconcile();
        patternsSlide.position = static_cast<float> (firstPattern);
        tracksSlide.position = static_cast<float> (firstTrack);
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
    divisionChoices.close();
    host.divisionInput.close();
    stopTimer();
    cancelTouch();
    copyPattern = replacePattern = -1;
    kitPopup = -1;
    tempoOpen = false;
    attached = false;
    overviewLocked = false;
    c.processor.setPlaybackPageLoop ({});
    host.portraitOwnsPageLoop = false;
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
    syncOverviewLoop();
}

int PortraitEditor::length() const
{
    return c.source() < 0 ? 0 : p.sourceSettings[static_cast<size_t> (c.source())].stepCount;
}

int PortraitEditor::slots() const { return getWidth() >= 370 ? 6 : 5; }

void PortraitEditor::toggleSelection (Location loc)
{
    const auto it = std::lower_bound (selectedSteps.begin(), selectedSteps.end(), loc,
        [] (Location a, Location b) { return a.step < b.step; });
    if (it != selectedSteps.end() && *it == loc)
    {
        selectedSteps.erase (it);
        inspected = selectedSteps.empty() ? -1 : selectedSteps.back().step;
    }
    else
    {
        selectedSteps.insert (it, loc);
        inspected = loc.step;
    }
    selecting = inspected >= 0;
}

void PortraitEditor::selectTrack (int index)
{
    selectedSteps.clear();
    selecting = false;
    track = juce::jlimit (0, juce::jmax (0, p.channelCount - 1), index);
    miniStart = juce::jlimit (0, std::max (0, p.channelCount - previewRows), track - previewRows / 2);
    if (track < firstTrack || track >= firstTrack + slots())
        firstTrack = juce::jlimit (0, juce::jmax (0, p.channelCount - slots()), (track / slots()) * slots());
    inspected = -1;
}

void PortraitEditor::syncOverviewLoop()
{
    if (!attached) return;
    if (!overview || page != Page::grid || length() <= 0) overviewLocked = false;
    PlaybackPageLoop loop;
    if (overviewLocked && overviewStart < length())
        loop = { static_cast<int8_t> (c.source()), static_cast<uint8_t> (overviewStart),
                 static_cast<uint8_t> (std::min (overviewColumns(), length() - overviewStart)), true };
    if (c.processor.getPlaybackPageLoop() != loop) c.processor.setPlaybackPageLoop (loop);
}

void PortraitEditor::reconcile()
{
    const bool replaced = epoch != c.state.documentEpoch;
    if (replaced)
    {
        epoch = c.state.documentEpoch;
        selectTrack (0);
        firstRow = firstBlock = block = firstTrack = miniStart = 0;
        flashes.fill (0);
        landingBlock = -1;
        rackStart = 0;
        kitPopup = -1;
        tempoOpen = rackOpen = settings = overview = overviewLocked = false;
        copyPattern = replacePattern = -1;
        page = c.processor.getProjectFile() == juce::File() ? Page::play : Page::grid;
    }
    if (replaced || lastSource != c.source())
    {
        selecting = false;
        lastDialTap = {};
        lastSource = c.source();
        firstStep = overviewStart = 0;
        firstPattern = juce::jlimit (0, Constants::sourceCount - slots(), (lastSource / slots()) * slots());
        inspected = -1;
    }
    if (inspected >= 0 && owner ({ track, inspected }) != Location { track, inspected }) inspected = -1;
    if (track >= p.channelCount) selectTrack (0);
    miniStart = std::min (miniStart, std::max (0, p.channelCount - previewRows));
    firstTrack = std::min (firstTrack, std::max (0, p.channelCount - slots()));
    if (overviewStart >= length() || replaced) overviewStart = 0;
    if (inspected >= length()) inspected = -1;
    if (inspected < 0 || page != Page::grid) presetsOpen = false;
    if (replaced || page != Page::grid || overview || inspected < 0)
    {
        if (!selectedSteps.empty() || page != Page::grid || overview) selecting = false;
        inspected = -1;
        selectedSteps.clear();
    }
    else
        std::erase_if (selectedSteps, [this] (Location loc) { return owner (loc) != loc; });
    firstStep = juce::jlimit (0, std::max (0, length() - 1) / 16 * 16, firstStep);
    block = juce::jlimit (0, std::max (0, p.song.count - 1), block);
    firstBlock = juce::jlimit (0, std::max (0, p.song.count - 1), firstBlock);
    firstRow = juce::jlimit (0, std::max (0, p.channelCount - 1), firstRow);
    syncOverviewLoop();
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
    const auto position = songPosition();
    if (lastSongBlock != position.block || lastSongStep != position.step)
    {
        dirty = true;
        if (page == Page::song && !settings && !touch && position.block >= 0 && lastSongBlock != position.block
            && (position.block < firstBlock || position.block >= firstBlock + 2 * songRows))
            firstBlock = std::min (lastSongStart(), position.block / (2 * songRows) * (2 * songRows));
        lastSongBlock = position.block;
        lastSongStep = position.step;
    }
    const bool movingBlock = touch && touch->target.action == Action::block && touch->dragged;
    if (movingBlock && now() - liftStarted < 150) dirty = true;
    if (!movingBlock || !songArea.contains (songPointer)) nextSongScroll = 0;
    else
    {
        const int direction = songPointer.y < songArea.getY() + 24 ? -1 : songPointer.y > songArea.getBottom() - 24 ? 1 : 0;
        if (!direction) nextSongScroll = 0;
        else if (nextSongScroll <= 0) nextSongScroll = now() + 330;
        else if (now() >= nextSongScroll)
        {
            firstBlock = juce::jlimit (0, lastSongStart(), firstBlock + direction * 2);
            nextSongScroll = now() + 170;
            dirty = true;
        }
    }
    if (landingBlock >= 0)
    {
        if (now() - landingStarted >= 150 || landingBlock >= p.song.count) landingBlock = -1;
        dirty = true;
    }
    if (rowSlideStarted > 0)
    {
        if (!overview || now() - rowSlideStarted >= rowSlideMs) rowSlideStarted = 0;
        dirty = true;
    }
    if (patternsSlide.advance (firstPattern)) dirty = true;
    if (tracksSlide.advance (firstTrack)) dirty = true;
    if ((!touch || touch->target.action != Action::preview) && previewSlide.advance (miniStart)) dirty = true;
    if (filterActive()) dirty = true;
    lastStep = c.playingStep;
    lastTempo = tempo;
    lastPlaying = playing;
    lastRecording = recording;
    capturing = jam;
    revision = c.state.revision;
    if (page == Page::grid && overview && !overviewLocked && !settings && !touch && playing && lastStep > 0 && lastStep <= length())
    {
        const int columns = overviewColumns();
        const int next = (lastStep - 1) / columns * columns;
        if (overviewStart != next)
        {
            overviewStart = next;
            dirty = true;
        }
    }
    for (auto& flash : flashes)
        if (flash > 0 && flash <= now()) { flash = 0; dirty = true; }
    // A source hit may be off-grid due to swing, nudge, splits or a short loop.
    const auto time = now();
    const auto& hits = c.sourceFlashes[static_cast<size_t> (track)];
    const bool lit = std::any_of (hits.begin(), hits.end(), [time] (double until) { return until > time; });
    dirty = dirty || lit || flashing;
    if (inspected >= 0)
    {
        const bool cycleLit = c.sourceCycleFlashes[static_cast<size_t> (track)][static_cast<size_t> (inspected)] > time;
        dirty = dirty || cycleLit;
        flashing = lit || cycleLit;
    }
    else flashing = lit;
    if (touch && touch->target.action == Action::tempoStep && touch->repeatAt > 0 && now() >= touch->repeatAt)
    {
        touch->repeatAt = now() + 100;
        changeTempo (touch->last + touch->target.index);
    }
    if (touch && !touch->dragged && now() - touch->started >= holdMs && hold (touch->target))
    {
        touch.reset();
        syncOverviewLoop();
        dirty = true;
    }
    if (dirty) repaint();
    else if (playing && page == Page::play && !settings)
        repaint (sequenceBounds.getSmallestIntegerContainer());
}

bool PortraitEditor::hold (Target t)
{
    if (t.action == Action::pattern)
    {
        copyPattern = copyPattern == t.index ? -1 : t.index;
        replacePattern = -1;
        return true;
    }
    if (t.action == Action::track && page == Page::sounds && !rackOpen && t.index < p.channelCount)
    {
        selectTrack (t.index);
        copyPattern = replacePattern = -1;
        overview = presetsOpen = false;
        page = Page::grid;
        return true;
    }
    if (((t.action == Action::track && page == Page::grid && !overview)
         || (t.action == Action::pad && page == Page::play && !host.jamTarget)) && t.index < p.channelCount)
    {
        selectTrack (t.index);
        copyPattern = replacePattern = -1;
        presetsOpen = false;
        rackOpen = false;
        page = Page::sounds;
        return true;
    }
    if (t.action != Action::step) return false;
    const Location loc { t.index / Constants::maxSteps, t.index % Constants::maxSteps };
    if (overview || loc.channel != track) selectTrack (loc.channel);
    toggleSelection (loc);
    if (inspected < 0) return true;
    firstStep = inspected / 16 * 16;
    overview = false;
    return true;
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

bool PortraitEditor::filterActive() const
{
    if (!touch || page != Page::sounds || settings) return false;
    const auto t = touch->target;
    if (t.action == Action::sound)
        return t.index == TrackSound::filter || t.index == TrackSound::resonance || t.index == TrackSound::filterEnv;
    if (t.action != Action::synth) return false;
    const auto key = synthKeys[static_cast<size_t> (t.index)];
    return key == MelodicPatch::filter || key == MelodicPatch::filterResonance || key == MelodicPatch::filterEnv;
}

void PortraitEditor::kitChoices (Canvas& v)
{
    auto bounds = getLocalBounds().toFloat();
    v.hit (bounds, { Action::kitMenu, -1 });
    v.fill (bounds, juce::Colours::black.withAlpha (0.52f), 0);
    auto box = bounds.withSizeKeepingCentre (std::min (300.0f, bounds.getWidth() - 24), static_cast<float> (52 * c.kitCount() + 16));
    v.fill (box, P::shell);
    box.reduce (8, 8);
    for (int i = 0; i < c.kitCount(); ++i)
        v.button (box.removeFromTop (52), { Action::kit, i }, i == TrackSound::kitCount ? String ("Kit U") : "Kit " + String (i + 1), kitPopup == i);
}

void PortraitEditor::paint (juce::Graphics& g)
{
    g.fillAll (P::app);
    Target unused;
    render (&g, {}, unused);
    if (kitPopup >= 0)
    {
        Canvas v { &g, {}, unused };
        return kitChoices (v);
    }
    if (tempoOpen)
    {
        Canvas v { &g, {}, unused };
        tempoPopup (v);
    }
}

PortraitEditor::Target PortraitEditor::targetAt (Point point)
{
    Target result;
    if (kitPopup >= 0)
    {
        Canvas v { nullptr, point, result };
        kitChoices (v);
        return result;
    }
    if (tempoOpen)
    {
        if (point.y < (getHeight() < 700 ? 50 : 58))
        {
            render (nullptr, point, result);
            return result.action == Action::record ? result : Target { Action::tempo };
        }
        Canvas v { nullptr, point, result };
        tempoPopup (v);
    }
    else render (nullptr, point, result);
    return result;
}

void PortraitEditor::tempoPopup (Canvas& v)
{
    auto bounds = getLocalBounds().toFloat();
    bounds.removeFromTop (getHeight() < 700 ? 50 : 58);
    v.hit (bounds, { Action::tempo });
    v.fill (bounds, juce::Colours::black.withAlpha (0.48f), 0);
    auto card = bounds.withSizeKeepingCentre (bounds.getWidth() * 2.0f / 3.0f, 178).withY (bounds.getY() + 6);
    v.hit (card, {});
    v.fill (card, P::raised);
    v.ring (card, P::border);
    card.reduce (10, 8);
    const int bpm = juce::roundToInt (c.processor.getStandaloneTempoBpm());
    constexpr int low = NativeEditor::minimumTempoBpm, high = NativeEditor::maximumTempoBpm;
    auto line = card.removeFromTop (54);
    const float stepWidth = juce::jlimit (48.0f, 60.0f, (line.getWidth() - 102) * 0.5f);
    for (int direction : { -1, 1 })
    {
        const auto button = direction < 0 ? line.removeFromLeft (stepWidth) : line.removeFromRight (stepWidth);
        const bool enabled = direction < 0 ? bpm > low : bpm < high;
        v.button (button, enabled ? Target { Action::tempoStep, direction, bpm } : Target {}, "");
        const auto ink = enabled ? P::text : P::faint;
        v.fill (button.withSizeKeepingCentre (18, 3), ink, 1.5f);
        if (direction > 0) v.fill (button.withSizeKeepingCentre (3, 18), ink, 1.5f);
    }
    v.label (line, String (bpm) + " BPM", 24);
    auto slider = card.removeFromTop (54);
    const auto rail = slider.reduced (14, 0).withSizeKeepingCentre (slider.getWidth() - 28, 7);
    v.hit (slider, { Action::tempoSlide, 0, bpm, low, high, rail });
    v.fill (rail, P::border, 3);
    const auto fill = rail.withWidth (rail.getWidth() * static_cast<float> (bpm - low) / (high - low));
    v.fill (fill, P::accent, 3);
    v.fill (rail.withSizeKeepingCentre (22, 22).withCentre ({ fill.getRight(), rail.getCentreY() }), P::white, 11);
    v.button (card, { Action::tempoTap }, "Tap Tempo");
}

void PortraitEditor::changeTempo (int bpm)
{
    bpm = std::clamp (bpm, NativeEditor::minimumTempoBpm, NativeEditor::maximumTempoBpm);
    if (bpm == touch->last) return;
    host.tempoTaps = {};
    touch->last = bpm;
    c.command ("standalone_tempo", { bpm });
    repaint();
}

void PortraitEditor::render (juce::Graphics* graphics, Point point, Target& result)
{
    Canvas v { graphics, point, result };
    auto area = getLocalBounds().toFloat().reduced (getWidth() < 370 ? 5.0f : 10.0f, 3);
    auto header = area.removeFromTop (getHeight() < 700 ? 46.0f : 54.0f);
    const bool jam = host.jamTarget.has_value();
    const bool running = c.processor.isStandaloneTransportPlaying() || c.processor.isStandaloneLaunchPending();
    const float buttonWidth = juce::jlimit (42.0f, 60.0f, std::floor ((header.getWidth() - 52) / 5));
    const auto menu = header.removeFromLeft (buttonWidth);
    v.button (menu, { Action::menu }, "");
    if (graphics)
    {
        graphics->setColour (settings ? P::accent : P::text);
        for (float dy : { -5.0f, 0.0f, 5.0f })
            graphics->fillRoundedRectangle (menu.getCentreX() - 8, menu.getCentreY() + dy - 1, 16, 2, 1);
    }
    for (bool redo : { false, true })
    {
        const auto r = header.removeFromLeft (buttonWidth);
        const bool enabled = redo ? c.canRedo() : c.canUndo();
        v.button (r, enabled ? Target { redo ? Action::redo : Action::undo } : Target {}, "");
        if (graphics)
        {
            graphics->setColour (enabled ? P::text : P::faint);
            graphics->strokePath (historyGlyph (redo), juce::PathStrokeType (2.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded),
                                  juce::AffineTransform::translation (r.getCentreX() - 12, r.getCentreY() - 12));
        }
    }
    const auto transport = header.removeFromRight (buttonWidth);
    v.hit (transport, { Action::transport });
    v.fill (transport.reduced (3), jam ? P::recording : P::surface);
    if (jam) v.label (transport, "End");
    else if (running) v.fill (transport.withSizeKeepingCentre (17, 17), P::white, 3);
    else if (graphics)
    {
        const auto centre = transport.getCentre();
        juce::Path triangle;
        triangle.addTriangle (centre.x - 7, centre.y - 10, centre.x + 10, centre.y, centre.x - 7, centre.y + 10);
        graphics->setColour (juce::Colour (0xff52d683));
        graphics->fillPath (triangle);
    }
    const auto rec = header.removeFromRight (transport.getWidth());
    v.hit (rec, { Action::record });
    v.fill (rec.reduced (3), c.processor.isPatternRecordingEnabled() ? P::recording : P::surface);
    v.fill (rec.withSizeKeepingCentre (18, 18), c.processor.isPatternRecordingEnabled() ? P::white : P::recording, 9);
    const int bpm = juce::roundToInt (c.processor.getStandaloneTempoBpm());
    v.button (header, { Action::tempo }, String (bpm) + (header.getWidth() >= 78 ? " BPM" : ""), tempoOpen);
    auto nav = area.removeFromBottom (getHeight() < 700 ? 48.0f : 59.0f);
    constexpr std::array tabs { "Pads", "Grid", "Rack", "Song" };
    constexpr std::array icons { "pads", "mainGrid", "modules", "song" };
    for (int i = 0; i < 4; ++i)
    {
        auto r = tile (nav, i, 4);
        v.hit (r, { Action::tab, i });
        const auto ink = !settings && static_cast<int> (page) == i ? P::accent : P::muted;
        const bool done = selecting && inspected < 0 && page == Page::grid && i == static_cast<int> (Page::grid) && !settings;
        v.label (r.removeFromBottom (21), done ? "Done" : tabs[static_cast<size_t> (i)], 15, ink);
        if (graphics)
        {
            juce::Graphics::ScopedSaveState state (*graphics);
            graphics->addTransform (juce::AffineTransform::translation (r.getCentreX() - 12, r.getCentreY() - 12));
            graphics->setColour (ink);
            drawNavigationGlyph (*graphics, icons[static_cast<size_t> (i)], ink, 1.8f);
        }
    }
    if (settings) return options (v, area);

    const auto patterns = area.removeFromTop (46);
    const int playingPattern = songPosition().source;
    const auto strip = [&] (Rect bounds, float position, int count, bool isPattern)
    {
        if (!graphics && !bounds.contains (point)) return;
        if (graphics)
        {
            graphics->saveState();
            graphics->reduceClipRegion (bounds.toNearestInt());
        }
        const float width = bounds.getWidth() / static_cast<float> (slots());
        const int start = static_cast<int> (position);
        for (int index = start; index < std::min (count, start + slots() + 1); ++index)
        {
            const auto r = bounds.withWidth (width).translated ((static_cast<float> (index) - position) * width, 0);
            if (isPattern)
            {
                const bool armed = copyPattern == index;
                const bool confirm = replacePattern == index;
                v.button (r, { Action::pattern, index }, confirm ? "Replace?" : armed ? "P" + String (index + 1) : String (index + 1),
                          copyPattern >= 0 ? armed : c.source() == index);
                if (armed || confirm) v.ring (r.reduced (2), confirm ? P::recording : P::white);
                if (copyPattern >= 0 && !armed && !confirm && !patternOccupied (p, static_cast<size_t> (index)))
                    v.label (r.withHeight (14).withY (r.getBottom() - 17), "+", 13, P::accent);
                if (index == playingPattern)
                    v.fill (r.withSizeKeepingCentre (24, 3).withY (r.getBottom() - 10), P::white, 1.5f);
                else if (graphics && c.source() != index && patternOccupied (p, static_cast<size_t> (index)))
                    v.fill (r.withSizeKeepingCentre (4, 4).withY (r.getBottom() - 10), P::accent, 2);
            }
            else
            {
                const auto& ch = p.channels[static_cast<size_t> (index)];
                const auto ink = page == Page::sounds && !ch.sound.enabled && !ch.controller ? P::accent : colour (index);
                v.button (r, { Action::track, index }, name (index), track == index, ink);
                if (track != index)
                    v.fill (r.withSizeKeepingCentre (20, 3).withY (r.getBottom() - 9), ink, 1);
            }
        }
        if (graphics) graphics->restoreState();
    };
    strip (patterns, patternsSlide.position, Constants::sourceCount, true);
    if (page == Page::song) return song (v, area);
    if (page == Page::play) return pads (v, area);
    if (c.source() < 0 || length() <= 0)
    {
        v.label (area, "Choose a pattern to edit");
        return;
    }
    if (page == Page::sounds && rackOpen) return rack (v, area);
    if (!overview || page == Page::sounds)
    {
        auto tracks = area.removeFromTop (getHeight() < 700 ? 46.0f : 54.0f);
        if (page == Page::grid && inspected >= 0)
            v.button (tracks.removeFromRight (64), { Action::done }, "Done", true, colour (track));
        strip (tracks, tracksSlide.position, p.channelCount, false);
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
        const int columns = overviewColumns();
        const int rows = std::min (p.channelCount, juce::jlimit (1, 8, static_cast<int> (area.getHeight() / 44)));
        const int start = overviewStart;
        const int lastRow = p.channelCount - rows;
        firstRow = std::min (firstRow, lastRow);
        const int next = firstRow == lastRow ? 0 : std::min (lastRow, firstRow + rows);
        auto bank = tile (controls, 0, 3);
        v.button (bank, lastRow > 0 ? Target { Action::rowBank, next } : Target {}, "");
        bank.reduce (6, 4);
        if (lastRow > 0)
        {
            const auto centre = bank.removeFromLeft (18).getCentre();
            const float dy = ((next > firstRow) != host.layout.reverseTracks) ? 6.0f : -6.0f;
            if (v.g)
            {
                v.g->setColour (P::accent);
                v.g->drawArrow ({ centre.translated (0, -dy), centre.translated (0, dy) }, 2, 10, 6);
            }
        }
        const auto range = String (next + 1) + String::fromUTF8 ("–") + String (next + rows);
        v.label (bank, (bank.getWidth() >= 78 ? "Tracks " : "T") + range, 14, lastRow > 0 ? P::text : P::muted);
        v.button (tile (controls, 1, 3), { Action::page, columns }, String (start + 1) + String::fromUTF8 ("–") + String (std::min (start + columns, count)));
        v.button (tile (controls, 2, 3), { Action::lock }, overviewLocked ? "Unlock" : "Lock", overviewLocked);
        if (!v.g && !area.contains (v.point)) return;
        const float progress = rowSlideStarted > 0 ? std::clamp (static_cast<float> ((now() - rowSlideStarted) / rowSlideMs), 0.0f, 1.0f) : 1.0f;
        const float eased = progress * progress * (3 - 2 * progress);
        const float offset = std::lerp (static_cast<float> (previousRow), static_cast<float> (firstRow), eased);
        // Moving cells must not turn a second tap into an edit on another track.
        if (!v.g && progress < 1) return;
        std::optional<juce::Graphics::ScopedSaveState> clip;
        if (v.g)
        {
            clip.emplace (*v.g);
            v.g->reduceClipRegion (area.toNearestInt());
        }
        const float height = area.getHeight() / static_cast<float> (std::max (1, rows));
        for (int ch = static_cast<int> (offset); ch < std::min (p.channelCount, static_cast<int> (offset) + rows + 1); ++ch)
        {
            const float relative = static_cast<float> (ch) - offset;
            const float top = host.layout.reverseTracks ? static_cast<float> (rows - 1) - relative : relative;
            auto row = area.withHeight (height).translated (0, top * height);
            const auto title = row.removeFromLeft (58);
            v.hit (title, { Action::track, ch });
            v.fill (title.reduced (3, 5), colour (ch).withAlpha (ch == track ? 0.34f : 0.13f), 5);
            v.label (title, name (ch), 17, colour (ch));
            for (int i = 0; i < columns && start + i < count; ++i)
            {
                const Location loc { ch, start + i };
                const auto cell = tile (row, i, columns);
                if (owner (loc) != loc) continue;
                v.hit (cell, { .action = Action::step, .index = loc.key(), .stepBounds = cell });
                const bool enabled = c.cell (loc).enabled;
                v.fill (cell.reduced (3), enabled ? colour (ch) : loc.step % 4 == 0 ? P::raised : P::surface);
                v.label (cell, String (loc.step + 1), 14, enabled ? colour (ch).contrasting().withAlpha (0.72f) : P::muted);
                if (c.playingStep == loc.step + 1) v.ring (cell.reduced (2), P::white);
            }
        }
        return;
    }
    const bool narrow = area.getWidth() < 336;
    const float cycleHeight = narrow ? 84.0f : 44.0f;
    const float reserve = inspected >= 0 ? 88 + cycleHeight : 111;
    const float side = std::min (area.getWidth(), area.getHeight() - reserve);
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
        v.hit (hit, { .action = Action::step, .index = loc.key(), .stepBounds = hit });
        const auto& cell = c.cell (loc);
        const int value = cellValue (cell, Layer::velocity, cc);
        const bool selected = std::ranges::find (selectedSteps, loc) != selectedSteps.end();
        v.fill (r, cell.enabled ? P::surface.interpolatedWith (ink, 0.26f) : P::surface, 12);
        auto body = r.reduced (6, 4);
        auto top = body.removeFromTop (18);
        v.label (top.removeFromLeft (21), String (loc.step + 1), 15, cell.enabled ? P::white : P::muted);
        if (c.playingStep == loc.step + 1) v.fill (top.removeFromRight (9).withSizeKeepingCentre (8, 8), P::white, 4);
        if (cell.enabled)
        {
            if (cell.cycle > 1 && body.getHeight() > 10)
            {
                const auto strip = body.removeFromBottom (8);
                for (int beat = 0; beat < std::min (cell.cycle, 8); ++beat)
                {
                    const auto segment = tile (strip, beat, std::min (cell.cycle, 8)).reduced (0.75f, 1.5f);
                    v.fill (segment, (cell.cycleMask & (1 << beat)) ? P::accent : P::app, 2);
                }
            }
            if (cell.probability < 100) v.label (top, String (cell.probability) + "%", 12);
            for (int part = 0; part < cell.roll; ++part)
            {
                auto bar = tile (body, part, cell.roll).reduced (cell.roll > 1 ? 1.0f : 0.0f, 1);
                const int level = cell.roll > 1 ? splitValue (cell, part, cc) : value;
                v.fill (bar.removeFromBottom (std::max (3.0f, bar.getHeight() * static_cast<float> (level) / 127)), ink, 4);
            }
        }
        if (c.sourceFlashes[static_cast<size_t> (track)][static_cast<size_t> (loc.step)] > now())
            v.fill (r, P::white.withAlpha (0.32f), 12);
        if (selected || c.playingStep == loc.step + 1) v.ring (r, P::white);
    }
    if (inspected >= 0)
    {
        const Location loc { track, inspected };
        const auto& cell = c.cell (loc);
        const auto beats = area.removeFromBottom (cycleHeight);
        auto toggle = area.removeFromRight (area.getWidth() / 5);
        if (c.canSlide (track))
        {
            const bool active = std::ranges::all_of (selectedSteps, [this] (Location step) { return c.stepGlides (step); });
            v.button (toggle.removeFromBottom (toggle.getHeight() / 2), { Action::glide }, "Glide", active, ink);
        }
        v.button (toggle, { Action::presets }, "", presetsOpen, ink);
        const auto labelInk = presetsOpen ? ink.contrasting() : P::text;
        v.label (toggle.translated (0, -10), "Roll /", 15, labelInk);
        v.label (toggle.translated (0, 10), "Triplet", 15, labelInk);
        if (presetsOpen)
        {
            for (size_t i = 0; i < rhythmPresets.size(); ++i)
            {
                const auto& preset = rhythmPresets[i];
                const int span = preset.span (p.beatsPerStep);
                const int index = static_cast<int> (i);
                const bool fits = c.canFitSpans (selectedSteps, span);
                const auto option = tile (area, index % 3, 3, index / 3, 2);
                const bool active = fits && cell.span == span && cell.roll == preset.split;
                v.button (option, fits ? Target { Action::preset, index } : Target {}, "", active, ink);
                const auto optionInk = active ? ink.contrasting() : fits ? P::text : P::faint;
                const String label (preset.label);
                v.label (option.translated (0, -9), label.upToFirstOccurrenceOf (" ", false, false), 15, optionInk);
                v.label (option.translated (0, 9), label.fromFirstOccurrenceOf (" ", false, false), 15, optionInk);
            }
        }
        for (int i = 0; i < 8; ++i)
        {
            const auto r = narrow ? tile (beats, i % 4, 4, i / 4, 2) : tile (beats, i, 8);
            const bool on = i < cell.cycle && (cell.cycleMask & (1 << i)) != 0;
            v.hit (r, { Action::beat, i });
            v.fill (r.reduced (3), on ? ink : i < cell.cycle ? P::raised : P::shell);
            v.label (r, String (i + 1), 16, on ? ink.contrasting() : i < cell.cycle ? P::text : P::faint);
            if (c.sourceCycleFlashes[static_cast<size_t> (track)][static_cast<size_t> (inspected)] > now()
                && c.sourceCycleSteps[static_cast<size_t> (track)][static_cast<size_t> (inspected)] == i + 1)
                v.ring (r.reduced (2), P::white);
        }
        if (presetsOpen) return;
        const std::array titles { cc ? "CC" : "Vel", "Prob", "Span", "Split" };
        const std::array data { cellValue (cell, Layer::velocity, cc), cell.probability, cell.span, cell.roll };
        int span = 1;
        while (span < count - inspected && c.canFitSpans (selectedSteps, span + 1)) ++span;
        const std::array limits { 127, 100, span, Constants::maxRoll };
        for (size_t i = 0; i < data.size(); ++i)
        {
            const int index = static_cast<int> (i);
            const String value = String (data[i]) + (i == 1 ? "%" : "");
            v.fader (tile (area, index, 4), { Action::parameter, index, data[i], i == 1 || (i == 0 && cc) ? 0 : 1, limits[i] }, titles[i], value, ink);
        }
        return;
    }
    auto bar = area.removeFromTop (44);
    if (count > 16)
        v.button (bar.removeFromLeft (78), { Action::page, 16 }, String (firstStep + 1) + " - " + String (std::min (firstStep + 16, count)));
    v.button (bar.removeFromRight (94), { Action::overview }, "Overview");
    const auto mix = c.trackMix();
    v.button (bar.removeFromLeft (58), { Action::mute }, "Mute", mix.muted[static_cast<size_t> (track)], ink);
    v.button (bar.removeFromLeft (56), { Action::solo }, "Solo", mix.solo[static_cast<size_t> (track)], ink);
    v.button (bar, { Action::selectSteps }, selecting ? "Done" : "Select", selecting, ink);
    v.hit (area, { .action = Action::preview, .stepBounds = area.reduced (8, 5) });
    v.fill (area.reduced (3), P::shell);
    const float cellWidth = std::max (1.0f, (area.getWidth() - 68) / static_cast<float> (count));
    previewRows = std::min (p.channelCount, juce::jlimit (5, 10, juce::roundToInt ((area.getHeight() - 10) / cellWidth)));
    const int rows = previewRows;
    miniStart = juce::jlimit (0, p.channelCount - rows, track - rows / 2);
    if (!v.g || rows <= 0) return;
    const auto viewport = area.reduced (8, 5);
    juce::Graphics::ScopedSaveState clip (*v.g);
    v.g->reduceClipRegion (viewport.toNearestInt());
    const float offset = juce::jlimit (0.0f, static_cast<float> (p.channelCount - rows), previewSlide.position);
    const float height = viewport.getHeight() / static_cast<float> (rows);
    const int start = static_cast<int> (offset);
    for (int ch = start; ch < std::min (p.channelCount, start + rows + 1); ++ch)
    {
        const float relative = static_cast<float> (ch) - offset;
        const float top = host.layout.reverseTracks ? static_cast<float> (rows - 1) - relative : relative;
        auto row = viewport.withHeight (height).translated (0, top * height);
        if (ch == track) v.fill (row, ink.withAlpha (0.2f), 4);
        v.label (row.removeFromLeft (52), name (ch), 13, ch == track ? ink : P::muted);
        for (int i = 0; i < count; ++i)
        {
            const auto r = tile (row, i, count).reduced (count > 32 ? 0.5f : 1.3f, 2);
            v.fill (r, c.cell ({ ch, i }).enabled ? colour (ch) : P::raised, 2);
            if (i + 1 == c.playingStep) v.fill (r, P::white.withAlpha (0.45f), 2);
        }
    }
}

void PortraitEditor::sequencePreview (Canvas& v, Rect area, const PerformanceTrackMix& mix)
{
    if (!v.g) return;
    sequenceBounds = area;
    if (!v.g->clipRegionIntersects (area.getSmallestIntegerContainer())) return;

    // Both fields describe the same audio sample, even across a step boundary.
    const auto cursor = c.processor.getPlaybackCursor();
    const auto position = p.song.enabled && c.playingStep > 0 ? p.timeline.at (p.song, cursor.step) : SongTimeline::Position { -1, -1, 0, 0 };
    const int source = position.block >= 0 ? position.source : c.source();
    const auto index = static_cast<size_t> (std::max (0, source));
    const auto& pattern = source < 0 ? p.generated : p.sources[index];
    const int count = source < 0 ? p.generatedStepCount : p.sourceSettings[index].stepCount;
    if (count < 1 || p.channelCount < 1) return;

    v.fill (area.reduced (3), P::shell);
    auto plot = area.reduced (9, 8);
    auto ruler = plot.removeFromTop (18);
    const int group = count > 32 ? 8 : 4;
    const float width = plot.getWidth() / static_cast<float> (count);
    const float height = plot.getHeight() / static_cast<float> (p.channelCount);
    const float gap = std::min (1.0f, width * 0.09f);
    const auto time = now();
    for (int step = 0; step < count; ++step)
    {
        const auto column = tile (plot, step, count);
        if (step % group == 0)
            v.label (ruler.withX (column.getX()).withWidth (std::min (22.0f, plot.getRight() - column.getX())),
                     String (step + 1), 12, P::muted);
        const auto background = step / group % 2 == 0 ? P::raised : P::surface;
        for (int ch = 0; ch < p.channelCount; ++ch)
        {
            const auto channel = static_cast<size_t> (ch);
            const auto pos = static_cast<size_t> (step);
            const int row = host.layout.reverseTracks ? p.channelCount - 1 - ch : ch;
            const auto r = tile (column, 0, 1, row, p.channelCount).reduced (gap, std::min (0.7f, height * 0.12f));
            const auto& cell = pattern[channel][pos];
            if (!cell.enabled)
            {
                v.g->setColour (background);
                v.g->fillRect (r);
                continue;
            }
            const bool muted = source == c.source() ? mix.suppressed (channel) : p.sourceChannelMutes[index][channel];
            const auto& flashesForTrack = source < 0 ? c.generatedFlashes[channel] : c.sourceFlashes[channel];
            const bool lit = c.playingStep > 0 && flashesForTrack[pos] > time;
            const int hits = std::min (cell.roll, std::max (1, static_cast<int> (r.getWidth() / 3)));
            const float strength = 0.45f + 0.55f * static_cast<float> (cellValue (cell, Layer::velocity, p.channels[channel].controller)) / 127;
            v.g->setColour ((lit ? P::white : colour (ch)).withMultipliedAlpha (muted ? 0.28f : strength));
            for (int hit = 0; hit < hits; ++hit)
                v.g->fillRect (tile (r, hit, hits).reduced (hits > 1 ? 0.5f : 0.0f, 0));
        }
    }
    if (c.playingStep > 0)
    {
        const auto currentColumn = tile (plot, wrap (position.block >= 0 ? position.step : cursor.step, count), count);
        v.g->setColour (P::white.withAlpha (0.18f));
        v.g->fillRect (currentColumn);
        const float x = currentColumn.getX() + width * cursor.fraction;
        v.g->setColour (P::white);
        v.g->fillRect (x - 1, plot.getY(), 2.0f, plot.getHeight());
    }
}

void PortraitEditor::kitStrip (Canvas& v, Rect& area)
{
    const auto end = p.channels.begin() + p.channelCount;
    const auto first = std::find_if (p.channels.begin(), end, [] (const auto& ch) { return ch.sound.enabled; });
    if (first == end) return;

    auto strip = area.removeFromBottom (50);
    const int kit = c.kitIndex();
    const bool enabled = !host.jamTarget;
    v.button (strip.removeFromLeft (60), enabled && kit > 0 ? Target { Action::kit, kit - 1 } : Target {}, String::fromUTF8 ("−"));
    v.button (strip.removeFromRight (60), enabled && kit + 1 < c.kitCount() ? Target { Action::kit, kit + 1 } : Target {}, "+");
    v.button (strip, enabled ? Target { Action::kitMenu, kit } : Target {}, "Kit " + (kit == TrackSound::kitCount ? String ("U") : String (kit + 1)) + String::fromUTF8 ("  ▾"));
}

void PortraitEditor::pads (Canvas& v, Rect area)
{
    const bool jam = host.jamTarget.has_value();
    const auto controls = area.removeFromBottom (getHeight() < 700 ? 48 : 54);
    kitStrip (v, area);
    v.button (tile (controls, 0, 2), { Action::jam }, jam ? capturing ? "Finish Capture" : "Cancel Capture" : "Capture", jam, P::recording);
    v.button (tile (controls, 1, 2), { Action::fixed }, fixed ? String ("Fixed vel") : String ("Touch velocity"), fixed);
    const auto mix = c.trackMix();
    const auto preview = area.removeFromTop (std::min (120.0f, area.getHeight() * 0.21f));
    if (jam)
        v.label (preview, capturing ? "Finish on the next downbeat" : "Play a pad to start", 18);
    else
        sequencePreview (v, preview, mix);
    for (int i = 0; i < p.channelCount; ++i)
    {
        const auto index = static_cast<size_t> (i);
        const auto r = tile (area, i % 4, 4, host.layout.reverseTracks ? 3 - i / 4 : i / 4, 4);
        const auto ink = colour (i);
        const bool lit = flashes[index] > now();
        const auto depth = juce::jlimit (0.0f, 1.0f, (v.point.y - r.getY()) / r.getHeight());
        v.hit (r, { Action::pad, i, juce::roundToInt (127 - depth * 110) });
        v.fill (r.reduced (4), lit ? ink : P::surface.interpolatedWith (ink, 0.18f), 12);
        v.label (r.reduced (6), name (i), 18, lit ? ink.contrasting() : P::white);
        v.label (r.withHeight (30), mix.suppressed (index) ? "Mute" : String (i + 1), 14, lit ? ink.contrasting() : ink);
        v.fill (r.withSizeKeepingCentre ((r.getWidth() - 30) * 0.85f, 6).withY (r.getBottom() - 18), ink, 3);
    }
}

PerformanceTrackMix::Mask PortraitEditor::noteTracks() const
{
    PerformanceTrackMix::Mask notes;
    for (size_t i = 0; i < static_cast<size_t> (p.channelCount); ++i)
        if (!p.channels[i].controller && !p.channels[i].sound.enabled) notes.set (i);
    return notes;
}

void PortraitEditor::rack (Canvas& v, Rect area)
{
    const auto mix = c.trackMix();
    const auto notes = noteTracks();
    std::array<int, Constants::maxChannels> drums {};
    int count = 0, note = -1;
    for (int i = 0; i < p.channelCount; ++i)
    {
        const auto index = static_cast<size_t> (i);
        if (notes[index] && (note < 0 || i == track)) note = i;
        if (p.channels[index].sound.enabled && !p.channels[index].controller)
            drums[static_cast<size_t> (count++)] = i;
    }
    if (host.layout.reverseTracks) std::reverse (drums.begin(), drums.begin() + count);
    auto header = area.removeFromTop (48);
    const int capacity = std::max (1, static_cast<int> (area.getHeight() / 46) - (note >= 0 ? 1 : 0));
    if (rackStart >= count || count <= capacity) rackStart = 0;
    const int shown = std::min (count - rackStart, capacity);
    if (count > capacity)
        v.button (header.removeFromRight (110), { Action::rackPage, rackStart + shown < count ? rackStart + shown : 0 },
                  String (rackStart + 1) + "-" + String (rackStart + shown) + " / " + String (count));
    v.label (header, "Rack", 19);
    if (count == 0 && note < 0) return v.label (area, "No sound or note tracks", 16, P::muted);

    // Keep the shared instrument in the same position on every bank.
    const float height = std::min (90.0f, area.getHeight() / static_cast<float> (std::min (capacity, count) + (note >= 0 ? 1 : 0)));
    const auto strip = [&] (int channel, bool synth)
    {
        const auto index = static_cast<size_t> (channel);
        const auto& ch = p.channels[index];
        const auto ink = synth ? P::accent : colour (channel);
        const bool muted = synth ? p.melodic.muted : mix.muted[index];
        const bool solo = synth ? (mix.solo & notes) == notes : mix.solo[index];
        auto row = area.removeFromTop (height);
        const float side = std::clamp (row.getWidth() * 0.14f, 46.0f, 60.0f);
        const auto soloBox = row.removeFromRight (side);
        const auto muteBox = row.removeFromRight (side);
        const int id = synth ? -1 : channel;
        v.button (soloBox, { .action = Action::rackSolo, .index = id, .stepBounds = soloBox }, "S", solo, ink);
        v.button (muteBox, { .action = Action::rackMute, .index = id, .stepBounds = muteBox }, "M", muted, P::recording);
        const auto title = row.removeFromLeft (row.getWidth() * 0.34f);
        v.hit (title, { Action::rackTrack, channel });
        v.fill (title.reduced (3), P::surface.interpolatedWith (ink, 0.14f));
        auto label = title.reduced (9, 5);
        v.label (label, synth ? (p.melodic.enabled ? "Synth" : "Synth off") : name (channel), 15, ink);
        const int level = synth ? p.melodic.patch.values[MelodicPatch::level] : ch.sound.level;
        v.hit (row, { Action::rackLevel, synth ? -1 : channel, level, 0, 100, row });
        v.fill (row.reduced (3), P::surface);
        auto inner = row.reduced (10, 8);
        auto bar = inner.removeFromBottom (6);
        v.fill (bar, P::border, 3);
        v.fill (bar.withWidth (bar.getWidth() * static_cast<float> (level) / 100), ink, 3);
        v.label (inner.removeFromRight (34), String (level), 16);
        v.label (inner, "Level", 14, P::muted);
    };
    if (note >= 0) strip (note, true);
    for (int i = 0; i < shown; ++i)
        strip (drums[static_cast<size_t> (rackStart + i)], false);
}

void PortraitEditor::sounds (Canvas& v, Rect area)
{
    const auto& ch = p.channels[static_cast<size_t> (track)];
    const auto& sound = ch.sound;
    const auto ink = sound.enabled || ch.controller ? colour (track) : P::accent;
    const auto header = getLocalBounds().toFloat().withHeight (area.getY());
    String activeTitle, activeValue;
    const auto dial = [&] (Rect r, Target t, const String& title, const String& value)
    {
        if (t.action == Action::synth && synthKeys[static_cast<size_t> (t.index)] == MelodicPatch::glide)
            v.fader (r, t, title, String (juce::roundToInt (MelodicPatch::glideMs (dialValue (t)))) + " ms", ink);
        else
            v.dial (r, t, title, ink);
        // Values change during a drag, but the control identity stays the same.
        if (v.g && touch && touch->target.action == t.action && touch->target.index == t.index)
        {
            activeTitle = title;
            activeValue = value;
            const bool fine = touch->fine;
            const double precise = dialValue (t);
            if (fine) activeTitle += "  Fine";
            if (t.action == Action::synth && synthKeys[static_cast<size_t> (t.index)] == MelodicPatch::glide)
                activeValue = String (juce::roundToInt (MelodicPatch::glideMs (precise))) + " ms";
            else if ((t.action == Action::synth || (t.index != TrackSound::sample && t.index != TrackSound::division))
                     && (fine || !juce::approximatelyEqual (precise, static_cast<double> (t.value))))
                activeValue = String (precise, 1);
        }
    };
    auto controls = area.removeFromTop (54);
    v.button (controls.removeFromRight (76), { Action::rack }, "Rack");
    if (ch.controller)
    {
        v.label (area, "Rotate for MIDI CC routing", 18);
        return;
    }
    if (sound.enabled)
    {
        const float buttonWidth = std::min (70.0f, controls.getWidth() * 0.25f);
        v.button (controls.removeFromRight (buttonWidth), { Action::audition }, "Test", true, ink);
        v.button (controls.removeFromRight (buttonWidth), { Action::rackSolo, track }, "Solo", c.trackMix().solo[static_cast<size_t> (track)], ink);
        v.button (controls, { Action::sample }, ch.userSample.matches (sound) ? String (ch.userSample.name) : "Browse samples");
        kitStrip (v, area);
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
                dial (r, { Action::sound, lane.control, data[index], lane.low, lane.high }, lane.label, value);
            }
        }
    }
    else
    {
        v.fader (controls.removeFromRight (78), { Action::note, 0, ch.note, 0, 127 }, "Note", juce::MidiMessage::getMidiNoteName (ch.note, true, true, 4), ink);
        v.button (controls.removeFromRight (64), { Action::synthSolo }, "Solo", c.trackMix().solo == noteTracks(), ink);
        v.button (controls, { Action::synthPower }, p.melodic.enabled ? "Synth on" : "Synth off", p.melodic.enabled, ink);
        auto presets = area.removeFromTop (44);
        for (int direction : { -1, 1 })
        {
            const auto button = direction < 0 ? presets.removeFromLeft (48) : presets.removeFromRight (48);
            v.button (button, { Action::factoryPreset, direction }, "");
            if (v.g) phoneMenu::drawIcon (*v.g, direction < 0 ? phoneMenu::previous : phoneMenu::next, button.withSizeKeepingCentre (24, 24), P::text);
        }
        v.label (presets, host.melodicView.presetTitle(), 16);
        auto pitch = area.removeFromBottom (46);
        const float stepWidth = std::min (66.0f, pitch.getWidth() * 0.18f);
        const auto& tuning = p.melodic.patch.values;
        for (const int delta : { -12, 12, -1, 1 })
        {
            const auto button = delta < 0 ? pitch.removeFromLeft (stepWidth) : pitch.removeFromRight (stepWidth);
            const bool octave = std::abs (delta) == 12;
            const int value = tuning[octave ? MelodicPatch::octaveShift : MelodicPatch::semitones];
            const int limit = octave ? 3 : 12;
            const bool enabled = delta < 0 ? value > -limit : value < limit;
            v.button (button, enabled ? Target { Action::transpose, delta } : Target {},
                      (delta < 0 ? String::fromUTF8 ("−") : String ("+")) + String (std::abs (delta)));
        }
        const int total = 12 * tuning[MelodicPatch::octaveShift] + tuning[MelodicPatch::semitones];
        v.label (pitch.removeFromTop (19), "Transpose", 13, P::muted);
        v.label (pitch, (total > 0 ? "+" : "") + String (total) + " st", 16, ink);
        auto display = area.removeFromTop (juce::jlimit (68.0f, 134.0f, area.getHeight() * 0.24f));
        const auto xy = display.removeFromLeft (std::min (display.getHeight(), display.getWidth() * 0.35f)).reduced (3);
        v.fill (xy, P::shell);
        v.hit (xy, { Action::xy, 0, 0, 0, 0, xy });
        v.fill (display.reduced (3), P::shell);
        if (v.g)
        {
            const auto& patch = p.melodic.patch;
            MelodicView::paintSpectrum (*v.g, xy, patch, true);
            const int stage = touch && touch->target.action == Action::synth ? touch->target.index : -1;
            auto env = display.reduced (8);
            auto wave = env.removeFromTop (env.getHeight() * 0.35f);
            host.melodicView.paintPortraitWave (*v.g, wave.removeFromRight (wave.getWidth() * 0.48f), patch, p.tempo, *this);
            MelodicView::paintEnvelopePreview (*v.g, env, patch, ink, stage);
        }
        constexpr std::array titles { "Attack", "Decay", "Sustain", "Release", "Material", "Motion", "Tone", "Drive",
                                      "Filter", "Res", "Env", "Width", "Reverb", "Delay", "Glide", "Level" };
        for (size_t i = 0; i < synthKeys.size(); ++i)
        {
            const int index = static_cast<int> (i);
            const auto key = synthKeys[i];
            const int value = p.melodic.patch.values[key];
            const auto r = tile (area, index % 4, 4, index / 4, 4);
            const bool bipolar = key == MelodicPatch::filter || key == MelodicPatch::filterEnv || key == MelodicPatch::motion;
            dial (r, { Action::synth, index, value, bipolar ? -100 : 0, 100 }, titles[i], key == MelodicPatch::glide ? String (juce::roundToInt (MelodicPatch::glideMs (value))) + " ms" : String (value));
        }
    }
    if (!v.g || activeTitle.isEmpty()) return;
    v.fill (header, P::app, 0);
    v.fill (header.reduced (6), P::surface);
    auto readout = header.reduced (16, 12);
    if (filterActive())
    {
        const auto row = sound.enabled ? track : Constants::maxChannels;
        const auto plot = readout.removeFromRight (readout.getWidth() * 0.61f);
        host.controlPreview.paintPortraitFilter (*v.g, plot, static_cast<size_t> (row), ink);
    }
    else if (touch && touch->target.action == Action::sound && touch->target.index == TrackSound::decay)
    {
        const auto plot = readout.removeFromRight (readout.getWidth() * 0.65f);
        decayWave.setDecaySample (sound, ch.userSample);
        decayWave.paint (*v.g, plot, sound.precise (TrackSound::decay, sound.current().decayAmount), sound.slope, ink);
    }
    ControlPreview::paintDialValue (*v.g, readout.withSizeKeepingCentre (readout.getWidth(), 76), activeTitle, activeValue, ink);
}

SongTimeline::Position PortraitEditor::songPosition() const
{
    if (!overviewLocked && p.song.enabled && c.playingStep > 0) return p.timeline.at (p.song, c.playingGlobalStep);
    return { -1, -1, 0, 0 };
}

int PortraitEditor::songDestination (Point point) const
{
    if (!songArea.contains (point) || !p.song.count) return -1;
    const auto row = static_cast<int> ((point.y - songArea.getY()) * static_cast<float> (songRows) / songArea.getHeight());
    return std::min (p.song.count - 1, firstBlock + row * 2 + (point.x >= songArea.getCentreX() ? 1 : 0));
}

PortraitEditor::Rect PortraitEditor::songGhost (Point pointer) const
{
    const auto slot = tile (songArea, 0, 2, 0, songRows);
    const auto x = juce::jlimit (slot.getCentreX(), songArea.getRight() - slot.getWidth() / 2, pointer.x);
    return slot.withCentre ({ x, pointer.y - slot.getHeight() / 2 - 32 });
}

void PortraitEditor::song (Canvas& v, Rect area)
{
    const auto& song = p.song;
    auto bar = area.removeFromTop (54);
    v.button (tile (bar, 0, 2), { Action::songPower }, song.enabled ? "Song on" : "Song off", song.enabled);
    v.button (tile (bar, 1, 2), { Action::append }, "+ Pattern " + String (c.source() + 1));
    if (!song.count) return;
    const auto edit = area.removeFromBottom (54);
    v.button (tile (edit, 0, 4), { Action::earlier }, "Earlier");
    v.button (tile (edit, 1, 4), { Action::later }, "Later");
    v.button (tile (edit, 2, 4), { Action::duration }, "Length");
    v.button (tile (edit, 3, 4), { Action::remove }, "Remove");
    const bool paged = song.count > 2 * static_cast<int> (area.getHeight() / 59);
    const auto pages = area.removeFromBottom (paged ? 44 : 0);
    songArea = area;
    songRows = std::max (1, static_cast<int> (area.getHeight() / 59));
    const int pageSize = songRows * 2;
    firstBlock = std::min (firstBlock / 2 * 2, lastSongStart());
    if (paged)
    {
        const int end = std::min (firstBlock + pageSize, song.count);
        v.button (tile (pages, 0, 3), { firstBlock > 0 ? Action::scroll : Action::none, -pageSize }, "Previous");
        v.label (tile (pages, 1, 3), String (firstBlock + 1) + String::fromUTF8 ("–") + String (end) + " of " + String (song.count), 14, P::muted);
        v.button (tile (pages, 2, 3), { end < song.count ? Action::scroll : Action::none, pageSize }, "Next");
    }
    const int from = touch && touch->target.action == Action::block && touch->dragged ? touch->target.index : -1;
    const int to = from >= 0 ? songDestination (songPointer) : -1;
    const auto position = songPosition();
    const auto slot = [&] (int index)
    {
        const int i = index - firstBlock;
        return tile (area, i % 2, 2, i / 2, songRows);
    };
    // Keep the underlying blocks stationary so the insertion edge never
    // changes sides under a stationary finger.
    const auto card = [&] (Rect r, int index, bool floating)
    {
        const auto& item = song.blocks[static_cast<size_t> (index)];
        const bool selected = !floating && from < 0 && index == block;
        const bool playing = index == position.block;
        const auto box = r.reduced (3);
        if (floating)
            juce::DropShadow (juce::Colours::black.withAlpha (0.55f), 10, { 0, 4 }).drawForRectangle (*v.g, box.toNearestInt());
        v.fill (box, floating ? P::raised.interpolatedWith (P::accent, 0.23f)
                             : playing ? P::surface.interpolatedWith (P::accent, 0.38f)
                             : selected ? P::raised : P::surface);
        if (floating || selected || playing) v.ring (box, playing && !floating ? P::white : P::accent);
        if (playing)
        {
            const float progress = static_cast<float> (position.step + 1) / static_cast<float> (position.step + position.remaining);
            v.fill (box.withTrimmedLeft (6).withWidth ((box.getWidth() - 12) * progress).withHeight (3).withY (box.getBottom() - 5), P::white, 1.5f);
        }
        r = r.reduced (10, 7);
        auto heading = r.removeFromTop (22);
        const auto grip = heading.removeFromRight (19).withSizeKeepingCentre (12, 1.5f);
        for (int line = -1; line <= 1; ++line)
            v.fill (grip.translated (0, static_cast<float> (line * 4)), P::muted, 0.75f);
        v.label (heading.removeFromLeft (27), String (index + 1), 13, playing ? P::white : P::muted);
        const auto duration = String (item.quarters * 0.25, item.quarters % 4 == 0 ? 0 : item.quarters % 2 == 0 ? 1 : 2);
        v.label (heading.removeFromRight (42), duration + String::fromUTF8 ("×"), 14, P::muted);
        v.label (heading, (heading.getWidth() < 67 ? "P" : "Pattern ") + String (item.source + 1), 15);
        r = r.reduced (1, 2);
        v.fill (r, P::shell, 3);
        const auto source = static_cast<size_t> (item.source);
        const int steps = p.sourceSettings[source].stepCount;
        for (int ch = 0; ch < p.channelCount; ++ch)
            for (int s = 0; s < steps; ++s)
                if (p.sources[source][static_cast<size_t> (ch)][static_cast<size_t> (s)].enabled)
                    v.fill (tile (r, s, steps, host.layout.reverseTracks ? p.channelCount - 1 - ch : ch, p.channelCount), colour (ch), 0);
    };
    for (int index = firstBlock; index < std::min (firstBlock + pageSize, song.count); ++index)
    {
        const auto r = slot (index);
        v.hit (r, { Action::block, index });
        if (!v.g) continue;
        card (r, index, false);
        if (index == from || index == landingBlock)
            v.fill (r.reduced (2), P::app.withAlpha (0.72f));
    }
    if (!v.g) return;
    const auto ease = [] (double started)
    {
        const float remaining = 1 - juce::jlimit (0.0f, 1.0f, static_cast<float> ((now() - started) / 150.0));
        return remaining * remaining * remaining;
    };
    if (from >= 0)
    {
        if (to >= 0 && to != from)
        {
            const auto target = slot (to);
            const float edge = to < from ? target.getX() : target.getRight();
            v.fill (target.reduced (3), P::accent.withAlpha (0.14f));
            v.fill ({ edge - 2, target.getY() + 5, 4, target.getHeight() - 10 }, P::accent, 2);
            for (float y : { target.getY() + 5, target.getBottom() - 5 })
                v.fill ({ edge - 4, y - 4, 8, 8 }, P::accent, 4);
        }
        auto ghost = songGhost (songPointer);
        ghost.translate (0, 10 * ease (liftStarted));
        card (ghost, from, true);
        v.fill (edit.reduced (3), P::shell);
        v.label (edit, to < 0 ? String ("Release to cancel") : "Move " + String (from + 1) + String::fromUTF8 ("  →  ") + String (to + 1), 16, P::accent);
    }
    else if (landingBlock >= firstBlock && landingBlock < std::min (firstBlock + pageSize, song.count))
    {
        const auto target = slot (landingBlock);
        const auto offset = (songGhost (songPointer).getCentre() - target.getCentre()) * ease (landingStarted);
        card (target.translated (offset.x, offset.y), landingBlock, true);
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
    // Keep the viewport stable while editing. Appending can introduce a pager
    // and reduce capacity, so let the new layout clamp to the last full page.
    if (t.action == Action::append) firstBlock = block;
    else if (block < firstBlock) firstBlock = block;
    else if (block >= firstBlock + 2 * songRows) firstBlock = (block / 2 - songRows + 1) * 2;
}

ValueControl& PortraitEditor::humanizeControl (int index)
{
    return index == 0 ? host.velocityHumanize : host.timingHumanize;
}

void PortraitEditor::options (Canvas& v, Rect area)
{
    auto& processor = c.processor;
    auto title = area.removeFromTop (42);
    v.label (title, host.projectTitle() + (processor.isDocumentModified() ? " *" : ""), 19);
    auto projects = area.removeFromTop (50);
    constexpr std::array names { "New", "Load", "Save", "Save As" };
    for (int i = 0; i < 4; ++i)
        v.button (tile (projects, i, 4), { Action::project, i == 3 ? 5 : i }, names[static_cast<size_t> (i)]);
    auto tools = area.removeFromTop (46);
    if (processor.showLinkSettings)
        v.button (tools.removeFromRight (tools.getWidth() / 2), { Action::linkSettings }, "Ableton Link");
    v.button (tools, { Action::scaleMenu }, "Scale");
    const auto row = [area] (int i) { return tile (area, 0, 1, i, 3); };
    v.setting (tile (row (0), 0, 2), { Action::length, 0, touch && touch->target.action == Action::length ? touch->last : length(), 1, Constants::maxSteps }, "Grid Length",
             String (touch && touch->target.action == Action::length ? touch->last : length()));
    auto division = tile (row (0), 1, 2);
    v.button (division, { .action = Action::rate, .stepBounds = division }, "");
    division.reduce (7, 6);
    v.label (division.removeFromTop (division.getHeight() * 0.43f), "Grid Division", 14, P::muted);
    v.label (division.withTrimmedBottom (10), host.rate.getButtonText(), 20);
    const int quantize = processor.getPatternRecordingQuantizeStrength();
    v.setting (tile (row (1), 0, 2), { Action::quantize, 0, quantize, 0, 100 }, "Quantize", String (quantize) + "%");
    const bool mpc = host.samplePreferences().getBoolValue ("mpcSwingScale", false);
    v.setting (tile (row (1), 1, 2), { Action::swing, 0, p.swing, 0, mpc ? 100 : 99 }, mpc ? "MPC swing" : "Swing",
             (mpc ? String (50 + p.swing * 0.25, 2) : String (p.swing)) + "%");
    for (int i = 0; i < 2; ++i)
    {
        const auto& control = humanizeControl (i);
        const int amount = i == 0 ? p.velocityHumanize : p.timingHumanize;
        v.setting (tile (row (2), i, 2), { Action::humanize, i, amount, control.minimum, control.maximum },
                 i == 0 ? "Humanize velocity" : "Humanize timing", String (amount) + "%");
    }
}

void PortraitEditor::cancelTouch()
{
    sweep.reset();
    landingBlock = -1;
    lastDialTap = {};
    const auto old = std::exchange (touch, std::nullopt);
    if (old && old->editing && c.editing()) c.cancel();
    if (old) repaint();
}

bool PortraitEditor::current() const
{
    if (!touch || touch->epoch != c.processor.getUiBridge().getDocumentEpoch() || touch->source != c.source()
        || (touch->editing && !c.editing())) return false;
    const auto t = touch->target;
    if (t.action == Action::block) return songAtPress == p.song;
    if (t.action == Action::step || t.action == Action::parameter || t.action == Action::beat || t.action == Action::glide || t.action == Action::preset)
    {
        const auto loc = t.action == Action::step ? Location { t.index / Constants::maxSteps, t.index % Constants::maxSteps }
                                                  : Location { track, inspected };
        return loc.valid() && owner (loc) == loc && c.cell (loc) == touch->expected
            && std::ranges::all_of (stepEdits, [this] (const StepEdit& edit)
               { return owner (edit.loc) == edit.loc && c.cell (edit.loc) == edit.expected; });
    }
    return true;
}

void PortraitEditor::mouseDown (const juce::MouseEvent& e)
{
    if (!attached || host.isProjectDialogOpen()) return;
    if (landingBlock >= 0) { landingBlock = -1; repaint(); }
    if (touch && touch->finger == e.source.getIndex()) cancelTouch();
    if (touch && touch->supportsFine())
    {
        if (touch->fineFinger < 0) touch->fineFinger = e.source.getIndex();
        touch->setFine (true);
        repaint();
        return;
    }
    c.poll();
    reconcile();
    const auto t = targetAt (e.position);
    if (t != lastDialTap) lastDialTap = {};
    if (t.action == Action::audition && !host.jamTarget)
    {
        host.triggerPad (track, CellDefaults::velocity, e.eventTime);
        return;
    }
    if (t.action == Action::pad)
    {
        // Pads fire on touch-down, independently for every finger.
        host.triggerPad (t.index, fixed ? CellDefaults::velocity : t.value, e.eventTime);
        flashes[static_cast<size_t> (t.index)] = now() + 120;
        if (!touch && !host.jamTarget && !c.editing())
            touch = Touch { t, e.position, e.source.getIndex(), c.source(), epoch, now(), {}, {} };
        repaint();
        return;
    }
    if (t.action == Action::none || touch || c.editing()) return;
    // Close the loop on the same edge as a pad hit, even if the finger stays down.
    if (host.jamTarget && (t.action == Action::jam || t.action == Action::transport))
    {
        host.toggleJam();
        repaint();
        return;
    }
    if (host.jamTarget && t.action != Action::tab) return;
    const Location loc = t.action == Action::step ? Location { t.index / Constants::maxSteps, t.index % Constants::maxSteps }
                                                 : Location { track, inspected };
    const auto cell = loc.valid() ? c.cell (loc) : Cell {};
    if (t.action == Action::sound || t.action == Action::synth) repaint();
    touch = Touch { t, e.position, e.source.getIndex(), c.source(), epoch, now(), cell, cell };
    stepEdits.clear();
    if (t.action == Action::parameter || t.action == Action::beat || t.action == Action::glide || t.action == Action::preset)
        for (auto target : selectedSteps)
            stepEdits.push_back ({ target, c.cell (target), c.cell (target) });
    touch->last = t.value;
    if (t.action == Action::sound || t.action == Action::synth)
    {
        touch->lastY = 0;
        touch->dialStart = touch->dialValue = dialValue (t);
    }
    if (t.action == Action::tempoStep || t.action == Action::tempoSlide)
    {
        c.begin ("Change tempo");
        touch->editing = true;
        if (t.action == Action::tempoStep)
        {
            touch->repeatAt = now() + 400;
            changeTempo (t.value + t.index);
        }
        else
        {
            const auto rail = t.stepBounds;
            const float thumb = rail.getX() + rail.getWidth() * static_cast<float> (t.value - t.minimum) / static_cast<float> (t.maximum - t.minimum);
            if (std::abs (e.position.x - thumb) <= 11) touch->position.x = thumb;
            mouseDrag (e);
        }
        return;
    }
    if (rackOpen && (t.action == Action::rackMute || t.action == Action::rackSolo))
    {
        const auto mix = c.trackMix();
        const bool solo = t.action == Action::rackSolo;
        const auto notes = noteTracks();
        const bool active = t.index < 0 ? (solo ? (mix.solo & notes) == notes : p.melodic.muted)
                                        : (solo ? mix.solo : mix.muted)[static_cast<size_t> (t.index)];
        sweep = Sweep { mix, p.melodic.enabled, p.melodic.muted, !active, Constants::maxChannels + 1 };
        c.begin (solo ? "Solo modules" : "Mute modules");
        touch->editing = true;
        sweepTo (e.position.y);
        return;
    }
    if (t.action == Action::preview) scrubTrack = static_cast<float> (track);
    if (t.action == Action::block)
    {
        songAtPress = p.song;
        songPointer = e.position;
        nextSongScroll = 0;
    }
    if (t.action == Action::step)
    {
        touch->last = cellValue (cell, Layer::velocity, c.isControllerTrack (loc.channel));
        touch->rowStart = overview ? overviewStart : loc.step - loc.step % 4;
        touch->rowCount = std::min (overview ? overviewColumns() : 4, length() - touch->rowStart);
        for (int i = 0; i < touch->rowCount; ++i)
            touch->rowCells[static_cast<size_t> (i)] = c.cell ({ loc.channel, touch->rowStart + i });
    }
}

void PortraitEditor::drawSteps (float x)
{
    if (!touch->editing)
    {
        c.begin (touch->initial.enabled ? "Erase steps" : "Draw steps");
        touch->editing = true;
        if (!current()) return cancelTouch();
    }

    // Use the original row even if the finger drifts. Cover skipped columns on fast swipes.
    const auto& t = touch->target;
    const int channel = t.index / Constants::maxSteps;
    const int first = t.index % Constants::maxSteps - touch->rowStart;
    const int offset = static_cast<int> (std::floor ((x - t.stepBounds.getX()) / t.stepBounds.getWidth()));
    const int end = juce::jlimit (0, touch->rowCount - 1, first + offset);
    const int direction = end < first ? -1 : 1;
    bool changed = false;
    for (int i = first; i != end + direction; i += direction)
    {
        const auto column = static_cast<size_t> (i);
        if (touch->visited.test (column)) continue;
        touch->visited.set (column);
        const Location loc { channel, touch->rowStart + i };
        auto cell = touch->rowCells[column];
        // Preserve externally recorded hits, covered spans and existing step settings.
        if (cell.enabled != touch->initial.enabled || c.cell (loc) != cell || owner (loc) != loc) continue;
        cell.enabled = !touch->initial.enabled;
        if (cell.enabled && !c.canFitSpan (loc, cell.span)) continue;
        c.editCell (loc, cell);
        if (i == first) touch->expected = cell;
        changed = true;
    }
    if (!changed) return;
    c.flush();
    if (!current()) return cancelTouch();
    repaint();
}

void PortraitEditor::sweepTo (float y)
{
    const auto t = touch->target;
    const auto box = t.stepBounds;
    const int row = std::clamp (static_cast<int> (std::floor ((y - box.getY()) / box.getHeight())),
                                -Constants::maxChannels, Constants::maxChannels);
    if (row == sweep->lastRow) return;
    sweep->lastRow = row;
    const bool solo = t.action == Action::rackSolo;
    auto mix = sweep->mix;
    auto synth = p.melodic;
    synth.enabled = sweep->enabled;
    synth.muted = sweep->muted;
    // Rebuild the range from the press snapshot so reversing restores each row.
    for (int i = 0; ; i += row < 0 ? -1 : 1)
    {
        const auto hit = targetAt (box.getCentre().translated (0, static_cast<float> (i) * box.getHeight()));
        if (hit.action != t.action) break;
        if (hit.index >= 0)
            (solo ? mix.solo : mix.muted).set (static_cast<size_t> (hit.index), sweep->turnOn);
        else
        {
            const auto notes = noteTracks();
            if (solo && sweep->turnOn)
            {
                synth.enabled = true;
                synth.muted = false;
                mix.solo |= notes;
            }
            else
            {
                if (!solo) synth.muted = sweep->turnOn;
                if (solo || synth.muted) mix.solo &= ~notes;
            }
        }
        if (i == row) break;
    }
    if (synth != p.melodic) c.command ("melodic", synth.json());
    if (mix != c.trackMix()) c.applyModuleMix (mix);
    repaint();
}

double PortraitEditor::dialValue (Target t) const
{
    if (t.action == Action::synth)
        return p.melodic.patch.precise (synthKeys[static_cast<size_t> (t.index)]);
    const auto& sound = p.channels[static_cast<size_t> (track)].sound;
    return t.index == TrackSound::resonance ? sound.resonancePercent() : sound.precise (t.index, t.value);
}

void PortraitEditor::dragDial (const juce::MouseEvent& e)
{
    auto& gesture = *touch;
    const auto t = gesture.target;
    const bool fine = gesture.fineFinger >= 0 || e.mods.isShiftDown();
    const bool tune = t.action == Action::sound && t.index == TrackSound::tune;
    const bool discrete = t.action == Action::sound && (t.index == TrackSound::sample || t.index == TrackSound::division);
    if (gesture.fine != fine)
    {
        gesture.setFine (fine);
        repaint();
    }
    gesture.lastY = gesture.start.y - e.position.y;
    const double scale = std::clamp (144.0 / std::max (1, t.maximum - t.minimum), 0.5, 20.0);
    const double sensitivity = fine ? (tune ? 0.05 : 0.2) : 1.0;
    const double resolution = fine && !discrete ? 10.0 : 1.0;
    const double change = std::round (gesture.lastY * sensitivity * resolution / scale) / resolution;
    const double value = std::clamp (gesture.dialStart + change, static_cast<double> (t.minimum), static_cast<double> (t.maximum));
    if (juce::approximatelyEqual (value, gesture.dialValue)) return;
    gesture.dialValue = value;
    if (!gesture.editing)
    {
        c.begin ("Adjust sound");
        gesture.editing = true;
        if (!current()) return cancelTouch();
    }
    if (t.action == Action::sound)
        c.command ("channel_sound", { track + 1, t.index, value });
    else
    {
        auto next = p.melodic;
        next.patch.set (synthKeys[static_cast<size_t> (t.index)], value);
        c.command ("melodic", next.json());
    }
    repaint();
}

void PortraitEditor::scrubPreview (float y)
{
    // Relative travel stays consistent across pattern lengths and screen sizes.
    // Integrate from the previous event so hitting an end never adds dead travel.
    constexpr float pointsPerTrack = 30.0f;
    const float travel = y - touch->start.y;
    touch->start.y = y;
    scrubTrack = juce::jlimit (0.0f, static_cast<float> (std::max (0, p.channelCount - 1)),
                              scrubTrack + (host.layout.reverseTracks ? -travel : travel) / pointsPerTrack);
    if (std::abs (scrubTrack - static_cast<float> (track)) >= 0.56f)
    {
        selectTrack (juce::roundToInt (scrubTrack));
        firstTrack = juce::jlimit (0, std::max (0, p.channelCount - slots()), track - slots() / 2);
    }
    previewSlide.position = juce::jlimit (0.0f, static_cast<float> (std::max (0, p.channelCount - previewRows)),
                                          scrubTrack - static_cast<float> (previewRows / 2));
    repaint();
}

void PortraitEditor::mouseDrag (const juce::MouseEvent& e)
{
    if (!touch || touch->finger != e.source.getIndex()) return;
    if (!current()) return cancelTouch();
    if (sweep) return sweepTo (e.position.y);
    const auto target = touch->target;
    if (target.increment != 0) return;
    if (target.action == Action::tempoSlide)
    {
        touch->advance (e);
        touch->position.x = std::clamp (touch->position.x, target.stepBounds.getX(), target.stepBounds.getRight());
        const float fraction = (touch->position.x - target.stepBounds.getX()) / target.stepBounds.getWidth();
        return changeTempo (target.minimum + juce::roundToInt (fraction * static_cast<float> (target.maximum - target.minimum)));
    }
    if (target.action == Action::tempoStep)
    {
        if (targetAt (e.position).index != target.index) touch->repeatAt = 0;
        return;
    }
    const auto delta = e.position - touch->start;
    if (!touch->dragged)
    {
        if (delta.getDistanceFromOrigin() < 7) return;
        lastDialTap = {};
        touch->dragged = true;
        if (touch->target.action == Action::block) liftStarted = now();
        touch->horizontal = std::abs (delta.x) > std::abs (delta.y);
    }
    auto t = touch->target;
    if (t.action == Action::sound || t.action == Action::synth) return dragDial (e);
    if (t.action == Action::preview && !touch->horizontal)
    {
        scrubPreview (e.position.y);
        return;
    }
    if (t.action == Action::block)
    {
        songPointer = e.position;
        repaint();
        return;
    }
    if (t.action == Action::step)
    {
        if (selecting) return;
        if (touch->horizontal) return drawSteps (e.position.x);
        const bool cc = c.isControllerTrack (t.index / Constants::maxSteps);
        t.value = cellValue (touch->initial, Layer::velocity, cc);
        t.minimum = cc ? 0 : 1;
        t.maximum = 127;
    }
    if (t.action == Action::xy)
    {
        const bool starting = !touch->editing;
        if (starting)
        {
            c.begin ("Noise Spectrum");
            touch->editing = true;
        }
        auto next = p.melodic;
        const auto box = t.stepBounds;
        if (starting && (touch->fineFinger >= 0 || e.mods.isShiftDown()))
            touch->position = box.getRelativePoint (static_cast<float> (next.patch.values[MelodicPatch::tilt]) / 100,
                                                    1 - static_cast<float> (next.patch.values[MelodicPatch::focus]) / 100);
        touch->position = box.getConstrainedPoint (touch->advance (e));
        next.patch.set (MelodicPatch::tilt, juce::roundToInt (std::clamp (100.0f * (touch->position.x - box.getX()) / box.getWidth(), 0.0f, 100.0f)));
        next.patch.set (MelodicPatch::focus, juce::roundToInt (std::clamp (100.0f * (box.getBottom() - touch->position.y) / box.getHeight(), 0.0f, 100.0f)));
        c.command ("melodic", next.json());
        repaint();
        return;
    }
    if (t.maximum <= t.minimum) return;
    const auto scale = juce::jlimit (0.5f, 20.0f, 144.0f / static_cast<float> (t.maximum - t.minimum));
    const auto travel = touch->advance (e) - touch->start;
    const float change = t.action == Action::rackLevel && touch->horizontal
        ? 100 * travel.x / std::max (1.0f, t.stepBounds.getWidth() - 20) : -travel.y / scale;
    const int value = juce::jlimit (t.minimum, t.maximum, t.value + juce::roundToInt (change));
    if (value == touch->last) return;
    touch->last = value;
    if (t.action == Action::quantize)
    {
        c.processor.setPatternRecordingQuantizeStrength (value);
        repaint();
        return;
    }
    if (t.action != Action::length && !touch->editing)
    {
        if (t.action == Action::humanize) humanizeControl (t.index).onBegin();
        else if (t.action == Action::swing) c.begin ("Swing", "swing");
        else c.begin ("Adjust " + String (t.action == Action::step || t.action == Action::parameter ? "step" : "sound"));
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
        if (!step)
        {
            if (t.index == 2 && !c.canFitSpans (selectedSteps, value)) return;
            for (auto& edit : stepEdits)
            {
                auto next = edit.initial;
                if (t.index < 2)
                    next = withInspectorOffset (edit.initial, t.index == 0 ? Layer::velocity : Layer::chance, value - t.value, c.isControllerTrack (track));
                if (t.index == 2) next.span = value;
                if (t.index == 3) next.roll = value;
                next.enabled = true;
                edit.expected = next;
                if (edit.loc == loc) touch->expected = next;
                c.editCell (edit.loc, next);
            }
            c.flush();
            return;
        }
        auto next = withInspectorOffset (touch->initial, Layer::velocity, value - t.value, c.isControllerTrack (loc.channel));
        next.enabled = true;
        touch->expected = next;
        c.editCell (loc, next);
        c.flush();
    }
    else if (t.action == Action::rackLevel)
    {
        if (t.index >= 0) c.command ("channel_sound", { t.index + 1, TrackSound::volume, value });
        else
        {
            auto next = p.melodic;
            next.patch.set (MelodicPatch::level, value);
            c.command ("melodic", next.json());
        }
    }
    else if (t.action == Action::sound) c.command ("channel_sound", { track + 1, t.index, value });
    else if (t.action == Action::synth)
    {
        auto next = p.melodic;
        next.patch.set (synthKeys[static_cast<size_t> (t.index)], value);
        c.command ("melodic", next.json());
    }
    else if (t.action == Action::note) c.command ("channel_note", { track + 1, value });
    else if (t.action == Action::humanize) humanizeControl (t.index).onChange (value);
    else if (t.action == Action::swing) c.command ("swing", { value });
}

void PortraitEditor::mouseUp (const juce::MouseEvent& e)
{
    if (touch && touch->fineFinger == e.source.getIndex())
    {
        touch->fineFinger = -1;
        touch->setFine (e.mods.isShiftDown());
        repaint();
        return;
    }
    if (!touch || touch->finger != e.source.getIndex()) return;
    if (!current()) return cancelTouch();
    if (touch->target.action == Action::block)
    {
        c.poll();
        if (!current()) return cancelTouch();
    }
    if (touch->target.action == Action::step && touch->horizontal && !selecting)
    {
        drawSteps (e.position.x);
        if (!touch) return;
    }
    if (sweep)
    {
        sweepTo (e.position.y);
        sweep.reset();
    }
    if (touch->target.action == Action::preview && touch->dragged && !touch->horizontal)
        scrubPreview (e.position.y);
    const auto old = *std::exchange (touch, std::nullopt);
    const auto t = old.target;
    if (old.editing) c.commit();
    else if (old.dragged)
    {
        const float dx = e.position.x - old.start.x;
        const int dir = dx < 0 ? 1 : -1;
        if (t.action == Action::block)
        {
            const int dest = songDestination (e.position);
            if (dest >= 0 && dest != t.index)
            {
                auto song = p.song;
                auto begin = song.blocks.begin();
                if (dest < t.index) std::rotate (begin + dest, begin + t.index, begin + t.index + 1);
                else std::rotate (begin + t.index, begin + t.index + 1, begin + dest + 1);
                c.command ("song", song.json(), "Move song block");
                block = landingBlock = dest;
                songPointer = e.position;
                landingStarted = now();
            }
        }
        else if (t.action == Action::beat)
        {
            const auto to = targetAt (e.position);
            if (to.action == Action::beat && to.index != t.index && (old.initial.cycleMask & (1 << t.index)) != 0)
            {
                const int mask = (old.initial.cycleMask & ~(1 << t.index)) | (1 << to.index);
                c.begin ("Move cycle beat");
                c.setCycle (std::max (old.initial.cycle, to.index + 1), mask, selectedSteps);
                c.commit();
            }
        }
        else if (t.action == Action::length && old.last != t.value && c.source() >= 0)
            c.command ("source_steps", { c.source() + 1, old.last }, "Pattern length");
        else if (old.horizontal && std::abs (dx) > 32)
        {
            if (t.action == Action::track) firstTrack = juce::jlimit (0, std::max (0, p.channelCount - slots()), firstTrack + dir * slots());
            if (t.action == Action::pattern) firstPattern = juce::jlimit (0, Constants::sourceCount - slots(), firstPattern + dir * slots());
            if (t.action == Action::preview) tap ({ Action::page, dir * 16 });
        }
    }
    else if (t.action == Action::pad)
    {
        if (e.getLengthOfMousePress() >= holdMs) hold (t);
    }
    else if (targetAt (e.position) == t)
    {
        if (t.increment != 0)
        {
            const int value = t.value + t.increment;
            if (t.action == Action::length && c.source() >= 0) c.command ("source_steps", { c.source() + 1, value }, "Pattern length");
            else if (t.action == Action::quantize) c.processor.setPatternRecordingQuantizeStrength (value);
            else if (t.action == Action::swing) c.command ("swing", { value }, "Swing");
            else if (t.action == Action::humanize)
            {
                auto& control = humanizeControl (t.index);
                control.onBegin();
                control.onChange (value);
                control.onEnd();
            }
        }
        else if (t.action == Action::sound || t.action == Action::synth || t.action == Action::humanize)
        {
            // Match the entire dial tile so the two taps can land on opposite sides of the ring.
            if (lastDialTap == t && old.started - lastDialTime <= juce::MouseEvent::getDoubleClickTimeout()
                && e.getLengthOfMousePress() < holdMs)
            {
                lastDialTap = {};
                if (t.action == Action::humanize)
                {
                    auto& control = humanizeControl (t.index);
                    control.onBegin();
                    control.onChange (control.resetValue);
                    control.onEnd();
                }
                else
                {
                    const int value = t.action == Action::sound ? SoundDial::resetValue (t.index)
                        : MelodicPatch {}.values[synthKeys[static_cast<size_t> (t.index)]];
                    c.begin ("Reset dial");
                    adjust (t, value);
                    c.commit();
                }
            }
            else
            {
                lastDialTap = t;
                lastDialTime = old.started;
            }
        }
        else if (t.action == Action::preview && e.position.x < t.stepBounds.getX() + 52 && previewRows > 0)
        {
            const float row = (e.position.y - t.stepBounds.getY()) * static_cast<float> (previewRows) / t.stepBounds.getHeight();
            const float offset = host.layout.reverseTracks ? static_cast<float> (previewRows) - row : row;
            selectTrack (static_cast<int> (std::floor (previewSlide.position + offset)));
        }
        else if (t.action == Action::beat && e.getNumberOfClicks() > 1)
        {
            c.begin ("Reset cycle");
            c.setCycle (1, 1, selectedSteps);
            c.commit();
        }
        else if (e.getLengthOfMousePress() < holdMs || !hold (t)) tap (t);
    }
    reconcile();
    repaint();
}

void PortraitEditor::tap (Target t)
{
    if (t.action != Action::pattern) copyPattern = replacePattern = -1;
    auto& prefs = host.samplePreferences();
    auto& processor = c.processor;
    switch (t.action)
    {
        case Action::menu: settings = !settings; break;
        case Action::tab:
            if (!settings && page == Page::grid && t.index == static_cast<int> (Page::grid))
            {
                selecting = false;
                inspected = -1;
            }
            settings = false;
            page = host.jamTarget ? Page::play : static_cast<Page> (t.index);
            if (page == Page::sounds) { rackOpen = true; rackStart = 0; }
            break;
        case Action::undo: c.undo(); break;
        case Action::redo: c.redo(); break;
        case Action::transport:
            if (host.jamTarget) host.toggleJam();
            else if (processor.isStandaloneTransportPlaying() || processor.isStandaloneLaunchPending()) host.stop.onClick();
            else host.play.onClick();
            break;
        case Action::record:
            kitPopup = -1;
            tempoOpen = false;
            if (c.source() >= 0)
            {
                const bool armed = processor.isPatternRecordingEnabled();
                host.record.onClick();
                if (!armed && processor.isPatternRecordingEnabled())
                {
                    settings = false;
                    page = Page::play;
                }
            }
            break;
        case Action::jam: host.toggleJam(); break;
        case Action::fixed: prefs.setValue ("portraitFixed", fixed = !fixed); break;
        case Action::lock: overviewLocked = !overviewLocked; break;
        case Action::linkSettings:
            if (processor.showLinkSettings) processor.showLinkSettings (*this);
            break;
        case Action::quantize: break;
        case Action::project: settings = false; if (host.projectAction) host.projectAction (t.index); break;
        case Action::pattern:
            if (copyPattern == t.index)
            {
                copyPattern = replacePattern = -1;
                break;
            }
            if (copyPattern >= 0)
            {
                if (patternOccupied (p, static_cast<size_t> (t.index)) && replacePattern != t.index)
                {
                    replacePattern = t.index;
                    break;
                }
                c.selectSource (copyPattern, true);
                copyPattern = replacePattern = -1;
            }
            c.selectSource (t.index);
            break;
        case Action::track:
            selectTrack (t.index);
            if (overview) firstStep = overviewStart / 16 * 16;
            overview = false;
            break;
        case Action::preview:
        case Action::overview:
            overview = true;
            rowSlideStarted = 0;
            firstRow = std::max (0, std::min ((t.action == Action::preview ? miniStart : track) - 2, p.channelCount - 8));
            overviewStart = firstStep / overviewColumns() * overviewColumns();
            break;
        case Action::done:
            selecting = false;
            if (overview) firstStep = overviewStart / 16 * 16;
            overview = false;
            inspected = -1;
            break;
        case Action::rowBank:
            previousRow = firstRow;
            firstRow = t.index;
            rowSlideStarted = now();
            break;
        case Action::page:
            if (overview)
            {
                if (length() > overviewColumns()) overviewLocked = true;
                overviewStart = wrap (overviewStart + t.index, ((length() + overviewColumns() - 1) / overviewColumns()) * overviewColumns());
            }
            else
                firstStep = wrap (firstStep + t.index, ((length() + 15) / 16) * 16);
            inspected = -1;
            break;
        case Action::selectSteps: selecting = !selecting; break;
        case Action::glide:
        {
            if (!c.canSlide (track) || selectedSteps.empty()) break;
            const bool enable = std::ranges::any_of (selectedSteps, [this] (Location step) { return !c.stepGlides (step); });
            c.begin ("Glide into note");
            for (auto step : selectedSteps)
            {
                auto cell = c.cellForRhythmEdit (step);
                cell.noteGlide = enable;
                c.editCell (step, cell);
            }
            c.commit();
            break;
        }
        case Action::presets: presetsOpen = !presetsOpen; break;
        case Action::preset:
        {
            const auto& preset = rhythmPresets[static_cast<size_t> (t.index)];
            const int span = preset.span (p.beatsPerStep);
            if (!c.canFitSpans (selectedSteps, span)) break;
            c.begin ("Set rhythm preset");
            for (auto loc : selectedSteps)
            {
                auto cell = c.cellForRhythmEdit (loc);
                cell.span = span;
                cell.roll = preset.split;
                c.editCell (loc, cell);
            }
            c.commit();
            presetsOpen = false;
            break;
        }
        case Action::beat:
        {
            const Location loc { track, inspected };
            auto cell = c.cellForRhythmEdit (loc);
            if (t.index < cell.cycle) cell.cycleMask ^= 1 << t.index;
            cell.cycle = std::max (cell.cycle, t.index + 1);
            cell.cycleMask = normalizeCycleMask (cell.cycleMask, cell.cycle);
            c.begin ("Cycle pattern");
            for (auto target : selectedSteps)
            {
                auto next = c.cellForRhythmEdit (target);
                next.cycle = cell.cycle;
                next.cycleMask = cell.cycleMask;
                c.editCell (target, next);
            }
            c.commit();
            break;
        }
        case Action::step:
        {
            const Location loc { t.index / Constants::maxSteps, t.index % Constants::maxSteps };
            if (!overview && selecting)
            {
                toggleSelection (loc);
                break;
            }
            c.begin ("Toggle step");
            auto cell = c.cell (loc);
            cell.enabled = !cell.enabled;
            c.editCell (loc, cell);
            c.commit();
            break;
        }
        case Action::mute: c.toggleMute (track); break;
        case Action::solo: c.toggleSolo (track); break;
        case Action::rack: rackOpen = !rackOpen; rackStart = 0; break;
        case Action::rackPage: rackStart = t.index; break;
        case Action::rackTrack: selectTrack (t.index); rackOpen = false; break;
        case Action::rackLevel: break;
        case Action::rackMute: c.toggleMute (t.index); break;
        case Action::rackSolo: c.toggleSolo (t.index, true); break;
        case Action::synthPower:
        {
            auto next = p.melodic;
            next.enabled = !next.enabled;
            next.muted = false;
            c.begin ("Toggle synth");
            c.command ("melodic", next.json());
            if (!next.enabled || next.muted)
            {
                auto mix = c.trackMix();
                const auto notes = noteTracks();
                if ((mix.solo & notes).any())
                {
                    mix.solo &= ~notes;
                    c.applyModuleMix (mix);
                }
            }
            c.commit();
            break;
        }
        case Action::synthSolo:
        {
            const auto notes = noteTracks();
            if (notes.none()) break;
            auto mix = c.trackMix();
            const bool remove = mix.solo == notes;
            c.begin ("Solo synth");
            if (remove) mix.solo &= ~notes;
            else
            {
                if (!p.melodic.enabled || p.melodic.muted)
                {
                    auto next = p.melodic;
                    next.enabled = true;
                    next.muted = false;
                    c.command ("melodic", next.json());
                }
                mix.solo = notes;
            }
            c.applyModuleMix (mix);
            c.commit();
            break;
        }
        case Action::transpose:
        {
            auto next = p.melodic;
            const auto key = std::abs (t.index) == 12 ? MelodicPatch::octaveShift : MelodicPatch::semitones;
            next.patch.set (key, next.patch.values[key] + (t.index < 0 ? -1 : 1));
            c.command ("melodic", next.json(), "Transpose synth");
            break;
        }
        case Action::kitMenu: kitPopup = t.index; break;
        case Action::kit: kitPopup = -1; host.chooseKit (t.index); break;
        case Action::sample: if (c.browseSamples) c.browseSamples (track); break;
        case Action::audition: break;
        case Action::scaleMenu:
        {
            juce::PopupMenu menu;
            for (size_t i = 0; i < factoryScales.size(); ++i)
                if (!factoryScales[i].fixed) menu.addItem (static_cast<int> (i) + 1, factoryScales[i].label);
            menu.setLookAndFeel (&getLookAndFeel());
            menu.showMenuAsync (juce::PopupMenu::Options().withParentComponent (this).withDeletionCheck (*this).withStandardItemHeight (44),
                [safe = SafePointer<PortraitEditor> (this), document = epoch] (int id)
                {
                    if (!safe || !safe->attached || id <= 0 || safe->c.editing()
                        || document != safe->c.processor.getUiBridge().getDocumentEpoch()) return;
                    safe->c.poll();
                    const auto& state = safe->p;
                    auto mapping = captureScale (state.channels);
                    const auto& pitches = factoryScales[static_cast<size_t> (id - 1)].pitches;
                    int root = -1;
                    size_t degree = 0;
                    for (int i = 0; i < state.channelCount; ++i)
                    {
                        const auto index = static_cast<size_t> (i);
                        if (state.channels[index].sound.enabled || mapping[index].controller) continue;
                        if (root < 0) root = mapping[index].note;
                        int pitch = root + pitches[degree++];
                        while (pitch > 127) pitch -= 12;
                        mapping[index].note = pitch;
                    }
                    safe->c.command ("scale_mapping", scaleTracksToJson (mapping), "Change scale");
                });
            break;
        }
        case Action::factoryPreset: host.melodicView.stepPreset (t.index); break;
        case Action::xy: break;
        case Action::block: block = t.index; break;
        case Action::scroll:
            firstBlock = juce::jlimit (0, lastSongStart(), firstBlock + t.index);
            block = firstBlock;
            break;
        case Action::append:
        case Action::songPower:
        case Action::earlier:
        case Action::later:
        case Action::duration:
        case Action::remove: editSong (t); break;
        case Action::rate:
            host.rateMenu (divisionChoices, t.stepBounds.toNearestInt());
            break;
        case Action::tempo: tempoOpen = !tempoOpen; host.tempoTaps = {}; break;
        case Action::tempoTap: host.registerTempoTap(); break;
        case Action::tempoStep:
        case Action::tempoSlide: break;
        case Action::humanize:
        case Action::swing:
        case Action::none:
        case Action::pad:
        case Action::length:
        case Action::sound:
        case Action::note:
        case Action::synth:
        case Action::parameter: break;
    }
}
}
