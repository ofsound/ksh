#pragma once
#include "KshEditorController.h"

namespace ksh::ui
{
class NativeEditor;

// Standalone phone only. The landscape editor owns the controller, transport,
// Jam session, browsers and undo stack for the lifetime of both presentations.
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
    enum class Page { grid, play, sounds, song };
    enum class Action
    {
        none, tab, menu, undo, redo, record, transport, tempo, pattern, track, bank, page,
        step, preview, overview, rowBank, done, parameter, pad, jam, fixed, mute, solo,
        sample, sound, synth, synthPower, audition, note, kit,
        append, block, songPower, earlier, later, duration, remove, scroll,
        project, metronome, quantize, clickLevel, length, swing, rate, values, follow, velocity
    };
    struct Target
    {
        Action action = Action::none;
        int index = 0, value = 0, minimum = 0, maximum = 0;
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
    };
    NativeEditor& host;
    EditorController& c;
    const PlaybackSnapshot& p;
    Page page = Page::grid;
    bool attached = false, settings = false, overview = false, fixed = true, follow = false, values = false;
    int track = 0, firstTrack = 0, firstPattern = 0, firstStep = 0, inspected = -1;
    int overviewColumns() const { return getWidth() >= 426 ? 8 : getWidth() >= 345 ? 6 : 5; }
    int overviewStart = 0;
    int firstRow = 0, firstBlock = 0, block = 0, velocity = 100;
    int lastSource = -2, lastStep = -1, lastTempo = 0;
    uint64_t epoch = 0, revision = 0;
    bool flashing = false, lastPlaying = false, lastRecording = false, capturing = false;
    std::array<double, Constants::maxChannels> flashes {};
    std::optional<Touch> touch;
    void timerCallback() override;
    void reconcile();
    void cancelTouch();
    void inspect (int);
    bool current() const;
    void tap (Target);
    void adjust (Target, int);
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
    void pads (Canvas&, Rect);
    void sounds (Canvas&, Rect);
    void song (Canvas&, Rect);
    void options (Canvas&, Rect);
};
}
