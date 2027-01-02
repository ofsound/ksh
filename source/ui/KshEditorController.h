#pragma once
#include "../PluginProcessor.h"
#include <bitset>

namespace ksh::ui
{
    enum class Layer { velocity,
        chance, nudge, roll, cycle };
    inline bool overviewLayer (Layer layer) { return layer == Layer::nudge || layer == Layer::roll || layer == Layer::cycle; }
    inline Layer visibleGridLayer (Layer layer) { return layer == Layer::cycle ? Layer::chance : layer; }
    struct Location
    {
        int channel = -1, step = -1;
        bool valid() const { return channel >= 0 && channel < Constants::maxChannels && step >= 0 && step < Constants::maxSteps; }
        int key() const { return channel * Constants::maxSteps + step; }
        bool operator== (const Location&) const = default;
    };
    using Selection = std::bitset<Constants::cellsPerPattern>;
    inline int wrap (int value, int size) { return ((value % size) + size) % size; }
    inline int jsRound (double value) { return static_cast<int> (std::floor (value + 0.5)); }
    inline int dragOffset (float delta, float sensitivity, float deadZone = 4.0f)
    {
        if (std::abs (delta) <= deadZone)
            return 0;
        return (delta < 0 ? -1 : 1) * jsRound ((std::abs (delta) - deadZone) / sensitivity);
    }
    inline int cellValue (const Cell& c, Layer layer, bool cc = false)
    {
        switch (layer)
        {
            case Layer::chance:
                return c.probability;
            case Layer::nudge: return c.nudge;
            case Layer::roll: return c.roll;
            case Layer::cycle: return c.cycle;
            case Layer::velocity:
                return cc ? c.controllerValue() : c.velocity;
        }
        return c.velocity;
    }
    inline Cell withValue (Cell c, Layer layer, int value, bool cc = false)
    {
        switch (layer)
        {
            case Layer::chance:
                c.probability = juce::jlimit (0, 100, value);
                break;
            case Layer::nudge:
            case Layer::roll:
            case Layer::cycle:
                break; // Inspector overview layers never paint values into the grid.
            case Layer::velocity:
                if (cc)
                    c.ccValue = juce::jlimit (0, 127, value);
                else
                    c.velocity = juce::jlimit (1, 127, value);
                break;
        }
        return c;
    }

    inline int splitValue (const Cell& cell, int part, bool cc)
    {
        return cc ? cell.splitControllerValue (part) : cell.splitVelocity (part);
    }

    inline void setSplitValue (Cell& cell, int part, int value, bool cc)
    {
        if (cc)
            cell.setSplitControllerValue (part, value == cell.controllerValue() ? -1 : value);
        else
            cell.setSplitVelocity (part, value == cell.velocity ? 0 : value);
    }

    inline Cell withInspectorOffset (const Cell& cell, Layer layer, int offset, bool cc)
    {
        auto next = withValue (cell, layer, cellValue (cell, layer, cc) + offset, cc);
        if (cell.roll < 2 || offset == 0)
            return next;

        for (int part = 0; part < cell.roll; ++part)
        {
            const auto index = static_cast<size_t> (part);
            if (layer == Layer::chance)
                next.splitGates[index].setProbability (cell.splitGates[index].probability() + offset);
            else if (layer == Layer::velocity && cc && cell.splitCcValues[index] != 0)
                next.setSplitControllerValue (part, juce::jlimit (0, 127, cell.splitControllerValue (part) + offset));
            else if (layer == Layer::velocity && !cc && cell.splitVelocities[index] != 0)
                next.setSplitVelocity (part, juce::jlimit (1, 127, cell.splitVelocity (part) + offset));
        }
        return next;
    }

    class EditorController
    {
        const std::unique_ptr<PluginProcessor::UiState> uiState = std::make_unique<PluginProcessor::UiState>();

    public:
        explicit EditorController (PluginProcessor&);
        ~EditorController();
        PluginProcessor& processor;
        PluginProcessor::UiState& state;
        Selection selected;
        Layer layer = Layer::velocity;
        std::optional<Layer> inspectorHoverLayer;
        bool drumColors = true, noteNames = true, graphicalCellValues = true;
        bool keyboardModifiersEnabled = true;
        bool selectLatched = false, selectHeld = false, selectUsed = false;
        bool chanceHeld = false, chanceUsed = false;
        bool shiftDown (const juce::ModifierKeys& mods) const { return selectLatched || selectHeld || (keyboardModifiersEnabled && mods.isShiftDown()); }
        bool optionDown (const juce::ModifierKeys& mods) const { return keyboardModifiersEnabled && mods.isAltDown(); }
        bool useHeldSelect()
        {
            if (!selectHeld)
                return false;
            selectUsed = true;
            return true;
        }
        bool useSelectionModifier (const juce::ModifierKeys& mods)
        {
            useHeldSelect();
            return shiftDown (mods);
        }
        void beginSelect()
        {
            selectHeld = true;
            selectUsed = false;
            notify();
        }
        void endSelect (bool held, bool inside)
        {
            if (!selectHeld)
                return;
            if (!held && !selectUsed && inside)
                selectLatched = !selectLatched;
            selectHeld = false;
            notify();
        }
        void cancelSelect()
        {
            selectHeld = selectLatched = selectUsed = false;
            notify();
        }
        int copySource = -1, copyTrackMask = 0;
        std::function<void()> changed;
        std::function<void (int channel, int velocity)> onPlaybackHit;
        static constexpr double sourceFlashDurationMs = 80.0;
        std::array<std::array<double, Constants::maxSteps>, Constants::maxChannels> sourceFlashes {}, generatedFlashes {}, sourceCycleFlashes {};
        std::array<std::array<int, Constants::maxSteps>, Constants::maxChannels> sourceCycleSteps {};
        std::array<std::array<std::array<uint8_t, Constants::maxRoll>, Constants::maxSteps>, Constants::maxChannels> sourceSplitCycleSteps {};
        int playingStep = 0;
        int playingGlobalStep = 0;

