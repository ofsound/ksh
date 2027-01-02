#pragma once

#include "KshUiBridge.h"
#include "platform/KshIOSProjectLibrary.h"
#include "platform/KshMacProjectFiles.h"
#include "platform/StandaloneMidiOutput.h"
#include "platform/StandaloneSync.h"
#include "RealtimeMailbox.h"
#include "engine/KickSnareHatEngine.h"
#include "engine/KshJam.h"
#include "engine/KshMelodicSynth.h"
#include "engine/KshMidiPlayback.h"
#include "engine/KshPatternRecording.h"

#include <atomic>
#include <bitset>
#include <functional>
#include <juce_audio_processors/juce_audio_processors.h>
#include <mutex>
#include <nlohmann/json.hpp>
#include <readerwriterqueue.h>
#include <span>
#include <string_view>

#if (MSVC)
#include "ipps.h"
#endif

class PluginProcessor : public juce::AudioProcessor,
                        private juce::Timer,
                        private juce::AudioProcessorParameter::Listener
{
public:
    PluginProcessor();
    ~PluginProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;

    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;

    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using juce::AudioProcessor::processBlockBypassed;
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override;

    const juce::String getName() const override;

    bool acceptsMidi() const override;
    bool producesMidi() const override;
    bool isMidiEffect() const override;
    double getTailLengthSeconds() const override;

    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram (int index) override;
    const juce::String getProgramName (int index) override;
    void changeProgramName (int index, const juce::String& newName) override;

    void getStateInformation (juce::MemoryBlock& destData) override;
    void getRecoveryState (juce::MemoryBlock&);
    void setStateInformation (const void* data, int sizeInBytes) override;
    /** Reports whether the project was restored. Imported projects start with unsaved changes. */
    [[nodiscard]] bool loadStateFromData (const void* data, int sizeInBytes, bool imported = false);
    enum class HostStateError { none, unsupportedVersion, invalidData };
    [[nodiscard]] HostStateError hostStateError() const { return rejectedHostStateError.load (std::memory_order_acquire); }
    [[nodiscard]] bool hasUnsupportedProjectVersion() const { return hostStateError() == HostStateError::unsupportedVersion; }
    [[nodiscard]] bool hasRejectedHostState() const { return hostStateError() != HostStateError::none; }
    [[nodiscard]] bool canRestorePreviousProject() const;
    [[nodiscard]] bool restorePreviousProject();

    /** True after an in-app edit since the last load, save, or new project. */
    [[nodiscard]] bool isDocumentModified() const { return documentModified.load (std::memory_order_acquire); }
    void markDocumentClean() { documentModified.store (false, std::memory_order_release); }

    juce::AudioProcessorValueTreeState& getValueTreeState() { return parameters; }
    const juce::AudioProcessorValueTreeState& getValueTreeState() const { return parameters; }

    KshUiBridge& getUiBridge() { return uiBridge; }
    const KshUiBridge& getUiBridge() const { return uiBridge; }

    [[nodiscard]] nlohmann::json enginePersistenceState();
    [[nodiscard]] nlohmann::json enginePreviewState();
    [[nodiscard]] ksh::EngineStateSnapshot engineStateSnapshot();
    [[nodiscard]] ksh::PlaybackSnapshot enginePlaybackSnapshot();
    struct UiState
    {
        ksh::PlaybackSnapshot playback;
        ksh::PerformanceTrackMix trackMix; // Saved mutes and the independent live solo group.
        int refreshSteps = 16;
        uint64_t revision = 0, documentEpoch = 0;
    };
    struct CellEdit
    {
        int source = 0, channel = 0, step = 0;
        ksh::Cell expected, value;
    };
    struct PatternRecordingEdits
    {
        uint64_t session = 0, documentEpoch = 0;
        bool armed = false;
        std::vector<CellEdit> cells;
    };
    /** Message-thread recording changes only, consumed by the editor's undo history. */
    [[nodiscard]] PatternRecordingEdits takePatternRecordingEdits();
    [[nodiscard]] UiState nativeUiState();
    void setTrackSolo (int source, ksh::PerformanceTrackMix::Mask, uint64_t documentEpoch);
    /** nativeUiState() written into existing storage, avoiding a second snapshot copy. */
    void copyNativeUiState (UiState& state);
    [[nodiscard]] bool applyNativeCellEdits (const std::vector<CellEdit>& edits, uint64_t epoch);
    [[nodiscard]] bool dispatchUiEngineCommand (std::string_view selector, const nlohmann::json& args);
    [[nodiscard]] bool applyPersistenceFromUi (const nlohmann::json& state);
    /** Typed project document for undo/redo; applying keeps the current generated choices. */
    [[nodiscard]] ksh::DocumentState editorDocument();
    void copyEditorDocument (ksh::DocumentState&);
    [[nodiscard]] bool applyEditorDocument (const ksh::DocumentState& document);

    /** UI-owned host gesture. Engine-driven parameter writes inside it do not open nested gestures. */
    void beginUiParameterGesture (const juce::String& parameterID);
    void endUiParameterGesture (const juce::String& parameterID);

    /** Low-latency QWERTY / pad trigger: queues MIDI audition without taking the engine lock.
        When pattern recording is armed, also enqueues a cell write with captured timing. */
    bool setTrackSample (int track, uint64_t epoch, const ksh::UserSample&, bool preview);
    void clearSamplePreview();

    // Editor session memory, never part of the audio snapshot or project format.
    struct KitSlot
    {
        int track = -1, module = 0, sample = 0;
        bool user = false;
        bool operator== (const KitSlot&) const = default;
    };
    struct KitSelection
    {
        std::array<KitSlot, ksh::TrackSound::kitSize> slots {};
        int factoryIndex() const;
        bool operator== (const KitSelection&) const = default;
    };
    static KitSelection kitSelection (const std::array<ksh::Channel, ksh::Constants::maxChannels>&, int count);
    void rememberSampleEdit (const ksh::DocumentSettings&, const ksh::DocumentSettings&, uint64_t epoch);
    const KitSelection* rememberedKit (uint64_t epoch) const;
    bool selectKit (int index, uint64_t epoch);
    [[nodiscard]] bool auditionTrackFromUi (int channelZeroBased, int velocity = 100) { return queueTrackAudition (channelZeroBased, velocity); }
    [[nodiscard]] bool triggerTrackFromUi (int channelZeroBased, int velocity = 100, double timestampMs = 0.0);

    /** Latest playing step (1-based, 0 = stopped). Published by the audio thread. */
    int getCurrentStepForUi() const { return currentStepForUi.load (std::memory_order_relaxed); }
    struct PlaybackCursor { int step; float fraction; };
    static_assert (std::atomic<PlaybackCursor>::is_always_lock_free);
    PlaybackCursor getPlaybackCursor() const { return playbackCursor.load (std::memory_order_relaxed); }
    float getStepFractionForUi() const { return getPlaybackCursor().fraction; }
    int getGlobalStepForUi() const { return getPlaybackCursor().step; }
    ksh::LiveDrums liveDrums (const ksh::PlaybackSnapshot&) const;
    /** Drain queued note-hit flashes to the native editor (safe on the message thread). */
    int emitPendingNoteHitsForUi();
    bool hasStandaloneTransport() const;
    ksh::SoundEngine::Activity takeSoundActivity (size_t track) { return soundEngine.takeActivity (track); }
    auto takeMasterPeaks() { return soundEngine.takeActivity (ksh::Constants::maxChannels).peaks; }
    void setMelodicSolo (bool solo) { melodicSolo.store (solo); }
    bool isMelodicSolo() const { return melodicSolo.load(); }
    ksh::soundEffects::FilterScope& filterScopeForUi (size_t track)
    {
        return track == ksh::Constants::maxChannels ? melodicSynth.scope : soundEngine.scopes[track];
    }
    float filterLevelForUi (size_t track) const
    {
        return track == ksh::Constants::maxChannels ? melodicSynth.filterLevel.load (std::memory_order_relaxed)
                                                   : soundEngine.filterLevel (track);
    }
    bool takeMelodicHit() { return melodicSynth.noteHit.exchange (false, std::memory_order_relaxed); }
    void setMelodicKeys (uint32_t mask) { melodicSynth.keyboard.store (mask); }
    int getMasterLevel() const { return soundEngine.getMasterLevel(); }
    void setMasterLevel (int level) { soundEngine.setMasterLevel (level); }
    [[nodiscard]] bool hasSoundOutput() const;
    [[nodiscard]] bool usesStarterKit() const { return wrapperType != wrapperType_Undefined && hasSoundOutput(); }
    // Message-thread services supplied by the standalone wrapper, never used by processBlock.
    std::function<void (juce::Component&)> showStandaloneMidiOutputMenu;
    std::function<juce::PopupMenu (juce::Component&)> standaloneMidiMenuItems;
    std::function<void()> showStandaloneAudioSettings;
    std::function<void (juce::Component&)> showLinkSettings;
    ksh::LinkControls* linkControls = nullptr;
    struct MidiDestination
    {
        juce::String name, identifier;
        bool available, selected;
        bool operator== (const MidiDestination&) const = default;
    };
    std::vector<MidiDestination> midiDestinations;
    std::function<void (const juce::String&)> chooseMidiDestination;
    std::function<void (bool)> changeMidiThru;
    bool hasStandaloneSync() const { return standaloneSync != nullptr; }
    void setStandaloneSync (ksh::StandaloneSync*);
    bool isStandaloneLaunchPending() const { return standaloneLaunchPending.load (std::memory_order_relaxed); }
    std::function<juce::String()> standaloneMidiOutputName;
    // Call only from the standalone holder, off the audio thread.
    void setStandaloneMidiOutput (ksh::StandaloneMidiOutput*);
    void flushStandaloneMidiOutput();
   #if JUCE_IOS
    unsigned audioBlockCount() const { return renderedBlocks.load (std::memory_order_relaxed); }
    bool needsBackgroundAudio() const { return isStandaloneTransportPlaying() || jamSession.load() != 0; }
    void stopForAudioInterruption();
   #endif
    void setStandaloneMidiThru (bool enabled) { standaloneMidiThru.store (enabled, std::memory_order_relaxed); }
    bool isStandaloneMidiThruEnabled() const { return standaloneMidiThru.load (std::memory_order_relaxed); }
    void setStandaloneTransportPlaying (bool shouldPlay, bool shareWithPeers = true);
    bool isStandaloneTransportPlaying() const;
    double getStandaloneTransportPpqForUi() const { return standaloneTransportPpqPosition.load (std::memory_order_relaxed); }
    void setStandaloneTempoBpm (double bpm);
    double getStandaloneTempoBpm();
    void setStandaloneMetronomeEnabled (bool enabled) { standaloneMetronomeEnabled.store (enabled, std::memory_order_relaxed); }
    bool isStandaloneMetronomeEnabled() const { return standaloneMetronomeEnabled.load (std::memory_order_relaxed); }
    enum class MetronomeSound { classic, wood, claves };
    void setMetronomeSound (MetronomeSound sound) { metronomeSound.store (sound, std::memory_order_relaxed); }
    MetronomeSound getMetronomeSound() const { return metronomeSound.load (std::memory_order_relaxed); }
    void setMetronomeVolume (int percent) { metronomeVolume.store (juce::jlimit (0, 100, percent), std::memory_order_relaxed); }
    int getMetronomeVolume() const { return metronomeVolume.load (std::memory_order_relaxed); }
    void setMetronomePitch (int pitch) { metronomePitch.store (juce::jlimit (-1, 1, pitch), std::memory_order_relaxed); }
    int getMetronomePitch() const { return metronomePitch.load (std::memory_order_relaxed); }
    uint32_t getStandaloneMidiActivity() const { return standaloneMidiActivity.load (std::memory_order_relaxed); }

    int getUserUiScalePercent() const noexcept { return projectUiScalePercent.load (std::memory_order_relaxed); }
    int getProjectUiScalePercent() const noexcept
    {
        const int requested = getUserUiScalePercent();
        return requested == 0 ? 100 : requested;
    }
    void setProjectUiScalePercent (int uiScalePercent);
    ksh::PlaybackPageLoop getPlaybackPageLoop() const noexcept { return playbackPageLoop.load (std::memory_order_relaxed); }
    void setPlaybackPageLoop (ksh::PlaybackPageLoop loop) noexcept { playbackPageLoop.store (loop, std::memory_order_relaxed); }
    // Message-thread copy for editor recreation. The audio thread remains the
    // sole consumer of the mailbox and ignores mutes from a replaced document.
    const ksh::PerformanceStepMutes& performanceMutesForEditor() const { return editorPerformanceMutes; }
    void setPerformanceStepMutes (const ksh::PerformanceStepMutes& mutes)
    {
        editorPerformanceMutes = mutes;
        performanceStepMutes.publish (mutes);
    }
    void setPatternRecordingEnabled (bool shouldRecord, int source);
    [[nodiscard]] bool isPatternRecordingEnabled() const;
    void setPatternRecordingQuantized (bool);
    [[nodiscard]] bool isPatternRecordingQuantized() const { return getPatternRecordingQuantizeStrength() == 100; }
    void setPatternRecordingQuantizeStrength (int);
    int getPatternRecordingQuantizeStrength() const { return patternRecordingQuantizeStrength.load (std::memory_order_acquire); }
    void setPatternRecordingOffsetMs (int);
    int getPatternRecordingOffsetMs() const { return patternRecordingOffsetMs.load (std::memory_order_acquire); }
    /** Standalone MIDI driver callbacks: timestamp capture before JUCE's block remapping.
        Producer calls are serialized off the audio thread. Playback still uses JUCE's collector. */
    void setTimestampedStandaloneMidiInput (bool active) { timestampedStandaloneMidiInput.store (active, std::memory_order_release); }
    void captureStandaloneMidiInput (const juce::MidiMessage&);
    bool startJamCapture();
    bool pollJamCapture();
    /** Message-thread view of the captured hits. Consume before polling or editing the take again. */
    [[nodiscard]] std::span<const ksh::JamHit> getJamHitsForUi() const { return jamHits; }
    void cancelJamCapture();
    std::optional<ksh::JamTake> finishJamCapture (double endMs);
    bool applyJamTake (const ksh::JamTake&, int source, uint64_t documentEpoch);
    /** Message-thread beat pulse for the host or standalone transport. */
    [[nodiscard]] std::optional<float> getTransportBeatPulseForUi() const;
    /** Message-thread recording indicator, following the published host/standalone beat. */
    [[nodiscard]] float getRecordingPulseForUi() const;

    void setProjectMetadata (const juce::String& name,
                             const juce::String& description,
                             const juce::String& createdAt,
                             const juce::String& modifiedAt,
                             std::optional<juce::String> author = std::nullopt);
    void resetProject();
    bool newFromTemplate (const juce::MemoryBlock&);
    bool setStarterLayout (bool onPhone, bool compactTablet, bool portrait = false);
    [[nodiscard]] juce::String getProjectName() const;
    [[nodiscard]] juce::String getProjectDescription() const;
    [[nodiscard]] juce::String getProjectAuthor() const;
    [[nodiscard]] juce::String getProjectCreatedAt() const;
    [[nodiscard]] juce::String getProjectModifiedAt() const;
    [[nodiscard]] juce::File getProjectFile() const;
    void setProjectFile (const juce::File&, const juce::String& baseline = {});
    [[nodiscard]] juce::String projectBaselineFor (const juce::File&) const;
    [[nodiscard]] uint64_t editGeneration() const { return documentEdits.load (std::memory_order_acquire); }
   #if JUCE_MAC
    juce::File restoreMacProjectBookmark (const juce::String& bookmark) { return macProjectFiles.restoreBookmark (bookmark); }
   #endif
   #if JUCE_IOS
    std::shared_ptr<ksh::IOSProjectLibrary> getIOSProjectLibrary()
    {
        if (iosProjectLibrary == nullptr)
            iosProjectLibrary = std::make_shared<ksh::IOSProjectLibrary>();
        return iosProjectLibrary;
    }
   #endif

private:
    enum class ProjectLoad { host, project, importedProject, recovery };
    bool loadStateFromDataInternal (const void*, int, ProjectLoad, uint64_t recoveryEpoch = 0);
    nlohmann::json persistenceState (bool includeHostPlayback);
    nlohmann::json persistenceStateLocked (bool includeHostPlayback);
    nlohmann::json documentStateLocked();
    void clearRejectedHostStateLocked();
   #if JUCE_MAC
    ksh::MacProjectFiles macProjectFiles;
   #endif
    ksh::StandaloneMidiOutput* standaloneMidiOutput = nullptr;
    void updateStandaloneMidiThruNotes (juce::MidiBuffer&, bool enabled);
    void applyStandaloneMidiThru (juce::MidiBuffer&);
    void sendStandaloneMidiOutput (const juce::MidiBuffer&, int numSamples, juce::Optional<juce::uint64> presentationTimeNs = {});
    void renderStandaloneMetronome (juce::AudioBuffer<float>&, double ppq, double bpm, bool playing, bool reset, int firstPlaybackSample);
    friend class PluginProcessorTestPeer;
    int starterBankSize = 8;
    std::optional<unsigned long> initialKitVersion;
   #if JUCE_IOS
    std::shared_ptr<ksh::IOSProjectLibrary> iosProjectLibrary;
   #endif
    struct PatternRecordEvent
    {
        uint64_t session = 0;
        int source = 0;
        int channel = 0;
        int step = 0;
        int velocity = 100;
        int nudge = 0;
    };
    struct PatternRecordTransport
    {
        double ppq = 0.0, bpm = 120.0, updatedMs = 0.0;
        bool playing = false;
        ksh::HostLoopRange loop;
        uint64_t documentEpoch = 0, transportGeneration = 0;
        double runStartMs = 0.0;
        bool containsTime (double timestampMs) const;
    };
    struct StandaloneRecordInput
    {
        double timestampMs = 0.0;
        uint64_t session = 0;
        int source = 0, strength = 100, offsetMs = 0, note = 0, velocity = 100;
    };
    struct JamEvent
    {
        ksh::JamHit hit;
        uint64_t session = 0;
    };
    void enqueueJamEvent (moodycamel::ReaderWriterQueue<JamEvent>&, JamEvent);
    void drainJamEvents (uint64_t session);
    void appendJamHit (ksh::JamHit, uint64_t session);
    struct RecordingMonitor
    {
        uint64_t session = 0;
        int source = 0, channel = 0, step = 0;
        double onsetPpq = 0.0;
        uint64_t transportGeneration = 0;
    };
    static BusesProperties createBusesProperties();
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    void initializeDefaultPattern();
    ksh::EngineCallbacks makeEngineCallbacks();
    /** Message-thread half of every audio/host handoff; runs from the timer when work is pending. */
    void runMessageThreadWork();
    void requestMessageThreadWork() { messageThreadWorkPending.store (true, std::memory_order_release); }
    void timerCallback() override;
    void parameterValueChanged (int parameterIndex, float normalizedValue) override;
    void parameterGestureChanged (int, bool) override {}
    void publishPlaybackSnapshot();
    void publishPlaybackSnapshotLocked();
    ksh::PerformanceTrackMix applyTrackSoloLocked (ksh::PlaybackSnapshot&) const;
    ksh::PerformanceTrackMix::Mask trackSolo; // engineStateMutex, never part of a project
    int trackSoloSource = -1;
    void applyPendingMacroParametersLocked();
    void publishPlaybackSnapshotIfChangedLocked();
    void addMacroParameterListeners();
    void removeMacroParameterListeners();
    void acknowledgeHostMacrosLocked();
    uint32_t syncMacroParametersFromEngineLocked();
    void notifyMacroParameterChanges (uint32_t, bool useGestures = true);
    void adoptGeneratedSourcesLocked();
    void markDocumentModified();
    void notifyHostOfStateChangeIfDue();
    void applyPendingHostTempoLocked();
    void flagMidiInputNoteForUi (int note, int velocity);
    /** Reads pattern selections and record hits; returns whether selection notes must be filtered. */
    struct ProcessorPlaybackSnapshot;
    bool consumeMidiInput (const juce::MidiBuffer& midiMessages,
                           const ProcessorPlaybackSnapshot& snapshot,
                           const ksh::PlaybackMacros& macros,
                           double ppqPosition,
                           double bpm,
                           bool isPlaying,
                           ksh::MidiPatternSelectionBlock& selections, ksh::HostLoopRange loop);
    juce::MidiBuffer& reservedMidiOutputBuffer();
    void publishPatternRecordTransportPosition (double callbackTimeMs, double ppqPosition, double bpm, bool isPlaying, ksh::HostLoopRange loop,
                                               juce::Optional<juce::uint64> presentationTimeNs, int firstPlaybackSample);
    void consumeStandaloneRecording (const ksh::PlaybackSnapshot&);
    void applyRecordingMonitors (double ppq, double bpm, ksh::HostLoopRange loop);
    uint32_t drainPendingMidiPatternSelectionsLocked();
    void drainPendingPatternRecordEventsLocked();
    void recordPatternCellLocked (int source, int channel, int step, int velocity, int nudge);
    [[nodiscard]] static bool enqueuePatternRecordEvent (moodycamel::ReaderWriterQueue<PatternRecordEvent>& queue,
                                                         int source, int channel, int step, int velocity, uint64_t session, int nudge = 0);
    [[nodiscard]] bool recordPatternTrackAtCurrentStep (int channel, int velocity);
    [[nodiscard]] bool queueTrackAudition (int channelZeroBased, int velocity, double timestampMs = 0.0);
    [[nodiscard]] std::optional<ksh::PatternRecordingPosition> positionForUiTrigger (int source, int channel, double timestampMs = 0.0, uint64_t* generation = nullptr) const;
    void refreshAuditionCacheFromSnapshot (const ksh::PlaybackSnapshot& snapshot);
    void applyProjectMetadataFromState (const nlohmann::json& state);

    juce::AudioProcessorValueTreeState parameters;
    // The engine reports changes during construction. All callback dependencies
    // must be alive before the engine is initialized.
    KshUiBridge uiBridge;
    std::atomic<bool> suppressEngineCallbacks { false };
    ksh::MidiPlaybackRunner midiPlayback;
    ksh::KickSnareHatEngine engine;
    ksh::SoundEngine soundEngine;
    std::atomic<bool> melodicSolo { false };
    ksh::MelodicSynth melodicSynth;
    static_assert (std::atomic<ksh::PlaybackPageLoop>::is_always_lock_free);
    std::atomic<ksh::PlaybackPageLoop> playbackPageLoop {};

    // Protects message-thread/host-thread engine mutation. The audio thread never takes this lock.
    mutable std::mutex engineStateMutex;
    std::optional<KitSelection> userKit;
    uint64_t userKitEpoch = 0;
    int samplePreviewTrack = -1;
    uint64_t samplePreviewEpoch = 0;
    ksh::UserSample samplePreview;

    // Message thread builds the engine + snapshot; the audio thread only reads the published snapshot.
    struct ProcessorPlaybackSnapshot : ksh::PlaybackSnapshot
    {
        uint64_t documentEpoch = 0;
        std::array<uint64_t, 5> appliedHostMacros {};
        uint64_t hostRateBaseline = 0;
        std::optional<int> restoredHostRate;
    };
    uint32_t hostMutedTracks() const;
    std::optional<int> hostRateOverride (uint64_t baseline, std::optional<int> restoredRate) const;
    ksh::PlaybackMacros playbackMacrosForBlock (const ProcessorPlaybackSnapshot&) const;
    const std::unique_ptr<RealtimeMailbox<ProcessorPlaybackSnapshot>> playbackMailbox =
        std::make_unique<RealtimeMailbox<ProcessorPlaybackSnapshot>>();
    ksh::PerformanceStepMutes editorPerformanceMutes;
    RealtimeMailbox<ksh::PerformanceStepMutes> performanceStepMutes;
    unsigned long lastPublishedSnapshotVersion = 0; // message-thread only
    uint64_t patternSelectionRevision = 0; // engineStateMutex
    uint64_t playbackDocumentEpoch = 1; // audio-thread only

    template <typename Event>
    struct PlaybackUiEvent
    {
        uint64_t documentEpoch;
        Event event;
    };
    // The message thread alone drains these queues, including after host state restore.
    moodycamel::ReaderWriterQueue<PlaybackUiEvent<ksh::NativeHit>> noteHitsForUi { 1024 };
    moodycamel::ReaderWriterQueue<PlaybackUiEvent<ksh::NativeCycleVisit>> cycleVisitsForUi { 1024 };
    // Audio and MIDI driver threads can both publish. Only the latest velocity per pitch is needed each UI frame.
    std::array<std::atomic<int>, 128> midiInputNotesForUi {};
    std::atomic<bool> midiInputNotesPending { false };
    struct PendingPatternSelection
    {
        uint64_t documentEpoch, revision;
        int source;
    };
    moodycamel::ReaderWriterQueue<PendingPatternSelection> pendingMidiPatternSelections { 128 };
    // Each queue has exactly one producer; only the message thread drains them.
    moodycamel::ReaderWriterQueue<PatternRecordEvent> pendingMidiPatternRecordEvents { 256 }; // audio -> message
    moodycamel::ReaderWriterQueue<PatternRecordEvent> pendingUiPatternRecordEvents { 256 }; // message -> message
    // Generated-source choices made by the audio thread, mirrored into the engine for the UI.
    moodycamel::ReaderWriterQueue<ksh::GeneratedSourcesFrame> generatedSourcesForEngine { 16 };
    std::atomic<int> currentStepForUi { 0 };
    std::atomic<PlaybackCursor> playbackCursor {};
    std::atomic<double> pendingHostBpm { 0.0 };
    std::atomic<bool> hostBpmChangePending { false };
    double lastHostTempoApplyMs = 0.0; // message-thread only
    std::atomic<uint32_t> uiGestureParameters { 0 }; // one bit per kMacroParameterIDs entry

    std::atomic<bool> messageThreadWorkPending { false };
    // Each atomic carries a host value and its generation together. Snapshot
    // acknowledgements protect newer document and pattern state from old events.
    std::array<std::atomic<uint64_t>, 5> hostMacroChanges {};
    std::array<uint64_t, 5> appliedHostMacros {}; // engineStateMutex
    std::array<juce::RangedAudioParameter*, 5> macroParameters {};
    juce::AudioParameterChoice* hostPatternParameter = nullptr;
    std::array<juce::AudioParameterBool*, ksh::Constants::maxChannels> hostTrackMuteParameters {};
    uint64_t hostRateBaseline = 0; // engineStateMutex
    std::optional<int> restoredHostRate; // engineStateMutex
    std::atomic<uint64_t> documentEdits { 0 };
    std::atomic<bool> documentModified { false };
    std::string previousProject; // engineStateMutex
    juce::MemoryBlock rejectedHostState; // engineStateMutex
    std::atomic<HostStateError> rejectedHostStateError { HostStateError::none };
    std::atomic<bool> standaloneMidiThru { false };
    std::array<std::bitset<128>, 16> standaloneMidiThruNotes;
    std::bitset<16> standaloneMidiThruSustain;
    bool standaloneMidiThruPlaying = false;
    bool standaloneMidiThruWasEnabled = false;
    std::atomic<bool> hostStateChangePending { false };
    double lastHostStateChangeNotifyMs = 0.0; // message-thread only
    ksh::StandaloneSync* standaloneSync = nullptr;
   #if JUCE_IOS
    std::atomic<unsigned> renderedBlocks { 0 };
   #endif
    std::atomic<bool> standaloneLaunchPending { false };
    std::atomic<int> standaloneTransportPlaying { 0 };
    std::atomic<double> standaloneTransportPpqPosition { 0.0 };
    std::atomic<int> standaloneTransportResetRequested { 0 };
    std::atomic<int> standaloneStopAllNotesRequested { 0 };
    std::atomic<bool> standaloneMetronomeEnabled { false };
    std::atomic<MetronomeSound> metronomeSound { MetronomeSound::classic };
    std::atomic<int> metronomeVolume { 100 }, metronomePitch { 0 };
    std::atomic<uint32_t> standaloneMidiActivity { 0 };
    int metronomeClickSample = 0; // Audio thread only.
    bool metronomeDownbeat = false;
    MetronomeSound clickSound = MetronomeSound::classic;
    int clickPitch = 0;
    std::atomic<int> patternRecordingEnabled { 0 };
    std::atomic<int> patternRecordingQuantizeStrength { 100 };
    std::atomic<int> patternRecordingOffsetMs { 0 };
    std::atomic<uint64_t> patternRecordingSession { 0 };
    std::atomic<uint64_t> recordingMonitorSession { 0 };
    PatternRecordingEdits patternRecordingEdits; // engineStateMutex; bounded by the document's cell count
    std::atomic<int> patternRecordingSource { 0 };
    // Audio producer -> message consumer: coherent PPQ/clock/loop anchor, never mixed fields.
    mutable RealtimeMailbox<PatternRecordTransport> patternRecordTransport;
    std::array<PatternRecordTransport, 256> recordingClockHistory {};
    size_t recordingClockHistoryIndex = 0; // audio-thread only
    uint64_t recordingTransportGeneration = 0;
    double recordingExpectedNextPpq = 0.0;
    double recordingRunStartMs = 0.0;
    bool recordingClockInitialized = false, recordingClockWasPlaying = false;
    double recordingSampleRate = 44100.0; // set in prepareToPlay, read by the audio thread
    std::atomic<bool> timestampedStandaloneMidiInput { false };
    std::mutex standaloneMidiProducerMutex; // MIDI driver producers only; never acquired by audio/UI
    moodycamel::ReaderWriterQueue<StandaloneRecordInput> standaloneRecordInput { 512 };
    // Separate producers keep driver callbacks and the audio thread independent.
    moodycamel::ReaderWriterQueue<JamEvent> jamDriverEvents { ksh::JamTake::maxHits };
    moodycamel::ReaderWriterQueue<JamEvent> jamAudioEvents { ksh::JamTake::maxHits };
    std::atomic<uint64_t> jamSession { 0 }, jamOverflowSession { 0 };
    uint64_t nextJamSession = 0; // message thread
    double jamArmedMs = 0.0;
    std::vector<ksh::JamHit> jamHits;
    moodycamel::ReaderWriterQueue<RecordingMonitor> midiRecordingMonitors { 512 }; // audio -> audio
    moodycamel::ReaderWriterQueue<RecordingMonitor> uiRecordingMonitors { 256 }; // message -> audio
    // Engine-lock-serialized producers -> message consumer, independent of the audio snapshot mailbox.
    mutable RealtimeMailbox<std::array<ksh::PatternRecordingGrid, ksh::Constants::sourceCount>> patternRecordGrids;

    // Message-thread-readable cache of the last published snapshot (for lock-free track triggers).
    std::array<std::atomic<int>, ksh::Constants::maxChannels> auditionChannelNotes {};
    std::atomic<int> auditionChannelCount { ksh::Constants::defaultChannelCount };
    std::atomic<int> auditionDeviceActive { 1 };

    // Output is assembled here and swapped into the host buffer, so the audio thread writes
    // only into storage reserved in prepareToPlay. After a swap a slot holds the host's
    // storage, so slots are told apart by their storage address.
    std::array<juce::MidiBuffer, 2> midiOutputBuffers;
    std::array<const juce::uint8*, 2> reservedMidiStorage {};

    std::atomic<int> projectUiScalePercent { 0 }; // 0 uses the default editor size

    mutable std::mutex projectMetadataMutex;
    juce::String projectName { "Untitled Project" };
    juce::String projectDescription;
    juce::String projectAuthor;
    juce::String projectBaseline;
    juce::File projectFile; // Save destination; standalone settings preserve it, never project/host state.
    juce::String projectCreatedAt;
    juce::String projectModifiedAt;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginProcessor)
};
