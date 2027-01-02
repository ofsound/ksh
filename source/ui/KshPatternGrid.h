#pragma once
#include "KshLayout.h"
#include "KshChoicePanel.h"
#include "KshStyle.h"
#include "KshNoteChooser.h"
#include <melatonin_blur/melatonin_blur.h>
#include <variant>
namespace ksh::ui
{
    class GridViewport;

    class PatternGrid : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
    {
    public:
        explicit PatternGrid (EditorController&);
        ~PatternGrid() override;
        ChoicePanel choicePanel;
        Layout layout;
        std::function<void (int)> channelSettings;
        std::function<void (int)> trackTriggered;
        std::function<void()> layerChanged, onGridPress;
        std::function<void (bool fillEmptySelection)> openStepInspector;
        std::function<void()> revealGridHeader;
        std::function<void (int, juce::Component&)> noteChooserRequested;
        std::function<void (int, juce::Component&)> trackColourRequested;
        std::function<void (int)> scrollTracks;
        std::function<void (Location)> revealKeyboardCell;
        void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
        bool copySelection = false;
        juce::Component* openPresetMenu() const;
        void sync();
        void setTrackOutlinesVisible (bool);
        void setCyclePreviewPressed (bool);
        juce::Rectangle<float> loopHandleBounds (int channel, bool end) const;
        void updatePlayback();
        void refreshAccent();
        void advanceDirection (int channel);
        NoteInput& trackNoteInput (int channel) { return tracks[static_cast<size_t> (channel)].note; }
        juce::TextButton& trackSettingsButton (int channel) { return tracks[static_cast<size_t> (channel)].more; }
        juce::Component* trackTitle (int channel) { return juce::isPositiveAndBelow (channel, static_cast<int> (tracks.size())) ? &tracks[static_cast<size_t> (channel)].label : nullptr; }
        void paint (juce::Graphics&) override;
        void paintOverChildren (juce::Graphics&) override;
        void visibilityChanged() override;
        void focusLost (FocusChangeType) override;
        bool keyPressed (const juce::KeyPress&) override;
        void resized() override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;
        void mouseEnter (const juce::MouseEvent&) override;
        void mouseMove (const juce::MouseEvent&) override;
        void mouseExit (const juce::MouseEvent&) override;
        void modifierKeysChanged (const juce::ModifierKeys&) override;
        void updateModifiers (const juce::ModifierKeys&);
        bool hasModifiers() const { return modifiers != juce::ModifierKeys(); }
        void cancelGesture();
        void finishVelocityDrawing();
        bool drawCanFollow() const { return drag == Drag::velocityDraw && !gesturePointer && !velocityDrawPoint; }
        std::function<void (int)> openTrackPlayback;
        void openSoundDrawing (int channel, int lane);
        void clearMod (int channel, int lane);
        juce::Rectangle<float> modClearBounds() const
        {
            const auto rect = modModeBounds (false);
            return rect.translated (-rect.getWidth() - 10, 0);
        }
        juce::Rectangle<float> modConvertBounds() const
        {
            const auto clear = modClearBounds();
            const float width = layout.compact ? 114.0f : 142.0f;
            return clear.withWidth (width).withX (clear.getX() - width - 8);
        }
        juce::Rectangle<float> modSoloBounds() const;
        juce::Rectangle<float> modModeBounds (bool line) const;
        juce::Rectangle<float> modButtonBounds (int index) const;
        void showSoundLane (int channel, int lane);
        juce::Rectangle<float> velocityDrawingBounds() const;
        bool handleCellPopupMouseDown (const juce::Component* clicked);
        bool hasActiveGesture() const;
        bool adjustingValue() const { return drag == Drag::value || (splitPress && splitPress->scrubbing); }
        Layer displayLayer() const;
        juce::Rectangle<float> cellBounds (Location) const;
        juce::Point<float> hitPosition (Location, int rollIndex = 0) const;
        bool isCopyMode() const;
        bool isSelectMode() const { return controller.shiftDown (modifiers); }
        bool hasNewSelection() const { return (controller.selected & ~displayedSelection).any(); }
        bool selectAllCells();
        void setMuteMode (bool);
        void setMutePaint (bool enabled)
        {
            muteGesture.reset();
            mutePaint = enabled;
            controller.notify();
            repaint();
        }
        bool isMutePaint() const { return mutePaint; }
        bool isMuteMode() const { return muteMode; }
        PerformanceTrackMix moduleMix() const;
        void setModuleMix (const PerformanceTrackMix&);
        static PerformanceTrackMix sweptMix (PerformanceTrackMix, PerformanceTrackMix::Mask range,
                                             int anchor, bool solo, bool extend, bool clear = false);