        int source() const { return state.playback.staticSource; }
        bool isControllerTrack (int track) const
        {
            return juce::isPositiveAndBelow (track, state.playback.channelCount)
                && state.playback.channels[static_cast<size_t> (track)].controller;
        }
        int splitCount (Location p) const { return cell (p).roll; }
        const Cell& cell (Location p) const;
        LoopRange loop (int channel) const;
        bool canFitSpan (Location, int span) const;
        bool canFitSpans (std::span<const Location>, int span) const;
        std::vector<Location> selection (bool enabledOnly = false) const;
        std::vector<Location> emptySelection() const;
        Cell cellForRhythmEdit (Location) const;
        struct LockSelection
        {
            int channel = -1, lane = -1;
            bool melodic = false;
            std::bitset<Constants::maxSteps> steps;
        };
        LockSelection lockSelection;
        SoundLocks selectedLocks (int step) const;
        std::optional<bool> lockGlideState() const;
        void toggleLockGlide();
        bool glidesToNext (Location) const;
        bool canSlide (int track) const;
        bool stepGlides (Location p) const { return isControllerTrack (p.channel) ? glidesToNext (p) : cell (p).noteGlide; }
        void toggleStepGlide (const std::vector<Location>&, bool cc);
        int kitIndex() const;
        int kitCount() const { return TrackSound::kitCount + (processor.rememberedKit (state.documentEpoch) != nullptr); }
        void chooseKit (int index);
        int patternTrackMask (juce::Range<int> tracks = {}) const;
        void selectSource (int sourceIndex, bool copy = false, juce::Range<int> tracks = {});
        void command (std::string_view, const nlohmann::json&, const juce::String& label = {});
        void begin (const juce::String& label, const juce::String& parameter = {});
        void wheelEdit (juce::Component&, int target, const juce::String& label, const std::function<void()>&);
        void finishWheelEdit();
        void recordUiEdit (const juce::String& label, std::function<void (bool redoing)>);
        std::function<void (int)> browseSamples;
        bool useSample (int track, uint64_t documentEpoch, const UserSample&);
        void commit();
        void cancel();
        bool editing() const { return transaction; }
        void editCell (Location, Cell);
        void editSourceCell (int pattern, Location, Cell);
        void flush();
        bool poll();
        void refresh();
        void undo();
        void redo();
        bool canUndo() const { return !undoEntries.empty() || !recordingEntry.cells.empty(); }
        bool canRedo() const { return !redoEntries.empty(); }
        void clearHistory();
        void deleteSelection();
        void moveSelection (Location anchor, Location target, bool copy);
        void shift (int channel, int delta);
        void clearTrack (int channel);
        void clearPattern();
        bool applyJamTake (const JamTake&, int source, uint64_t documentEpoch);
        void toggleMute (int channel);
        using SoloChannels = std::bitset<Constants::maxChannels>;
        void toggleSolo (int channel, bool extend = false);
        void setSoloChannels (SoloChannels);
        SoloChannels soloedChannels() const;
        bool exitSolo();
        PerformanceTrackMix trackMix() const;
        void applyModuleMix (const PerformanceTrackMix&);
        struct SplitCycleSelection
        {
            Location location;
            int index;
            bool operator== (const SplitCycleSelection&) const = default;
        };
        void selectSplitCycle (Location, int index);
        void clearSplitCycleSelection() { splitCycleSelection.reset(); }
        std::optional<SplitCycleSelection> selectedSplitCycle() const;
        void setCycle (int length, int mask, const std::vector<Location>& cells, bool editAllSplits = false);
        void notify()
        {
            if (splitCycleSelection && !selectedSplitCycle())
                clearSplitCycleSelection();
            if (changed)
                changed();
        }

    private:
        std::optional<SplitCycleSelection> splitCycleSelection;
        int splitCycleSource = -1;
        struct CellChange
        {
            int index = 0; // source * cellsPerPattern + Location::key()
            Cell before, after;
        };
        // Settings are small enough to keep whole; cells keep only what the gesture changed.
        struct MixChange
        {
            int source;
            PerformanceTrackMix before, after;
        };
        std::optional<MixChange> moduleMixChange;
        void restoreSolo (int pattern, const PerformanceTrackMix&);
        struct Entry
        {
            DocumentSettings before, after;
            std::vector<CellChange> cells;
            juce::String label;
            std::function<void (bool redoing)> applyUiEdit;
            std::optional<MixChange> mix {};
        };
        std::vector<Entry> undoEntries, redoEntries;
        Entry recordingEntry;
        uint64_t recordingSession = 0;
        std::vector<PluginProcessor::CellEdit> pending;
        struct GestureDocuments
        {
            DocumentState before, lastOwn, scratch;
        };
        // These snapshots contain every pattern. Keep them off the UI thread stack.
        const std::unique_ptr<GestureDocuments> documents = std::make_unique<GestureDocuments>();
        juce::String gestureLabel, gestureParameter;
        bool transaction = false;
        juce::Component::SafePointer<juce::Component> wheelOwner;
        int wheelTarget = 0, wheelSource = -1;
        bool applyingWheel = false;
        juce::TimedCallback wheelTimer { [this] { finishWheelEdit(); } };
        uint64_t epoch = 0;
        void pushHistory (Entry);
        void applyHistory (const Entry&, bool redoing);
        void applyDocument (const DocumentState&);
        void reloadState();
        void rebaseExternal();
        void finishParameter();
        void collectRecordingEdits();
        void commitRecordingEdits();
    };
}
