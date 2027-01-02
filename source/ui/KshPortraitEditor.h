#pragma once
#include "KshEditorController.h"
#include "KshChoiceList.h"
#include "KshSoundControls.h"

namespace ksh::ui
{
class NativeEditor;
class ValueControl;

// Standalone phone only. The landscape editor owns the controller, transport,
// Capture session, browsers and undo stack for the lifetime of both presentations.
class PortraitEditor final : public juce::Component, private juce::Timer
{
public:
    explicit PortraitEditor (NativeEditor&);
    ~PortraitEditor() override;
    void activate();
    void deactivate();
    bool active() const { return attached; }
    void resized() override;
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void visibilityChanged() override;

private:
    using Rect = juce::Rectangle<float>;
    using Point = juce::Point<float>;
    using Colour = juce::Colour;
    using String = juce::String;
    enum class Page { play, grid, sounds, song };
    enum class Action
    {
        none, tab, menu, undo, redo, record, transport, tempo, tempoSlide, tempoStep, tempoTap, pattern, track, page,
        step, selectSteps, glide, presets, preset, beat, preview, overview, rowBank, done, parameter, pad, jam, fixed, mute, solo,
        rack, rackPage, rackTrack, rackLevel, rackMute, rackSolo, synthSolo, transpose,
        sample, sound, synth, synthPower, factoryPreset, xy, scaleMenu, audition, note, kit,
        append, block, songPower, earlier, later, duration, remove, scroll,
        project, linkSettings, quantize, length, swing, humanize, rate, lock, kitMenu
    };
    struct Target
    {
        Action action = Action::none;
        int index = 0, value = 0, minimum = 0, maximum = 0;
        Rect stepBounds {};
        int increment = 0;
        bool operator== (const Target&) const = default;
    };
    struct Touch
    {
        Target target;
        Point start;
        int finger, source;
        uint64_t epoch;
        double started;
        Cell initial, expected;
        bool dragged = false, editing = false, horizontal = false;
        int last = 0;
        int fineFinger = -1;
        float lastY = 0;
        double dialStart = 0, dialValue = 0;
        bool fine = false;
        Point previous = start, position = start;

        bool supportsFine() const
        {
            return target.increment == 0 && (target.maximum > target.minimum
                || target.action == Action::xy || target.action == Action::step);
        }

        Point advance (const juce::MouseEvent& e)
        {
            setFine (fineFinger >= 0 || e.mods.isShiftDown());
            position += (e.position - previous) * (fine ? 0.2f : 1.0f);
            previous = e.position;
            return position;
        }

        void setFine (bool active)
        {
            if (fine == active) return;
            fine = active;
            if (target.action != Action::sound && target.action != Action::synth) return;
            // Anchor the new sensitivity at the last primary finger position.
            dialStart = dialValue;
            start.y -= lastY;
            lastY = 0;
        }

        double repeatAt = 0;
        int rowStart = 0, rowCount = 0;
        std::array<Cell, 8> rowCells {};
        std::bitset<8> visited {};
    };
    NativeEditor& host;
    ChoiceList divisionChoices { *this };
    EditorController& c;
    const PlaybackSnapshot& p;
    Page page = Page::grid;
    bool attached = false, settings = false, overview = false, fixed = true, overviewLocked = false;
    int copyPattern = -1, replacePattern = -1;
    int kitPopup = -1;
    bool tempoOpen = false;
    void changeTempo (int);
    void dragDial (const juce::MouseEvent&);
    double dialValue (Target) const;
    struct Sweep
    {
        PerformanceTrackMix mix;
        bool enabled, muted, turnOn;
        int lastRow;
    };
    std::optional<Sweep> sweep;
    void sweepTo (float y);
    bool rackOpen = false;
    int rackStart = 0;
    PerformanceTrackMix::Mask noteTracks() const;
    DecayWaveform decayWave;
    int previewRows = 6;
    int track = 0, firstTrack = 0, firstPattern = 0, firstStep = 0, inspected = -1;
    int overviewColumns() const { return getWidth() >= 426 ? 8 : getWidth() >= 345 ? 6 : 5; }
    int overviewStart = 0, miniStart = 0;
    bool presetsOpen = false, selecting = false;
    std::vector<Location> selectedSteps;
    struct StepEdit { Location loc; Cell initial, expected; };
    std::vector<StepEdit> stepEdits;
    void toggleSelection (Location);
    struct Slide
    {
        float position = 0;
        bool advance (int destination)
        {
            const float delta = static_cast<float> (destination) - position;
            if (juce::approximatelyEqual (delta, 0.0f)) return false;
            position += std::abs (delta) < 0.025f ? delta : 0.58f * delta;
            return true;
        }
    };
    Slide patternsSlide, tracksSlide, previewSlide;
    float scrubTrack = 0;
    void scrubPreview (float y);
    void syncOverviewLoop();
    bool filterActive() const;
    int firstRow = 0, firstBlock = 0, block = 0;
    int previousRow = 0;
    double rowSlideStarted = 0;
    Rect songArea;
    int songRows = 1, lastSongBlock = -1, lastSongStep = -1;
    SongTimeline::Position songPosition() const;
    Song songAtPress;
    Point songPointer;
    double nextSongScroll = 0, liftStarted = 0, landingStarted = 0;
    int landingBlock = -1;
    Rect songGhost (Point) const;
    int songDestination (Point) const;
    int lastSongStart() const { return std::max (0, (p.song.count + 1) / 2 - songRows) * 2; }
    int lastSource = -2, lastStep = -1, lastTempo = 0;
    uint64_t epoch = 0, revision = 0;
    bool flashing = false, lastPlaying = false, lastRecording = false, capturing = false;
    std::array<double, Constants::maxChannels> flashes {};
    std::optional<Touch> touch;
    Target lastDialTap {};
    double lastDialTime = 0;
    void timerCallback() override;
    void reconcile();
    void cancelTouch();
    bool hold (Target);
    bool current() const;
    void tap (Target);
    void adjust (Target, int);
    void drawSteps (float x);
    void selectTrack (int);
    void editSong (Target);
    int length() const;
    int slots() const;
    Location owner (Location) const;
    String name (int) const;
    Colour colour (int) const;
    Target targetAt (Point);
    void render (juce::Graphics*, Point, Target&);
    struct Canvas;
    void grid (Canvas&, Rect);
    Rect sequenceBounds;
    void sequencePreview (Canvas&, Rect, const PerformanceTrackMix&);
    void kitStrip (Canvas&, Rect&);
    void pads (Canvas&, Rect);
    void kitChoices (Canvas&);
    void tempoPopup (Canvas&);
    void rack (Canvas&, Rect);
    void sounds (Canvas&, Rect);
    void song (Canvas&, Rect);
    ValueControl& humanizeControl (int index);
    void options (Canvas&, Rect);
};
}