    private:
        friend class GridViewport;
        EditorController& controller;
        GridViewport* viewport = nullptr;
        bool zoomEditing = false;
        bool muteMode = false, displayedMuteMode = false;
        PerformanceStepMutes performanceMutes;
        enum class LiveControl { mute, solo };
        struct LiveSweep
        {
            juce::MouseInputSource pointer;
            int source, anchor;
            LiveControl control;
            PerformanceTrackMix before;
            bool shift, clear;
        };
        std::optional<LiveSweep> liveSweep;
        void applyLiveSweep (const LiveSweep&, int last);
        void publishMix (int source, const PerformanceTrackMix&);
        struct MuteGesture
        {
            juce::MouseInputSource pointer;
            juce::Point<float> start, end;
            Location anchor;
            int source;
            bool marquee = false;
            std::optional<bool> paintValue {};
        };
        bool mutePaint = false;
        std::optional<MuteGesture> muteGesture;
        bool isMutableStep (Location) const;
        void applyStepMutes (const Selection&, Location startCell, std::optional<bool> paintValue = {});
        void beginMuteGesture (const juce::MouseEvent&);
        void dragMuteGesture (const juce::MouseEvent&);
        void endMuteGesture (const juce::MouseEvent&);
        bool cyclePreviewVisible = false;
        void clearCyclePreview();
        WheelSteps wheelSteps;
        juce::TimedCallback cyclePreviewTimer { [this] { clearCyclePreview(); } };
        static constexpr float selectionGlowExtent = 20.0f;
        // Share the cached, position-independent blur across equal-sized cells.
        melatonin::DropShadow selectionGlow {
            { Palette::text.withAlpha (0.92f), 18 },
            { Palette::text.withAlpha (0.55f), 5 }
        };
        Location cellAt (juce::Point<float>) const;
        Location coveringSpan (Location) const;
        int displayedSpan (Location) const;
        juce::Rectangle<float> cellPaintBounds (Location) const;
        juce::Path makeControllerCurve (int channel) const;
        juce::Rectangle<float> emptyStepBounds (Location) const;
        int playbackPositionForCell (Location) const;
        double displayedSwingDelay (Location, double part = 0.0) const;
        Location keyboardCell;
        bool handleCellKey (Location, const juce::KeyPress&);
        void toggleCell (Location);
        void toggleCellsFromClick (Location, bool wholeSelection);
        Selection selectableCells() const;
        bool dismissSelectionOnClick = false;
        class AccessibleCell : public juce::Button
        {
        public:
            AccessibleCell() : juce::Button ("Cell") { setInterceptsMouseClicks (false, false); }
            std::function<bool (const juce::KeyPress&)> navigate;
            bool keyPressed (const juce::KeyPress& key) override { return navigate && navigate (key); }
            bool keyStateChanged (bool) override { return false; }
            void paintButton (juce::Graphics& g, bool, bool) override
            {
                if (hasKeyboardFocus (false))
                {
                    g.setColour (Palette::text);
                    g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (3), 4, 2);
                }
            }
        };
        std::array<AccessibleCell, Constants::cellsPerPattern> accessibleCells;
        struct Track
        {
            struct DrawButton final : GestureButton
            {
                bool lanePicker = false, hasLocks = false;
                void paintButton (juce::Graphics& g, bool hover, bool down) override
                {
                    if (lanePicker)
                    {
                        const auto colour = findColour (juce::TextButton::textColourOnId);
                        auto bounds = getLocalBounds().toFloat();
                        const bool active = getButtonText().isNotEmpty();
                        if (active)
                        {
                            const auto face = bounds.withSizeKeepingCentre (bounds.getWidth(), std::min (bounds.getHeight(), 44.0f)).reduced (1);
                            g.setColour (colour.withAlpha (hover || down ? 0.32f : 0.16f));
                            g.fillRoundedRectangle (face, 5);
                            bounds = face;
                            if (bounds.getHeight() >= 32)
                                ksh::ui::text (g, getButtonText(), bounds.removeFromBottom (13), 12, colour, true);
                        }
                        const float side = std::min ({ 22.0f, bounds.getHeight() - 6, bounds.getWidth() - 6 });
                        const auto icon = bounds.withSizeKeepingCentre (side, side);
                        const juce::Graphics::ScopedSaveState glyphState (g);
                        g.addTransform (juce::AffineTransform::scale (0.89f, 0.89f, icon.getCentreX(), icon.getCentreY()));
                        const auto a = icon.getRelativePoint (0.08f, 0.78f);
                        const auto b = icon.getRelativePoint (0.52f, 0.22f);
                        const auto c = icon.getRelativePoint (0.92f, 0.58f);
                        g.setColour (down || active || hasLocks ? colour : hover ? Palette::text : Palette::muted);
                        g.drawLine ({ a, b }, 1.8f);
                        g.drawLine ({ b, c }, 1.8f);
                        for (const auto point : { a, b, c })
                            g.fillEllipse (juce::Rectangle<float> (5.5f, 5.5f).withCentre (point));
                        return;
                    }
                    const float size = std::min (18.0f, getHeight() * 0.62f);
                    const auto box = getLocalBounds().toFloat().withSizeKeepingCentre (size, size);
                    juce::Path pencil;
                    pencil.startNewSubPath (1, 17);
                    pencil.lineTo (2, 12);
                    pencil.lineTo (13, 1);
                    pencil.lineTo (17, 5);
                    pencil.lineTo (6, 16);
                    pencil.closeSubPath();
                    pencil.startNewSubPath (10, 4);
                    pencil.lineTo (14, 8);
                    pencil.scaleToFit (box.getX(), box.getY(), size, size, true);
                    g.setColour (down ? Palette::accent : hover ? Palette::text : Palette::muted);
                    g.strokePath (pencil, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                }
            } draw, laneMenu;
            juce::TextButton clear { juce::String::fromUTF8 ("×") };
            TrackPlaybackButton liveMute { "M" }, liveSolo { "S" };
            TrackPlaybackButton direction { "Direction" }, mute { juce::String::fromUTF8 ("⏻") };
            TrackTriggerButton label;
            ClearFlash clearFlash { clear };
            NoteInput note;
            GestureButton more { "..." };
        };
        std::array<Track, Constants::maxChannels> tracks;
        enum class TrackControl { power, direction, settings };
        using TrackControlValue = std::variant<bool, PlaybackMode>;
        struct TrackSwipe
        {
            juce::MouseInputSource pointer;
            int channel, source;
            uint64_t epoch;
            TrackControl control;
            bool extendSolo;
            bool clickPending = true;
            int endTrack = -1;
            std::optional<EditorController::SoloChannels> initialSolo;
            std::array<TrackControlValue, Constants::maxChannels> initialValues {};
            std::optional<PerformanceTrackMix> mouseSolo {};
        };
        std::optional<TrackSwipe> trackSwipe;
        static constexpr int soloHoldMs = 450;
        uint64_t soloPress = 0;
        void beginTrackSwipe (int channel, TrackControl, const juce::MouseEvent&);
        void updateTrackSwipe (const juce::MouseEvent&);
        void endTrackSwipe (const juce::MouseEvent&, const GestureButton&);
        bool trackSwipeMatches (int channel, TrackControl, const juce::MouseEvent&) const;
        bool trackSwipeCurrent (const TrackSwipe&) const;
        void holdTrackSolo();
        TrackControlValue trackControlValue (const TrackSwipe&, int channel) const;
        void setDirection (int channel, PlaybackMode);
        int displayedSource = -2;
        uint64_t displayedEpoch = 0;
        std::optional<EditorController::SplitCycleSelection> displayedSplitCycle;
        enum class Drag { none,
            pending,
            heldSelection,
            paint,
            value,
            marquee,
            move,
            copy,
            loopStart,
            loopEnd,
            soundDraw,
            velocityLine,
            velocityDraw };
        Drag drag = Drag::none;
        std::optional<juce::MouseInputSource> gesturePointer;
        bool touchCopyDrag = false;
        Location anchor, target;
        Location touchStepPreview;
        bool addedTouchStep = false;
        bool revealHeaderOnRelease = false;
        void clearTouchStepPreview();
        void cancelTouchStepPress();
        struct VelocityEdge
        {
            int channel;
            int step;
            int split = 0;
            bool operator== (const VelocityEdge&) const = default;
        };
        std::optional<VelocityEdge> hoverEdge;
        std::optional<VelocityEdge> pendingVelocityEdge, pressedVelocityMarker;
        struct VelocityTap
        {
            VelocityEdge edge;
            Location cell;
            juce::Point<float> position;
            juce::Time time;
            bool touch;
        };
        std::optional<VelocityTap> velocityTap;
        juce::TimedCallback velocityTapTimer { [this] { finishVelocityTap(); } };
        std::optional<juce::Point<float>> velocityDrawPoint;
        bool velocityDrawTouchTap = false;
        bool lineMode = false, modVelocity = false;
        struct LinePress
        {
            ModLine original;
            size_t index;
            juce::Point<float> down;
            bool segment, moved = false;
        };
        std::optional<LinePress> linePress;
        size_t lineChannel() const;
        ModLine currentLine (bool convert = false) const;
        void writeLine (const ModLine&);
        void setLineMode (bool enabled, bool convert = false);
        struct LineHit { size_t node; int x; bool segment; };
        LineHit hitLine (const ModLine&, juce::Point<float>, float tolerance) const;
        juce::MouseCursor drawingCursor() const;
        void pressLine (const juce::MouseEvent&);
        void dragLine (juce::Point<float>);
        juce::Rectangle<float> lineGraph() const;
        void paintModLine (juce::Graphics&, juce::Colour);
        std::array<int, Constants::maxChannels> lockLanes {}; // One-based, zero shows steps.
        bool eraseLocks = false, selectLocks = false, pendingLockDrag = false;
        bool hasMelodicMod (int channel) const;
        std::array<size_t, Constants::maxChannels> tuneScales {};
        void showTuneScales (int);
        uint8_t encodeDrawValue (const TrackSound::Lane&, bool synth, float value) const;
        void showLockMenu (int);
        void paintLocks (juce::Graphics&, int, juce::Rectangle<float>);
        void drawLocks (juce::Point<float>, juce::Rectangle<float>);
        struct PresetPress
        {
            Location location;
            juce::Point<float> position;
            int source;
            uint64_t epoch;
            bool allowEmpty = false;
        };
        std::optional<PresetPress> presetPress;
        std::optional<PresetPress> touchAddAfterDeselect;
        std::optional<PresetPress> inspectorFlick;
        bool isInspectorFlickCandidate (const juce::MouseEvent&, const PresetPress&) const;
        bool finishInspectorFlick (const juce::MouseEvent&);
        double presetHoldDeadline = 0.0;
        juce::TimedCallback presetHoldTimer { [this] { openHeldPreset(); } };
        void cancelPresetHold();
        void openHeldPreset();
        std::optional<PresetPress> cyclePress;
        struct SplitPress
        {
            PresetPress target;
            int index, value;
            bool scrubbing = false;
            bool focused = false;
        };
        std::optional<SplitPress> splitPress;
        bool beginSplitPress (const PresetPress&, int selectionDelay, bool focused = false);
        void setSplitProbability (Location, int, int);
        void dragSplitValue (const juce::MouseEvent&);
        bool canClickCycleStrip (const juce::ModifierKeys&) const;
        bool cycleStripContains (Location, juce::Point<float>) const;
        int splitIndexAt (Location, float x) const;
        class PresetMenu;
        std::unique_ptr<PresetMenu> presetMenu;
        bool canSetPreset (const PresetPress&) const;
        void showCellPresets (PresetPress, bool touch);
        juce::Point<float> hoverPosition;
        double hoverMarkerStarted = 0.0;
        static constexpr float hoverRippleMaxRadius = 11.0f;
        static constexpr float hoverRippleStroke = 2.0f;
        float hoverMarkerScale() const
        {
            const float size = !layout.compact && !layout.usesTouchInspector() ? 1.35f : 1.0f;
            return size / juce::jmax (1.0f, getTransform().mat00);
        }
        juce::TimedCallback hoverMarkerTimer { [this]
        {
            if (hoverEdge)
            {
                const float radius = (hoverRippleMaxRadius + 0.5f * hoverRippleStroke) * hoverMarkerScale() + 1.0f;
                repaint (juce::Rectangle<float> (2.0f * radius, 2.0f * radius).withCentre (hoverMarkerPoint()).getSmallestIntegerContainer());
            }
        } };
        bool pointerInGrid = false;
        bool trackOutlinesVisible = true;
        juce::Point<float> origin, current;
        double velocityAnchorPulseStarted = 0.0;
        juce::TimedCallback velocityAnchorPulseTimer { [this] { updateVelocityAnchorPulse(); } };
        Cell original;
        Layer dragLayer = Layer::velocity;
        std::vector<std::pair<Location, Cell>> originals;
        Selection initialSelection;
        bool selectedAtStart = false, additive = false;
        LoopRange initialLoop;
        struct HandleClick
        {
            int channel;
            Drag side;
            juce::Time time;
        };
        std::optional<HandleClick> lastHandleClick;
        juce::ModifierKeys modifiers;
        std::array<std::array<bool, Constants::maxSteps>, Constants::maxChannels> lastFlash {};
        std::array<Cell, Constants::cellsPerPattern> displayedCells {};
        std::array<int, Constants::maxChannels> displayedCcModes {};
        struct ControllerCurve
        {
            juce::Path path;
            LoopRange loop;
            int mode = 0;
        };
        std::array<ControllerCurve, Constants::maxChannels> controllerCurves;
        double controllerCurveRate = 0.0;
        std::array<juce::Rectangle<float>, Constants::cellsPerPattern> displayedPaintBounds {};
        std::pair<int, int> displayedSwing { -1, -1 };
        Selection displayedSelection;
        std::array<int, Constants::maxChannels> displayedLoopStart {}, displayedLoopLength {};
        std::array<bool, Constants::maxChannels> displayedMutes {};
        int displayedSteps = -1;
        int displayedBeatStride = 4;
        int displayedFirstStep = -1;
        Layer displayedLayer = Layer::velocity;
        bool displayedColors = true, displayedNames = true, displayedGraphicalValues = false;
        int previousStep = 0;
        struct ProbabilityLabel
        {
            juce::GlyphArrangement glyphs;
            float width = 0.0f;
        };
        std::array<ProbabilityLabel, 101> probabilityLabels;
        std::array<ProbabilityLabel, 201> nudgeLabels;
        float probabilityFontSize = 0.0f, probabilityBaseline = 0.0f;
        std::optional<std::pair<Layout, juce::Rectangle<int>>> laidOut;
        bool modLine = false;
        std::array<uint8_t, Constants::maxSteps> initialMod {};
        void drawModLine();
        void paintLineGuide (juce::Graphics&);
        VelocityEdge lineStart { 0, 0 };
        int lineVelocity = 100;
        DragDistance valueDistance;
        int valueStep = 0, valueVelocity = 100;
        float valueX = 0;
        void updateTrackControlColours (int channel);
        void updateSelection();
        int velocityAtY (float) const;
        std::optional<bool> loopHandleAt (juce::Point<float>) const;
        void updateCursor();
        bool velocityEdgeGestureAllowed (const juce::ModifierKeys&) const;
        std::optional<VelocityEdge> velocityHintAt (juce::Point<float>) const;
        juce::Point<float> hoverMarkerPoint() const;
        std::optional<VelocityEdge> velocityEdgeAt (juce::Point<float>, bool touch = false) const;
        float velocityEdgeX (VelocityEdge) const;
        bool isVelocityGutter (VelocityEdge, float x) const;
        std::optional<VelocityEdge> nearestVelocityEdge (int channel, float x, bool start, float distance, bool touch = false) const;
        VelocityEdge velocityLineEnd() const;
        void beginVelocityLine (VelocityEdge);
        void updateVelocityAnchorPulse (bool finished = false);
        void finishVelocityTap();
        void beginVelocityDrawing (int channel);
        void drawVelocity (juce::Point<float>);
        void dragVelocityValues (float x, int step, int velocity);
        void clearHoverMarker();
        void prepareProbabilityLabels (float size);
        void timerCallback() override;
    };

