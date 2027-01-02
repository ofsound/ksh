#pragma once
#include "KshPatternGrid.h"
#include "KshPatternButton.h"
#include "KshStepPager.h"
#include "KshPreviewPanel.h"
#include "KshProjectDetails.h"
#include "KshProjectBrowser.h"
#include "KshCompactPatternPicker.h"
#include "KshScaleInspector.h"
#include "KshControlPreview.h"
#include "KshSongView.h"
#include "KshSettingsView.h"
#include "KshMelodicView.h"
namespace ksh::ui
{
    class NativeEditor : public juce::Component, private juce::Timer, private juce::ChangeListener,
                         private juce::ScrollBar::Listener, private juce::FocusChangeListener, private juce::KeyListener
    {
    public:
        explicit NativeEditor (PluginProcessor&, std::shared_ptr<juce::PropertiesFile> preferences = {}, bool windowCanGrow = true);
        ~NativeEditor() override;
        EditorController controller;
        juce::PropertiesFile& samplePreferences() { return *uiPreferences; }
        Layout layout;
        juce::Rectangle<int> mainContentBounds() const
        {
            return layout.compactContent (getLocalBounds()).withTrimmedBottom (layout.hasFooter() ? Layout::footerHeight : 0)
                .withTrimmedTop (layout.compact ? Layout::compactHeaderHeight + 2 * layout.compactHeaderTopInset : Layout::headerHeight);
        }
        void setTabletPortraitHeight (int);
        static constexpr int restorePreviousProjectAction = 7;
        std::function<void (int)> projectAction; // new, load, save, previous, next, save as, share, restore
        std::function<void()> preferredSizeChanged, compactPreferenceChanged;
        std::function<void (bool)> zenModeChanged;
        std::function<void (const juce::File&)> projectBrowserDismissed;
        void setZenMode (bool);
       #if JUCE_MAC
        void setTallMode (bool);
        void setWideMode (bool);
       #endif
        void setZenScaleLimit (int);
        juce::String projectTitle() const { return controller.processor.getProjectName(); }
        juce::String projectDescription() const { return controller.processor.getProjectDescription(); }
        void sync();
        void showProjectSaved();
        void returnToPhoneGrid();
        void confirmDiscardingChanges (std::function<void()>);
        void showProjectBrowser (juce::File root, juce::File current, std::optional<ProjectBrowser::Details>,
                                 ProjectBrowser::ListProjects, ProjectBrowser::Submit, std::function<void()> importExternal = {},
                                 bool confirmOpen = false, ProjectBrowser::ReadDetails = {}, juce::File lastFolder = {},
                                 ProjectBrowser::StorageLocations = {});
        bool isProjectBrowserOpen() const { return projectBrowser.isVisible(); }
        bool isRackOpen() const { return moduleView.isVisible(); }
        bool isProjectDialogOpen() const { return isProjectBrowserOpen() || discardChanges.isVisible(); }
        void resetPhoneTrackLayout();
        void setCompactViewport (bool, int width, int height, bool phone = true, float viewportWidth = 0.0f, float viewportScale = 1.0f, bool portrait = false);
        void setCompactVisibleTracks (int);
        void paint (juce::Graphics&) override;
        void paintOverChildren (juce::Graphics&) override;
        void resized() override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;
        bool keyPressed (const juce::KeyPress&) override;
        bool keyStateChanged (bool) override;
        void focusLost (FocusChangeType) override;
        void modifierKeysChanged (const juce::ModifierKeys&) override;

    private:
        friend class PortraitEditor;
        LookAndFeel look;
        FineTouchSurface fineTouch;
        void captureFineTouch (const juce::MouseEvent&);
        std::shared_ptr<juce::PropertiesFile> uiPreferences;
       #if JUCE_MAC
        const bool windowCanGrow;
        bool windowModesAvailable() const
        {
            const auto wrapper = controller.processor.wrapperType;
            return windowCanGrow && !layout.compact
                && (layout.standalone || wrapper == juce::AudioProcessor::wrapperType_AudioUnit
                    || wrapper == juce::AudioProcessor::wrapperType_VST3);
        }
        bool tallModeAvailable() const { return windowModesAvailable(); }
       #endif
        struct Theme
        {
            bool blue;
            Palette::AccentColours colours;
            Palette::BackgroundTone backdrop;
            int textBrightness;
            Palette::TrackColours tracks;
            bool operator== (const Theme&) const = default;
        };
        std::optional<Theme> themeBeforeGesture;
        static Theme currentTheme();
        static void applyTheme (const Theme&, juce::PropertiesFile&);
        void editTheme (const Theme&);
        void finishThemeGesture();
        juce::PopupMenu colorPresetFiles();
        void openColorPreset (const juce::File&);
        void saveColorPreset (ColorSchemeControls&);
        bool cloudColorsAvailable() const;
        ColorSchemeControls colorSchemes;
        uint64_t colorPresetRequest = 0;
        FooterHelp footerHelp { *this };
        juce::TextButton trackOrder { "Reverse tracks" }, cellDisplay { "Show values" };
        juce::TextButton pinCompact { "Always show plugin" };
        juce::TextButton compactPads { "Visible pads" }, compactLink { "Ableton Link" };
        bool visiblePadsOnly = true;
        juce::TextButton gridToggle, moduleToggle, melodicToggle, songToggle, gridMenu { "Grid" }, songMenu { "Song" }, compactMutes { "Mute Mode" };
        const std::array<juce::TextButton*, 4> viewButtons { &gridToggle, &moduleToggle, &melodicToggle, &songToggle };
        void syncViewButtons();
        juce::TextButton moduleButton { "Sound modules" };
        juce::TextButton midiOutput { "MIDI Output" };
        juce::TextButton settings;
        juce::TextButton zoomSelection;
        StepPager stepPager { controller };
        bool fullTabletPlugin = false, followStepPages = false;
        std::optional<std::pair<int, uint64_t>> loopedStepPages;
        bool portraitOwnsPageLoop = false;
        int manualPlaybackPage = -1;
        void setStepPageRange (int firstPage, int pageSpan);
        void toggleStepFollow();
        void toggleStepPageLoop();
        void updateStepFollow();
        std::unique_ptr<juce::Component> trackColourContent;
        std::unique_ptr<juce::CallOutBox> trackColourPopup;
        bool zenMode = false, lastStandalonePlaying = false, lastStandaloneLaunchPending = false;
        uint32_t lastMidiActivity = 0;
        double lastMidiActivityMs = 0.0;
        uint32_t lastRoutingUpdate = 0;
        double flashUntilMs = 0;
        PatternGrid grid;
        GridViewport gridViewport { grid };
        SongView songView { controller, layout, grid.choicePanel };
        struct TrackScrollLookAndFeel final : juce::LookAndFeel_V4
        {
            int artworkInset = 0, artworkWidth = Layout::trackScrollWidth, modGap = 0;
            void drawScrollbar (juce::Graphics&, juce::ScrollBar&, int, int, int, int, bool, int, int, bool, bool) override;
            int getMinimumScrollbarThumbSize (juce::ScrollBar&) override;
        } trackScrollLook;
        ModuleView moduleView { controller, grid, trackScrollLook };
        juce::Slider* headerMaster = nullptr;
        ControlPreview controlPreview { controller, moduleView };
        MelodicView melodicView { controller, *uiPreferences };
        juce::TextButton melodicButton { "Melodic" };
        bool toggleGridZoom();
        void syncGridZoomButton();

        ValueSlider trackZoom { juce::Slider::IncDecButtons, juce::Slider::TextBoxLeft };
        struct TrackScrollBar final : juce::ScrollBar, juce::SettableTooltipClient
        {
            explicit TrackScrollBar (NativeEditor& owner) : juce::ScrollBar (true), editor (owner) {}
            void mouseDown (const juce::MouseEvent&) override;
            NativeEditor& editor;
        } trackScroll { *this };
        int preferredCompactZoom = Layout::defaultVisibleTracks;
        int firstTrackBeforeTallMode = 0;
       #if JUCE_MAC
        std::pair<int, int> stepRangeBeforeWideMode {};
       #endif
        void scrollBarMoved (juce::ScrollBar*, double) override;
        void scrollGridTracks (int);
        void layoutTrackScroll();
        void setCompactGridZen (bool);
        juce::Label layerHint;
        PreviewPanel preview;
        GeneratorInspector randomPanel;
        std::array<PatternButton, 16> patterns;
        std::optional<int> touchCopyDestination;
        static constexpr int patternGlowExtent = 20;
        melatonin::DropShadow patternGlow { { Palette::accent.withAlpha (0.8f), 18 }, { Palette::accent.withAlpha (0.55f), 5 } };
        std::array<juce::TextButton, 6> projectButtons;
        void showFooterNotice (juce::String message);
        juce::String footerNotice;
        double noticeStart = 0;
        juce::TimedCallback noticeTimer { [this] { noticeTimer.stopTimer(); footerHelp.setAlpha (1.0f); repaint(); } };
        juce::Component recordingStrip;
        std::array<TrackTriggerButton, Constants::maxChannels> recordingPads;
        juce::TextButton kits { "Kits" };
        SoundDial padKit;
        SoundPanel::SampleButton previousKit { "-" }, nextKit { "+" };
        juce::TextButton padsUp, padsDown;
        void chooseKit (int index);
        PadVelocitySwitch padVelocityMode;
        void syncRecordingPads();
        void layoutRecordingPads();
        void triggerPad (int channel, int velocity = CellDefaults::velocity, std::optional<juce::Time> touchTime = std::nullopt);
        std::optional<std::pair<juce::Time, double>> lastPadTouch;
        ProjectHeader projectHeader;
        ProjectBrowser projectBrowser;
        NoteChooser noteChooser;
        bool noteChooserEditing = false;
        uint64_t noteChooserEpoch = 0;
        int noteChooserChannel = -1;
        uint64_t scaleRangeEpoch = 0;
        void setScaleRange (juce::Range<int>);
        Channel noteChooserOriginal;
        void showNoteChooser (int, juce::Component&);
        bool showingPhoneNoteChooser() const { return layout.phoneTrackControls && noteChooser.isVisible(); }
        void syncNoteChooserGrid();
        bool showingSoundControls() const;
        void syncSoundInspector();
        void syncNoteChooserControls();
        ScaleInspector scaleInspector { controller };
        DiscardChanges discardChanges;
        uint64_t discardEpoch = 0;
        GestureButton selectMode { "Select" }, chanceLayer { "Chance" };
        juce::TextButton stop { "Stop" };
        juce::TextButton generate, jamButton, showPads, muteModeButton, showSwing;
        TrackTriggerButton finishJamButton, footerJamPad;
        class JamInputRoll : public juce::Component
        {
        public:
            explicit JamInputRoll (const NativeEditor&);
            void paint (juce::Graphics&) override;
            bool hitTest (int, int) override;
            void updateFlashes();
            void visibilityChanged() override;
        private:
            const NativeEditor& editor;
            struct Flash
            {
                int track, velocity;
                double startedMs;
                juce::Rectangle<float> artwork;
                float strength = 0.0f;
            };
            std::vector<Flash> flashes;
            size_t consumedHits = 0;
            std::array<int, 128> pitchPreviewTracks;
            int nextPitchTrack = 0;
            void resetFlashes();
            int previewTrackForPitch (int pitch);
            juce::Rectangle<float> artworkForHit (int track, float progress) const;
        } jamInputRoll { *this };
        struct JamTarget { int source; uint64_t epoch; bool padsOpen; double armedAtMs; };
        std::optional<JamTarget> jamTarget;
        enum class JamPlayback { stopped, starting, playing };
        JamPlayback jamPlayback = JamPlayback::stopped;
        std::optional<int> heldJamStopKey;
        juce::Component::SafePointer<juce::Component> jamKeyComponent;
        bool restoreJamTextInput = false;
        void parentHierarchyChanged() override;
        void globalFocusChanged (juce::Component*) override;
        bool keyPressed (const juce::KeyPress&, juce::Component*) override;
        bool keyStateChanged (bool, juce::Component*) override;
        bool handleJamStopKey (const juce::KeyPress&);
        void toggleJam();
        void cancelJam();
        void syncJamButton();
        SettingsButton metronome;
        std::array<juce::TextButton, 5> railSides;
        std::array<juce::TextButton, 2> railCounts;
        juce::Label muteLabel;
        juce::TextButton muteLasso { "Lasso" }, mutePaint { "Paint" };
        juce::TextButton mutePattern { "M" }, velocityLayer { "Velocity" }, clear { juce::String::fromUTF8 ("×") }, record { juce::String::fromUTF8 ("●") }, left { juce::String::fromUTF8 ("◀") }, right { juce::String::fromUTF8 ("▶") }, undoButton { juce::String::fromUTF8 ("↶") }, redoButton { juce::String::fromUTF8 ("↷") }, rate, play { "Play" }, dc { "Channel colors" };
        ChoiceList rateList { rate };
        ValueControl swing, subdivision, velocityHumanize, timingHumanize, steps, scale;
        std::bitset<8> heldPads;
        bool heldRecordShortcut = false;
        bool heldZoomShortcut = false;
        int previousScale = 100;
        std::optional<std::pair<Layout, juce::Rectangle<int>>> laidOut;
        bool syncing = false;
        enum class Panel { none, project, pattern, feel, view, help, midi, channel, generate };
        Panel panel = Panel::none;
        juce::Component midiMenuContents;
        juce::Viewport midiMenuViewport;
        juce::OwnedArray<juce::Component> midiMenuItems;
        std::vector<std::tuple<juce::String, bool, bool, bool>> midiMenuState;
        std::vector<std::function<void()>> midiMenuActions;
        uint32_t lastMidiPageUpdate = 0;
        void refreshCompactMidiMenu();
        void layoutCompactMidiMenu();
        Panel lastSettingsPanel = Panel::pattern;
        bool confirmPatternClear = false;
        int clearSource = -1;
        uint64_t clearEpoch = 0;
        CompactPatternPicker patternPicker { controller };
        int selectedChannel = 0;
        GestureButton controls { "Settings" };
        juce::TextButton compactPattern, closePanel { "Done" }, deselect { "Done" }, duplicate { "Copy" };
        SettingsButton page;
        juce::TextButton compactAccent, compactClear { "Clear pattern" };
        ClearFlash patternClearFlash { clear };
        juce::TextButton recordOptions { "Recording timing" };
        GestureButton tempoButton;
        juce::TextButton metronomeOptions { "Metronome sound..." };
        struct TempoScrub
        {
            juce::MouseInputSource pointer;
            int start, requested;
            bool dragging = false;
            DragDistance distance {};
        };
        std::optional<TempoScrub> tempoScrub;
        ValueSlider tempoFader { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };
        juce::TextEditor tempoInput;
        juce::TextButton tempoDown { juce::String::fromUTF8 ("−") }, tempoUp { "+" };
        juce::TextButton tapTempo { "Tap" };
        class ControlOverlay : public juce::Component
        {
        public:
            std::function<void()> dismiss;
            juce::Rectangle<int> card, triggerBounds;
            juce::Path outline;
            void paint (juce::Graphics&) override;
            bool hitTest (int x, int y) override { return !triggerBounds.contains (x, y); }
            void mouseDown (const juce::MouseEvent&) override;
        private:
            melatonin::DropShadow panelGlow { juce::Colours::transparentBlack, 10, {}, 1 };
        } tempoOverlay, gridLengthOverlay, stepPagerOverlay;
        void setStepPagerOpen (bool);
        void layoutStepPagerPopup();
        bool tempoOpen = false;
        juce::TextButton gridLengthButton, gridLengthDown { juce::String::fromUTF8 ("−") }, gridLengthUp { "+" };
        ValueSlider gridLengthSlider { juce::Slider::LinearHorizontal, juce::Slider::TextBoxAbove };
        int gridLengthSource = -1;
        uint64_t gridLengthEpoch = 0;
        void setGridLengthOpen (bool);
        void layoutGridLengthPopup();
        std::optional<double> optionTapStarted, shiftTapStarted;
        bool lastOptionDown = false, lastShiftDown = false;
        PluginProcessor::HostStateError warnedHostStateError = PluginProcessor::HostStateError::none;
        static constexpr int minimumTempoBpm = 20, maximumTempoBpm = 300;
        struct TempoTaps
        {
            std::optional<double> lastMs;
            std::array<double, 4> intervals {};
            size_t count = 0, next = 0;
        } tempoTaps;
        void setTempoOpen (bool);
        void layoutTempoPopup();
        void syncTempo();
        void finishTempoScrub();
        void registerTempoTap();
        AccentWordmark phoneAboutWordmark;
        std::array<juce::TextButton, 5> panelTabs;
        juce::TextButton trackPlayback { "Loop / Play" };
        ValueControl loopStart, loopLength;
        NoteInput channelNote;
        juce::TextButton channelDirection { "Forward" }, channelSolo { "Solo" }, channelClear { "Clear Track" };
        ClearFlash channelClearFlash { channelClear };
        class ChannelOverlay : public juce::Component
        {
        public:
            std::function<void()> dismiss;
            juce::Rectangle<int> card;
            juce::RectangleList<int> trackOpeners;
            juce::Rectangle<int> playModeLabel;
            bool hitTest (int x, int y) override { return !trackOpeners.containsPoint ({ x, y }); }
            void mouseDown (const juce::MouseEvent& event) override;
            void paint (juce::Graphics&) override;
        } channelOverlay;
        bool showingPhoneChannelSettings() const
        {
            return layout.phoneTrackControls && panel == Panel::channel && !isProjectDialogOpen();
        }
        bool showingCompactPadPreview() const;
        bool showingRecordingPads() const;
        juce::Rectangle<int> compactPadPreviewBounds() const;
        void paintCompactPadPreview (juce::Graphics&) const;
        void paintPhoneMenu (juce::Graphics&) const;
        bool phonePatternPanel() const;
        bool phoneMenuContains (juce::Point<int>) const;
        void layoutPhoneMenu (std::vector<juce::Component*>&);
        void resizedCompact();
        void setupCompactControls();
        void showPanel (Panel);
        void syncChannel();
        bool noteChooserMatches (bool allowSoundChanges = false) const;
        void syncMidiOutput();
        void cancelCompactGestures();
        void timerCallback() override;
        void changeListenerCallback (juce::ChangeBroadcaster*) override;
        void updateLayerHeading();
        void updatePatternButtons();
        void configureValue (ValueControl&, const juce::String&, int, int, const std::string&);
        void rateMenu (ChoiceList&, juce::Rectangle<int> face = {});
        struct DivisionInput final : juce::Component
        {
            DivisionInput();
            void open (juce::Component&, const juce::String&, std::function<void (std::string)>);
            void paint (juce::Graphics&) override;
            void mouseDown (const juce::MouseEvent&) override;
            void close();
            juce::TextEditor field;
            juce::TextButton apply { "Apply" }, cancel { "Cancel" };
            juce::Rectangle<int> panel;
            std::function<void (std::string)> accept;
        } divisionInput;
        SettingsView settingsView;
        void setupSettingsView();
        void syncSettingsView();
        void showSettingsView (bool);
        void swingMenu();
        void updateSwingScale();
        void recordingMenu();
        void addRecordingSettings (juce::PopupMenu&);
        void metronomeMenu (juce::Component&);
        void dragPattern (int source);
        static const std::array<juce::String, 8> rateNames;
        static int rateControlWidth();
        void showDesktopRandomizer (bool visible);
        bool textFocused() const;
    };
}