    class GridViewport final : public juce::Component
    {
    public:
        explicit GridViewport (PatternGrid&);
        void setLayout (const Layout&);
        bool canZoom() const;
        bool isZoomed() const { return zoomed; }
        bool hasZoomCanvas() const { return focusCells.any(); }
        bool toggleZoom();
        void resetZoom();
        bool containsCell (Location) const;

    private:
        friend class PatternGrid;
        struct Camera
        {
            float scale = 1.0f;
            juce::Point<float> offset;
        };

        void paint (juce::Graphics&) override;
        void resized() override;
        void visibilityChanged() override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;
        void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
        bool beginPan (const juce::MouseEvent&);
        bool dragPan (const juce::MouseEvent&);
        bool endPan (const juce::MouseEvent&);
        bool scrollPan (const juce::MouseEvent&, const juce::MouseWheelDetails&);
        void panBy (juce::Point<float>);
        void clearPan();
        void layoutCanvas();
        void applyCamera (Camera);
        void animateTo (Camera);
        void advanceAnimation();

        PatternGrid& grid;
        Layout base;
        Selection focusCells;
        int focusSource = -1;
        uint64_t focusEpoch = 0;
        bool zoomed = false, wholePattern = false;
        struct Touch
        {
            int index;
            juce::Point<float> position;
        };
        std::array<std::optional<Touch>, 2> panTouches;
        Selection selectionBeforeTouch;
        bool touchPanning = false;
        std::optional<juce::Point<float>> mousePan;
        Camera normalCamera, zoomCamera, camera, startCamera, endCamera;
        double animationStart = 0.0;
        juce::TimedCallback animation { [this] { advanceAnimation(); } };
    };
}
