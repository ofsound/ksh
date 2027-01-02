#include "helpers/test_helpers.h"
#include <PluginProcessor.h>

#include <KshUiBridge.h>
#include <ui/KshEditorController.h>
#include "../standalone/StandaloneMidiRouting.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <thread>

class PluginProcessorTestPeer
{
public:
    static void setRecordingClock (PluginProcessor& processor, double ppq, double timestampMs,
                                   ksh::HostLoopRange loop = {}, bool playing = true)
    {
        PluginProcessor::PatternRecordTransport anchor { ppq, 120.0, timestampMs, playing, loop, processor.getUiBridge().getDocumentEpoch() };
        processor.recordingClockHistory[processor.recordingClockHistoryIndex++ % processor.recordingClockHistory.size()] = anchor;
        processor.patternRecordTransport.publish (anchor);
    }
    static auto uiPositionAt (const PluginProcessor& processor, int source, int channel, double timestampMs)
    {
        return processor.positionForUiTrigger (source, channel, timestampMs);
    }
    static void queueRecordingMonitor (PluginProcessor& processor, double onsetPpq)
    {
        [[maybe_unused]] const bool queued = processor.uiRecordingMonitors.try_enqueue ({
            processor.recordingMonitorSession.load(), 0, 0, 1, onsetPpq, processor.recordingTransportGeneration });
    }
    static bool messageThreadWorkPending (const PluginProcessor& processor) { return processor.messageThreadWorkPending.load(); }
    static void tick (PluginProcessor& processor) { processor.timerCallback(); }
    static bool hostTempoPending (const PluginProcessor& processor) { return processor.hostBpmChangePending.load(); }
    static std::array<size_t, 2> pendingRecordCounts (const PluginProcessor& processor)
    {
        return { processor.pendingMidiPatternRecordEvents.size_approx(), processor.pendingUiPatternRecordEvents.size_approx() };
    }
    static uint64_t recordingSession (const PluginProcessor& processor) { return processor.patternRecordingSession.load(); }
    static std::array<size_t, 2> pendingFeedbackCounts (const PluginProcessor& processor)
    {
        return { processor.noteHitsForUi.size_approx(), processor.cycleVisitsForUi.size_approx() };
    }
    static bool usesReservedMidiStorage (const PluginProcessor& processor, const juce::MidiBuffer& midi)
    {
        return std::ranges::find (processor.reservedMidiStorage, midi.data.begin()) != processor.reservedMidiStorage.end();
    }
    static double jamFirstHitTime (const PluginProcessor& processor) { return processor.jamHits.front().timestampMs; }
    static bool enqueueLateRecord (PluginProcessor& processor, uint64_t session)
    {
        return PluginProcessor::enqueuePatternRecordEvent (processor.pendingMidiPatternRecordEvents, 0, 0, 7, 99, session);
    }
};

TEST_CASE ("Capture infers one to four bars of a free performance", "[plugin][jam]")
{
    const int bars = GENERATE (1, 2, 3, 4);
    constexpr double start = 1000.0, quarter = 480.0;
    std::vector<ksh::JamHit> hits;
    for (int beat = 0; beat < 4 * bars; ++beat)
    {
        hits.push_back ({ start + beat * quarter, beat % 2, 102 });
        hits.push_back ({ start + (beat + 0.5) * quarter + 8.0, 2, 70 });
    }
    const auto take = ksh::transcribeJam (hits, start + 4 * bars * quarter, 120.0, 0, 0);
    REQUIRE (take);
    CHECK (take->bpm == Catch::Approx (125.0));
    CHECK (take->steps == 16 * bars);
    CHECK (take->droppedHits == 0);
    CHECK (take->pattern[0][0].enabled);
    CHECK (take->pattern[1][4].velocity == 102);
    CHECK (take->pattern[2][2].velocity == 70);
    CHECK (take->pattern[2][2].nudge == 7);
}

TEST_CASE ("Capture reads steady single-track taps as quarter notes", "[plugin][jam]")
{
    const int bars = GENERATE (1, 2, 3, 4);
    constexpr double start = 1000.0, quarter = 750.0;
    std::vector<ksh::JamHit> hits;
    for (int beat = 0; beat < 4 * bars; ++beat)
        hits.push_back ({ start + beat * quarter + (beat % 2) * 11.0, 2, 40 + beat });
    const double end = start + 4 * bars * quarter;
    const auto take = ksh::transcribeJam (hits, end, 145.0, 0, 0);
    REQUIRE (take);
    CHECK (take->bpm == Catch::Approx (80.0));
    CHECK (take->steps == 16 * bars);
    CHECK (take->droppedHits == 0);
    for (int beat = 0; beat < 4 * bars; ++beat)
        CHECK (take->pattern[2][static_cast<size_t> (beat * 4)].velocity == 40 + beat);
    CHECK_FALSE (ksh::transcribeJam ({}, end, 120.0, 0, 0));
    const auto sparse = ksh::transcribeJam ({ hits.front() }, start + 2000.0, 120.0, 0, 0);
    REQUIRE (sparse);
    CHECK (sparse->steps == 16);
    CHECK (sparse->pattern[2][0].enabled);
}

TEST_CASE ("Capture prefers two or four bars when a three-bar grid also fits", "[plugin][jam]")
{
    const int bars = GENERATE (2, 4);
    const double bpm = bars == 2 ? 85.0 : 160.0;
    const double quarter = 60000.0 / bpm;
    constexpr double start = 1000.0;
    std::vector<ksh::JamHit> hits;
    for (int beat = 0; beat < 4 * bars; ++beat)
        hits.push_back ({ start + beat * quarter, beat % 2, 100 });

    const auto take = ksh::transcribeJam (hits, start + 4 * bars * quarter, 120.0, 0, 0, 100);
    REQUIRE (take);
    CHECK (take->bpm == Catch::Approx (bpm));
    REQUIRE (take->steps == 16 * bars);
    CHECK (take->droppedHits == 0);
    for (int beat = 0; beat < 4 * bars; ++beat)
        CHECK (take->pattern[static_cast<size_t> (beat % 2)][static_cast<size_t> (beat * 4)].enabled);
}

TEST_CASE ("Capture transcribes fast hits as a roll with individual velocities", "[plugin][jam]")
{
    const auto take = ksh::transcribeJam ({ { 1000.0, 0, 100 }, { 1000.0 + 125.0 / 3.0, 0, 78 },
                                          { 1000.0 + 250.0 / 3.0, 0, 108 }, { 1500.0, 1, 80 } },
                                        3000.0, 120.0, 0, 0);
    REQUIRE (take);
    CHECK (take->bpm == Catch::Approx (120.0));
    const auto& roll = take->pattern[0][0];
    CHECK (roll.roll == 3);
    CHECK (roll.nudge == 0);
    CHECK (roll.splitVelocity (0) == 100);
    CHECK (roll.splitVelocity (1) == 78);
    CHECK (roll.splitVelocity (2) == 108);
}

TEST_CASE ("Capture uses the recording quantization strength for timing offsets", "[plugin][jam]")
{
    const int strength = GENERATE (0, 50, 100);
    const auto take = ksh::transcribeJam ({ { 1000.0, 0, 100 }, { 1515.0, 2, 77 }, { 2000.0, 0, 82 } },
                                         3000.0, 120.0, 0, 0, strength);
    REQUIRE (take);
    CHECK (take->bpm == Catch::Approx (120.0));
    CHECK_FALSE (take->swing);
    CHECK (take->pattern[2][4].velocity == 77);
    CHECK (take->pattern[2][4].nudge == 12 * (100 - strength) / 100);
}

TEST_CASE ("Capture never infers a double-length swing target", "[plugin][jam]")
{
    std::vector<ksh::JamHit> hits;
    for (int i = 0; i < 8; ++i)
        hits.push_back ({ 1000.0 + i * 250.0 + (i % 2 ? 37.5 : 0.0), 0, 95 });
    const auto take = ksh::transcribeJam (hits, 3000.0, 120.0, 0, 0);
    REQUIRE (take);
    CHECK ((!take->swing || take->swing->subdivision == 0));
}

TEST_CASE ("Capture captures pad and MIDI hits while stopped and replaces one pattern with undo", "[plugin][jam]")
{
    const int playedSwing = GENERATE (0, 60, 100);
    const bool swung = playedSwing > 0;
    const int expectedSwing = swung ? 20 : 0;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Standalone);
    PluginProcessor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    REQUIRE (processor.dispatchUiEngineCommand ("static_source", { 2 }));
    REQUIRE (processor.dispatchUiEngineCommand ("source_rate", { 2, "8n" }));
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 4, 1, 77 }));
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 2, 1, 8, 1, 96 }));
    processor.setStandaloneTempoBpm (105.0);
    processor.setStandaloneTransportPlaying (true);
    processor.setPatternRecordingEnabled (true, 1);
    processor.setPatternRecordingQuantizeStrength (100);
    processor.setTimestampedStandaloneMidiInput (true);
    processor.prepareToPlay (48000.0, 128);

    auto controller = std::make_unique<ksh::ui::EditorController> (processor);
    const auto before = std::make_unique<ksh::DocumentState> (processor.editorDocument());
    const auto epoch = processor.getUiBridge().getDocumentEpoch();
    REQUIRE (processor.startJamCapture());
    CHECK_FALSE (processor.isStandaloneTransportPlaying());
    CHECK_FALSE (processor.isPatternRecordingEnabled());
    CHECK_FALSE (processor.pollJamCapture());
    processor.setStandaloneTransportPlaying (true);
    CHECK_FALSE (processor.isStandaloneTransportPlaying());
    REQUIRE (processor.triggerTrackFromUi (0, 113));
    const double t = PluginProcessorTestPeer::jamFirstHitTime (processor);
    const auto channels = processor.engineStateSnapshot().channels;
    const auto hit = [&] (int track, double time, int velocity)
    {
        auto midi = juce::MidiMessage::noteOn (1, channels[static_cast<size_t> (track)].note, static_cast<juce::uint8> (velocity));
        midi.setTimeStamp ((t + time) / 1000.0);
        processor.captureStandaloneMidiInput (midi);
    };
    for (int beat : { 1, 2, 3 })
        hit (2, beat * 500.0 + (swung ? 125.0 + 62.5 * playedSwing / 100.0 : 12.5), 60 + beat);
    if (swung)
        hit (1, 1000.0, 88);
    hit (2, 2005.0, 90);
    REQUIRE (processor.pollJamCapture());
    const auto take = processor.finishJamCapture (t + 2000.0);
    REQUIRE (take);
    if (swung)
    {
        REQUIRE (take->swing);
        CHECK (take->swing->amount == expectedSwing);
        CHECK (take->swing->subdivision == 0);
    }
    else
        CHECK_FALSE (take->swing);
    REQUIRE (controller->applyJamTake (*take, 1, epoch));
    CHECK (processor.getStandaloneTempoBpm() == Catch::Approx (120.0).margin (1.0));
    CHECK (controller->state.playback.sourceSettings[1].rate == "16n");
    CHECK (controller->cell ({ 0, 0 }).velocity == 113);
    CHECK_FALSE (controller->cell ({ 0, 7 }).enabled);
    CHECK (controller->cell ({ 2, swung ? 5 : 4 }).velocity == 61);
    CHECK (controller->cell ({ 2, swung ? 5 : 4 }).nudge == 0);
    CHECK (controller->cell ({ 2, swung ? 13 : 12 }).velocity == 63);
    CHECK (controller->state.playback.swing == expectedSwing);
    CHECK (controller->state.playback.sources[0][0][3] == before->sources[0][0][3]);
    REQUIRE (controller->canUndo());
    controller->undo();
    CHECK (controller->state.playback.swing == 0);
    CHECK (processor.getStandaloneTempoBpm() == Catch::Approx (105.0));
    CHECK (controller->state.playback.sourceSettings[1].rate == "8n");
    CHECK (controller->cell ({ 0, 7 }) == before->sources[1][0][7]);
    CHECK_FALSE (controller->canUndo());
    controller->redo();
    CHECK (controller->state.playback.swing == expectedSwing);
    CHECK (controller->cell ({ 0, 0 }).velocity == 113);
    CHECK (processor.getStandaloneTempoBpm() == Catch::Approx (120.0).margin (1.0));
}

TEST_CASE ("Capture captures and plays back a polyphonic phrase across all sixteen pitch tracks", "[plugin][jam]")
{
    const bool timestamped = GENERATE (false, true);
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Standalone);
    PluginProcessor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    for (int track = 1; track <= 8; ++track)
        REQUIRE (processor.dispatchUiEngineCommand ("channel_cc", { track, 0, 1, 1 }));
    REQUIRE (processor.dispatchUiEngineCommand ("channels", { 4 }));
    REQUIRE (processor.dispatchUiEngineCommand ("channel_note", { 2, 69 }));
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 2, 2, 3, 1, 77 }));
    processor.setTimestampedStandaloneMidiInput (timestamped);
    processor.setPatternRecordingQuantizeStrength (100);
    constexpr int sampleRate = 48000;
    constexpr int blockSize = sampleRate * 2;
    processor.prepareToPlay (sampleRate, blockSize);
    REQUIRE (processor.startJamCapture());

    constexpr std::array pitches { 0, 12, 24, 36, 52, 55, 57, 59, 60, 62, 65, 69, 72, 76, 84, 127 };
    const double start = juce::Time::getMillisecondCounterHiRes() + 1.0;
    juce::AudioBuffer<float> audio (2, blockSize);
    juce::MidiBuffer midi;
    const auto deliver = [&] (juce::MidiMessage message, int sample)
    {
        if (timestamped)
        {
            message.setTimeStamp ((start + sample * 1000.0 / sampleRate) / 1000.0);
            processor.captureStandaloneMidiInput (message);
        }
        else
            midi.addEvent (message, sample);
    };
    for (size_t index = 0; index < pitches.size(); ++index)
    {
        const int sample = static_cast<int> (index / 4) * sampleRate / 2;
        deliver (juce::MidiMessage::noteOn (1, pitches[index], static_cast<juce::uint8> (72 + index)), sample);
        deliver (juce::MidiMessage::noteOff (1, pitches[index]), sample + sampleRate / 8);
    }
    deliver (juce::MidiMessage::noteOn (1, 99, static_cast<juce::uint8> (0)), sampleRate);
    if (!timestamped)
        processor.processBlock (audio, midi);
    REQUIRE (processor.pollJamCapture());
    REQUIRE (processor.getJamHitsForUi().size() == pitches.size());
    const auto take = processor.finishJamCapture (PluginProcessorTestPeer::jamFirstHitTime (processor) + 2000.0);
    REQUIRE (take);
    REQUIRE (take->steps == 16);
    CHECK (take->droppedHits == 0);
    CHECK (take->droppedPitches == 0);
    CHECK (take->requiredTracks() == 16);
    CHECK (take->pitches[1] == 69);

    auto controller = std::make_unique<ksh::ui::EditorController> (processor);
    REQUIRE (controller->applyJamTake (*take, 0, processor.getUiBridge().getDocumentEpoch()));
    const auto& playback = controller->state.playback;
    CHECK (playback.channelCount == 16);
    CHECK (playback.sources[1][1][2].velocity == 77);
    for (size_t index = 0; index < pitches.size(); ++index)
    {
        const auto channel = std::ranges::find (playback.channels, pitches[index], &ksh::Channel::note);
        REQUIRE (channel != playback.channels.end());
        const int track = static_cast<int> (channel - playback.channels.begin());
        const auto cell = controller->cell ({ track, static_cast<int> (index / 4) * 4 });
        CHECK (cell.enabled);
        CHECK (cell.velocity == static_cast<int> (72 + index));
    }

    processor.setStandaloneTransportPlaying (true);
    midi.clear();
    processor.processBlock (audio, midi);
    std::vector<int> played;
    for (const auto event : midi)
        if (const auto message = event.getMessage(); message.isNoteOn())
            played.push_back (message.getNoteNumber());
    std::ranges::sort (played);
    CHECK (std::ranges::equal (played, pitches));
    controller->undo();
    CHECK (playback.channelCount == 4);
    CHECK (playback.channels[1].note == 69);
    CHECK_FALSE (controller->cell ({ 0, 0 }).enabled);
    controller->redo();
    CHECK (playback.channelCount == 16);
    CHECK (playback.channels[1].note == 69);
}

TEST_CASE ("Capture keeps recurring pitches and then the stronger beat attack at capacity", "[plugin][jam]")
{
    constexpr double start = 1000.0;
    std::vector<ksh::JamHit> hits { { start, -1, 40, 41 }, { start, -1, 105, 42 }, { start + 125.0, -1, 120, 43 } };
    for (int pitch = 60; pitch < 75; ++pitch)
        for (int beat = 0; beat < 4; ++beat)
            hits.push_back ({ start + beat * 500.0, -1, 60, pitch });
    const auto take = ksh::transcribeJam (hits, start + 2000.0, 120.0, 0, 0, 100);
    REQUIRE (take);
    CHECK (take->droppedPitches == 2);
    CHECK (take->droppedHits == 2);
    CHECK (take->requiredTracks() == 16);
    for (int pitch = 60; pitch < 75; ++pitch)
        CHECK (std::ranges::find (take->pitches, pitch) != take->pitches.end());
    CHECK (std::ranges::find (take->pitches, 42) != take->pitches.end());
}

TEST_CASE ("Capture assigns unfamiliar pitches to spare note tracks before repitching other parts", "[plugin][jam]")
{
    ksh::JamTracks layout;
    layout[0] = { 40, 2, false };
    layout[1] = { 42, 0, true };
    layout[2] = { 44, 1, false };
    layout[3] = { 46, 1, false };
    const auto take = ksh::transcribeJam ({ { 1000.0, -1, 110, 62 }, { 1000.0, -1, 74, 46 }, { 1500.0, 0, 90 } },
                                         3000.0, 120.0, 0, 0, 100, layout);
    REQUIRE (take);
    CHECK (take->droppedHits == 0);
    CHECK (take->pitches[0] == -1);
    CHECK (take->pattern[0][4].velocity == 90);
    CHECK (take->pitches[1] == -1);
    CHECK (take->pitches[2] == -1);
    CHECK (take->pitches[3] == 46);
    CHECK (take->pitches[4] == 62);
}

namespace
{
class FixedPlayHead final : public juce::AudioPlayHead
{
public:
    FixedPlayHead()
    {
        position.setBpm (120.0);
        position.setPpqPosition (0.0);
        position.setIsPlaying (true);
    }

    juce::Optional<PositionInfo> getPosition() const override
    {
        return position;
    }

    void setPpqPosition (double ppqPosition)
    {
        position.setPpqPosition (ppqPosition);
    }

    void setBpm (double bpm)
    {
        position.setBpm (bpm);
    }

    void setTimeSignature (int numerator, int denominator)
    {
        position.setTimeSignature (TimeSignature { numerator, denominator });
    }

private:
    PositionInfo position;
};

int countNoteOns (const juce::MidiBuffer& midi)
{
    int count = 0;

    for (const auto metadata : midi)
    {
        if (metadata.getMessage().isNoteOn())
            ++count;
    }

    return count;
}

bool containsNoteOn (const juce::MidiBuffer& midi, int pitch)
{
    for (const auto metadata : midi)
    {
        const auto& message = metadata.getMessage();

        if (message.isNoteOn() && message.getNoteNumber() == pitch)
            return true;
    }

    return false;
}

bool containsNoteOnWithVelocity (const juce::MidiBuffer& midi, int pitch, int velocity)
{
    for (const auto metadata : midi)
    {
        const auto& message = metadata.getMessage();

        if (message.isNoteOn() && message.getNoteNumber() == pitch && message.getVelocity() == velocity)
            return true;
    }

    return false;
}

bool containsNoteOff (const juce::MidiBuffer& midi, int pitch)
{
    for (const auto metadata : midi)
    {
        const auto& message = metadata.getMessage();

        if (message.isNoteOff() && message.getNoteNumber() == pitch)
            return true;
    }

    return false;
}
} // namespace

TEST_CASE ("audio note hits reach the UI through the message-thread timer", "[plugin][bridge][realtime]")
{
    PluginProcessor plugin;
    FixedPlayHead playHead;
    plugin.setPlayHead (&playHead);
    plugin.prepareToPlay (48000.0, 512);
    REQUIRE (plugin.dispatchUiEngineCommand ("cell", { 1, 1, 1, 1, 100, 100, 1 }));
    PluginProcessorTestPeer::tick (plugin);
    int hits = 0;
    plugin.getUiBridge().onNoteHit = [&] (const ksh::NativeHit&) { ++hits; };
    juce::AudioBuffer<float> buffer (2, 512);
    juce::MidiBuffer midi;
    plugin.processBlock (buffer, midi);
    REQUIRE (containsNoteOn (midi, 36));
    REQUIRE (PluginProcessorTestPeer::messageThreadWorkPending (plugin));
    REQUIRE (hits == 0);
    PluginProcessorTestPeer::tick (plugin);
    REQUIRE (hits == 1);
    REQUIRE (plugin.emitPendingNoteHitsForUi() == 0);
    plugin.getUiBridge().onNoteHit = {};
    plugin.setPlayHead (nullptr);
}

TEST_CASE ("Host state restore filters old playback feedback while audio and UI run", "[plugin][bridge][state-restore]")
{
    PluginProcessor plugin;
    FixedPlayHead playHead;
    plugin.setPlayHead (&playHead);
    plugin.prepareToPlay (48000.0, 512);
    REQUIRE (plugin.dispatchUiEngineCommand ("cell", { 1, 1, 1, 1, 90, 100, 1 }));
    juce::MemoryBlock state;
    plugin.getStateInformation (state);

    auto play = [&] (double ppq)
    {
        playHead.setPpqPosition (ppq);
        juce::AudioBuffer<float> buffer (2, 512);
        juce::MidiBuffer midi;
        plugin.processBlock (buffer, midi);
    };
    int hits = 0, visits = 0;
    plugin.getUiBridge().onNoteHit = [&] (const ksh::NativeHit&) { ++hits; };
    plugin.getUiBridge().onCycleVisit = [&] (const ksh::NativeCycleVisit&) { ++visits; };
    play (0.0);
    std::thread firstRestore ([&] { plugin.setStateInformation (state.getData(), static_cast<int> (state.getSize())); });
    firstRestore.join();
    CHECK (PluginProcessorTestPeer::pendingFeedbackCounts (plugin) == std::array<size_t, 2> { 1, 1 });
    CHECK (plugin.emitPendingNoteHitsForUi() == 0);
    CHECK (hits == 0);
    CHECK (visits == 0);
    play (0.0);
    plugin.emitPendingNoteHitsForUi();
    REQUIRE (hits == 1);
    REQUIRE (visits == 1);

    constexpr int repeats = 20;
    const auto epoch = plugin.getUiBridge().getDocumentEpoch();
    juce::WaitableEvent audioStart, hostStart, audioDone, hostDone;
    std::thread audio ([&]
    {
        for (int i = 1; i <= repeats; ++i)
        {
            audioStart.wait();
            play (i * 512.0 / 24000.0);
            audioDone.signal();
        }
    });
    std::thread host ([&]
    {
        for (int i = 0; i < repeats; ++i)
        {
            hostStart.wait();
            plugin.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
            hostDone.signal();
        }
    });
    for (int i = 0; i < repeats; ++i)
    {
        audioStart.signal();
        hostStart.signal();
        PluginProcessorTestPeer::tick (plugin);
        audioDone.wait();
        hostDone.wait();
    }
    audio.join();
    host.join();
    CHECK (plugin.getUiBridge().getDocumentEpoch() == epoch + repeats);
    plugin.emitPendingNoteHitsForUi();
    play (0.0);
    CHECK (plugin.emitPendingNoteHitsForUi() == 2);
    plugin.getUiBridge().onNoteHit = {};
    plugin.getUiBridge().onCycleVisit = {};
    plugin.setPlayHead (nullptr);
}

TEST_CASE ("A host parameter callback can read the just-edited plugin state", "[plugin][bridge][state-restore]")
{
    PluginProcessor plugin;
    struct HostListener final : juce::AudioProcessorParameter::Listener
    {
        explicit HostListener (PluginProcessor& owner) : processor (owner) {}

        void parameterValueChanged (int, float) override { processor.getStateInformation (saved); }
        void parameterGestureChanged (int, bool) override {}

        PluginProcessor& processor;
        juce::MemoryBlock saved;
    };
    HostListener host (plugin);
    auto* swing = plugin.getValueTreeState().getParameter ("swing");
    REQUIRE (swing != nullptr);
    swing->addListener (&host);
    const juce::ScopeGuard remove { [&] { swing->removeListener (&host); } };
    REQUIRE (plugin.dispatchUiEngineCommand ("swing", { 57 }));
    REQUIRE (host.saved.getSize() > 0);
    const auto* bytes = static_cast<const char*> (host.saved.getData());
    CHECK (nlohmann::json::parse (std::string_view (bytes, host.saved.getSize()))["swing"] == 57);
}

TEST_CASE ("State restore and New or Open notify the host of changed macros without edit gestures", "[plugin][bridge][state-restore]")
{
    PluginProcessor plugin;
    PluginProcessor modified;
    REQUIRE (modified.dispatchUiEngineCommand ("rate", { "8n" }));
    REQUIRE (modified.dispatchUiEngineCommand ("swing", { 57 }));
    REQUIRE (modified.dispatchUiEngineCommand ("velocity_humanize", { 22 }));
    REQUIRE (modified.dispatchUiEngineCommand ("timing_humanize", { 33 }));
    REQUIRE (modified.dispatchUiEngineCommand ("device_active", { 0 }));
    const auto project = modified.enginePersistenceState().dump();

    struct HostListener final : juce::AudioProcessorParameter::Listener
    {
        void parameterValueChanged (int index, float value) override { changes.emplace_back (index, value); }
        void parameterGestureChanged (int, bool) override { ++gestures; }
        std::vector<std::pair<int, float>> changes;
        int gestures = 0;
    } host;
    std::vector<juce::RangedAudioParameter*> observed;
    const juce::ScopeGuard remove { [&] { for (auto* parameter : observed) parameter->removeListener (&host); } };
    for (const auto* id : { "rate", "swing", "velocity_humanize", "timing_humanize", "device_active" })
    {
        auto* parameter = plugin.getValueTreeState().getParameter (id);
        REQUIRE (parameter != nullptr);
        observed.push_back (parameter);
        parameter->addListener (&host);
    }
    const auto checkChanges = [&host, &observed]
    {
        REQUIRE (host.changes.size() == observed.size());
        for (auto* parameter : observed)
            CHECK (std::ranges::find (host.changes, std::pair { parameter->getParameterIndex(), parameter->getValue() }) != host.changes.end());
        CHECK (host.gestures == 0);
        host.changes.clear();
    };

    SECTION ("Host state restore") { plugin.setStateInformation (project.data(), static_cast<int> (project.size())); }
    SECTION ("Open project") { REQUIRE (plugin.loadStateFromData (project.data(), static_cast<int> (project.size()))); }
    checkChanges();
    plugin.resetProject();
    checkChanges();
    plugin.resetProject();
    CHECK (host.changes.empty());
}

TEST_CASE ("MIDI uses the final edit after a burst while audio processing is suspended", "[plugin][bridge][realtime]")
{
    PluginProcessor plugin;
    FixedPlayHead playHead;
    plugin.setPlayHead (&playHead);
    plugin.prepareToPlay (48000.0, 512);
    REQUIRE (plugin.dispatchUiEngineCommand ("cell", { 1, 1, 1, 1, 100, 100, 1 }));
    juce::AudioBuffer<float> buffer (2, 512);
    juce::MidiBuffer midi;
    plugin.processBlock (buffer, midi);
    REQUIRE (containsNoteOn (midi, 36));
    for (int note = 60; note <= 80; ++note)
        REQUIRE (plugin.dispatchUiEngineCommand ("channel_note", { 1, note }));
    // No further edit or message-thread retry is needed for the latest state.
    plugin.releaseResources();
    midi.clear();
    plugin.processBlock (buffer, midi);
    REQUIRE (containsNoteOn (midi, 80));
    REQUIRE_FALSE (containsNoteOn (midi, 60));
    plugin.setPlayHead (nullptr);
}

TEST_CASE ("Offline automation changes rendered MIDI without message-thread ticks", "[plugin][bridge][offline-automation]")
{
    const auto [id, automatedValue] = GENERATE (std::pair { "rate", 6.0f }, std::pair { "swing", 65.0f },
                                                std::pair { "timing_humanize", 100.0f }, std::pair { "velocity_humanize", 100.0f },
                                                std::pair { "device_active", 0.0f });
    CAPTURE (id);
    using Event = std::tuple<int, bool, int>;
    constexpr int blockSize = 600;
    constexpr int automationStart = 5 * blockSize;
    constexpr int automationEnd = 25 * blockSize;
    const auto bounce = [&] (bool automate, bool tick)
    {
        PluginProcessor processor;
        FixedPlayHead playHead;
        processor.setPlayHead (&playHead);
        processor.setNonRealtime (true);
        for (int step = 1; step <= 16; ++step)
            REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, step, 1, 72 }));
        processor.prepareToPlay (48000.0, blockSize);
        auto* parameter = processor.getValueTreeState().getParameter (id);
        REQUIRE (parameter != nullptr);
        const float initialValue = parameter->getValue();

        juce::AudioBuffer<float> buffer (2, blockSize);
        juce::MidiBuffer midi;
        std::vector<Event> rendered;
        for (int sample = 0; sample < 30000; sample += blockSize)
        {
            if (automate && sample == automationStart)
                parameter->setValueNotifyingHost (parameter->convertTo0to1 (automatedValue));
            if (automate && sample == automationEnd)
                parameter->setValueNotifyingHost (initialValue);
            if (tick)
                PluginProcessorTestPeer::tick (processor);
            playHead.setPpqPosition (sample / 24000.0);
            midi.clear();
            processor.processBlock (buffer, midi);
            for (const auto event : midi)
            {
                const auto message = event.getMessage();
                if (message.isNoteOnOrOff())
                    rendered.emplace_back (sample + event.samplePosition, message.isNoteOn(), message.getVelocity());
            }
        }
        return rendered;
    };

    const auto automated = bounce (true, false);
    CHECK (automated == bounce (true, false));
    CHECK (automated == bounce (true, true));
    CHECK (automated != bounce (false, false));
    if (std::string_view (id) == "device_active")
    {
        CHECK (std::find (automated.begin(), automated.end(), Event { automationStart, false, 0 }) != automated.end());
        CHECK (std::none_of (automated.begin(), automated.end(), [] (const auto& event)
        {
            const auto [sample, on, velocity] = event;
            return on && sample >= automationStart && sample < automationEnd;
        }));
        CHECK (std::any_of (automated.begin(), automated.end(), [] (const auto& event)
        {
            return std::get<1> (event) && std::get<0> (event) >= automationEnd;
        }));
    }
}

TEST_CASE ("Pattern automation plays a last-beat fill and follows host position on seek", "[plugin][bridge][offline-automation]")
{
    PluginProcessor plugin;
    FixedPlayHead playHead;
    plugin.setPlayHead (&playHead);
    plugin.prepareToPlay (48000.0, 6000);
    plugin.setNonRealtime (true);
    REQUIRE (plugin.dispatchUiEngineCommand ("cell", { 1, 1, 12, 1, 88 }));
    REQUIRE (plugin.dispatchUiEngineCommand ("cell", { 1, 1, 13, 1, 88 }));
    REQUIRE (plugin.dispatchUiEngineCommand ("cell", { 2, 1, 13, 1, 99 }));
    REQUIRE (plugin.dispatchUiEngineCommand ("cell", { 2, 1, 14, 1, 101 }));
    REQUIRE (plugin.dispatchUiEngineCommand ("source_rate", { 16, "8n" }));
    REQUIRE (plugin.dispatchUiEngineCommand ("cell", { 16, 1, 3, 1, 115 }));
    REQUIRE (plugin.dispatchUiEngineCommand ("cell", { 16, 1, 6, 1, 116 }));

    auto* pattern = plugin.getValueTreeState().getParameter ("pattern");
    REQUIRE (pattern != nullptr);
    REQUIRE (pattern->isDiscrete());
    CHECK (pattern->getText (pattern->getDefaultValue(), 16) == "Manual");
    CHECK (pattern->getText (pattern->convertTo0to1 (17.0f), 16) == "M");
    juce::AudioBuffer<float> buffer (2, 6000);
    juce::MidiBuffer midi;
    const auto render = [&] (double ppq, int slot)
    {
        pattern->setValueNotifyingHost (pattern->convertTo0to1 (static_cast<float> (slot)));
        playHead.setPpqPosition (ppq);
        midi.clear();
        plugin.processBlock (buffer, midi);
    };

    render (2.75, 0);
    CHECK (containsNoteOnWithVelocity (midi, 36, 88));
    render (3.0, 2);
    CHECK (containsNoteOnWithVelocity (midi, 36, 99));
    CHECK (countNoteOns (midi) == 1);
    render (3.25, 17);
    CHECK (countNoteOns (midi) == 0);
    render (9.0, 16);
    CHECK (containsNoteOnWithVelocity (midi, 36, 115));
    auto* rate = plugin.getValueTreeState().getParameter ("rate");
    REQUIRE (rate != nullptr);
    rate->setValueNotifyingHost (rate->getValueForText ("16n"));
    render (9.25, 16);
    CHECK (containsNoteOnWithVelocity (midi, 36, 116));
    CHECK (plugin.engineStateSnapshot().staticSource == 0);
    plugin.setPlayHead (nullptr);
}

TEST_CASE ("Host track mutes gate notes and CC without changing saved track mutes", "[plugin][bridge][offline-automation]")
{
    PluginProcessor plugin;
    FixedPlayHead playHead;
    plugin.setPlayHead (&playHead);
    plugin.prepareToPlay (48000.0, 6000);
    REQUIRE (plugin.dispatchUiEngineCommand ("channel_cc", { 3, 1, 74, 1 }));
    REQUIRE (plugin.dispatchUiEngineCommand ("source_channel_mute", { 1, 2, 1 }));
    std::vector<PluginProcessor::CellEdit> edits;
    for (int step = 0; step < 3; ++step)
    {
        edits.push_back ({ 0, 0, step, {}, { .enabled = true, .velocity = 90 } });
        edits.push_back ({ 0, 1, step, {}, { .enabled = true, .velocity = 90 } });
        edits.push_back ({ 0, 2, step, {}, { .enabled = true, .ccValue = 30 + step * 40, .ccGlide = 1 } });
    }
    REQUIRE (plugin.applyNativeCellEdits (edits, plugin.getUiBridge().getDocumentEpoch()));
    auto* noteMute = plugin.getValueTreeState().getParameter ("row_1_mute");
    auto* ccMute = plugin.getValueTreeState().getParameter ("row_3_mute");
    REQUIRE (noteMute != nullptr);
    REQUIRE (ccMute != nullptr);
    CHECK (noteMute->isBoolean());
    juce::AudioBuffer<float> buffer (2, 6000);
    juce::MidiBuffer midi;
    const auto render = [&] (double ppq, float muted)
    {
        noteMute->setValueNotifyingHost (muted);
        ccMute->setValueNotifyingHost (muted);
        playHead.setPpqPosition (ppq);
        midi.clear();
        plugin.processBlock (buffer, midi);
        return std::any_of (midi.begin(), midi.end(), [] (auto event) { return event.getMessage().isController(); });
    };
    CHECK (render (0.0, 0.0f));
    CHECK (containsNoteOn (midi, 36));
    CHECK_FALSE (containsNoteOn (midi, 38));
    CHECK_FALSE (render (0.25, 1.0f));
    CHECK (countNoteOns (midi) == 0);
    CHECK (render (0.5, 0.0f));
    CHECK (containsNoteOn (midi, 36));
    CHECK_FALSE (containsNoteOn (midi, 38));
    const auto mutes = plugin.engineStateSnapshot().sourceChannelMutes[0];
    CHECK_FALSE (mutes[0]);
    CHECK (mutes[1]);
    CHECK_FALSE (mutes[2]);
    plugin.setPlayHead (nullptr);
}

TEST_CASE ("Dense CC glides at a fast tempo fit the preallocated MIDI output buffer", "[plugin][bridge][cc][realtime]")
{
    constexpr int tracks = ksh::Constants::maxChannels;
    constexpr int blockSize = 8192;
    constexpr double sampleRate = 48000.0, bpm = 300.0;
    PluginProcessor plugin;
    FixedPlayHead playHead;
    playHead.setBpm (bpm);
    plugin.setPlayHead (&playHead);
    plugin.prepareToPlay (sampleRate, blockSize);
    REQUIRE (plugin.dispatchUiEngineCommand ("rate", { "16n" }));
    std::vector<PluginProcessor::CellEdit> edits;
    for (int track = 0; track < tracks; ++track)
    {
        REQUIRE (plugin.dispatchUiEngineCommand ("channel_cc", { track + 1, 1, 74, track + 1 }));
        for (int step = 0; step < 16; ++step)
            edits.push_back ({ 0, track, step, {}, { .enabled = true, .ccValue = step % 2 == 0 ? 0 : 127, .ccGlide = 1 } });
    }
    REQUIRE (plugin.applyNativeCellEdits (edits, plugin.getUiBridge().getDocumentEpoch()));

    juce::AudioBuffer<float> audio (2, blockSize);
    juce::MidiBuffer midi;
    for (int block = 0; block < 4; ++block)
    {
        playHead.setPpqPosition (block * blockSize * bpm / (60.0 * sampleRate));
        midi.clear();
        plugin.processBlock (audio, midi);
        CHECK (PluginProcessorTestPeer::usesReservedMidiStorage (plugin, midi));
        CHECK (midi.getNumEvents() >= 163 * tracks);
        CHECK (midi.getNumEvents() <= 164 * tracks);
    }
    plugin.setPlayHead (nullptr);
}

TEST_CASE ("Pattern buttons switch immediately at the current transport phase", "[plugin][bridge]")
{
    PluginProcessor plugin;
    FixedPlayHead playHead;
    playHead.setTimeSignature (3, 4);
    plugin.setPlayHead (&playHead);
    plugin.prepareToPlay (48000.0, 6000);
    REQUIRE (plugin.dispatchUiEngineCommand ("source_steps", { 2, 8 }));
    REQUIRE (plugin.dispatchUiEngineCommand ("cell", { 1, 1, 11, 1, 80 }));
    REQUIRE (plugin.dispatchUiEngineCommand ("cell", { 1, 1, 12, 1, 80 }));
    REQUIRE (plugin.dispatchUiEngineCommand ("cell", { 2, 1, 4, 1, 110 }));
    juce::AudioBuffer<float> buffer (2, 6000);
    juce::MidiBuffer midi;
    playHead.setPpqPosition (2.375);
    plugin.processBlock (buffer, midi);
    REQUIRE (containsNoteOnWithVelocity (midi, 36, 80));

    auto editor = std::make_unique<ksh::ui::EditorController> (plugin);
    editor->selectSource (1);
    CHECK (editor->source() == 1);
    CHECK (plugin.engineStateSnapshot().staticSource == 1);

    playHead.setPpqPosition (2.625);
    midi.clear();
    plugin.processBlock (buffer, midi);
    CHECK (containsNoteOnWithVelocity (midi, 36, 110));
    REQUIRE (countNoteOns (midi) == 1);
    for (const auto event : midi)
        if (event.getMessage().isNoteOn())
            CHECK (event.samplePosition == 3000);
    plugin.setPlayHead (nullptr);
}

TEST_CASE ("Restored pattern rate supersedes older host automation without a UI tick", "[plugin][bridge][offline-automation]")
{
    PluginProcessor processor;
    FixedPlayHead playHead;
    processor.setPlayHead (&playHead);
    REQUIRE (processor.dispatchUiEngineCommand ("rate", { "8n" }));
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 2, 1, 90 }));
    juce::MemoryBlock state;
    processor.getStateInformation (state);
    processor.prepareToPlay (48000.0, 512);
    auto* rate = processor.getValueTreeState().getParameter ("rate");
    REQUIRE (rate != nullptr);
    rate->setValueNotifyingHost (rate->convertTo0to1 (4.0f)); // 16ths
    processor.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
    juce::AudioBuffer<float> buffer (2, 512);
    juce::MidiBuffer midi;
    playHead.setPpqPosition (0.25);
    processor.processBlock (buffer, midi);
    CHECK (countNoteOns (midi) == 0);

    rate->setValueNotifyingHost (rate->convertTo0to1 (4.0f)); // The same automation value is a new host event.
    midi.clear();
    processor.processBlock (buffer, midi);
    CHECK (countNoteOns (midi) == 1);
}

TEST_CASE ("host macro edits after a MIDI pattern switch keep the new pattern's rate", "[plugin][bridge][midi-input]")
{
    PluginProcessor plugin;
    plugin.prepareToPlay (44100.0, 512);
    REQUIRE (plugin.dispatchUiEngineCommand ("rate", { "8n" }));

    juce::AudioBuffer<float> buffer (2, 512);
    juce::MidiBuffer midi;
    midi.addEvent (juce::MidiMessage::noteOn (1, 1, static_cast<juce::uint8> (100)), 0);
    plugin.processBlock (buffer, midi);
    PluginProcessorTestPeer::tick (plugin);

    auto& parameters = plugin.getValueTreeState();
    REQUIRE (plugin.engineStateSnapshot().staticSource == 1);
    REQUIRE (plugin.engineStateSnapshot().rate == "16n");
    REQUIRE (static_cast<int> (parameters.getRawParameterValue ("rate")->load()) == 4);

    auto* swing = parameters.getParameter ("swing");
    swing->setValueNotifyingHost (swing->convertTo0to1 (40.0f));
    PluginProcessorTestPeer::tick (plugin);

    const auto engine = plugin.engineStateSnapshot();
    REQUIRE (engine.swing == 40);
    REQUIRE (engine.rate == "16n");
    REQUIRE (engine.sourceSettings[0].rate == "8n");
    REQUIRE (engine.sourceSettings[1].rate == "16n");
}

TEST_CASE ("Solo affects rendered MIDI with the editor closed but never the saved session", "[plugin][bridge][solo]")
{
    FixedPlayHead playHead;
    PluginProcessor plugin;
    plugin.setPlayHead (&playHead);
    plugin.prepareToPlay (48000.0, 256);
    REQUIRE (plugin.dispatchUiEngineCommand ("cell", { 1, 1, 1, 1, 100 }));
    REQUIRE (plugin.dispatchUiEngineCommand ("cell", { 1, 2, 1, 1, 100 }));
    REQUIRE (plugin.dispatchUiEngineCommand ("source_channel_mute", { 1, 1, true }));
    juce::MemoryBlock saved;
    {
        ksh::ui::EditorController controller (plugin);
        controller.toggleSolo (0);
        plugin.getStateInformation (saved);
    }
    juce::AudioBuffer<float> buffer (2, 256);
    juce::MidiBuffer midi;
    plugin.processBlock (buffer, midi);
    REQUIRE (containsNoteOn (midi, 36));
    REQUIRE_FALSE (containsNoteOn (midi, 37));

    plugin.setStateInformation (saved.getData(), static_cast<int> (saved.getSize()));
    midi.clear();
    plugin.processBlock (buffer, midi);
    CHECK_FALSE (containsNoteOn (midi, 36));
    CHECK (containsNoteOn (midi, 37));
}

TEST_CASE ("bypass and state restore release notes that are still sounding", "[plugin][bridge][realtime]")
{
    PluginProcessor plugin;
    FixedPlayHead playHead;
    plugin.setPlayHead (&playHead);
    plugin.prepareToPlay (48000.0, 256);
    REQUIRE (plugin.dispatchUiEngineCommand ("cell", { 1, 1, 1, 1, 100, 100, 1 }));

    juce::AudioBuffer<float> buffer (2, 256);
    juce::MidiBuffer midi;
    plugin.processBlock (buffer, midi);
    REQUIRE (containsNoteOn (midi, 36));
    REQUIRE_FALSE (containsNoteOff (midi, 36));

    SECTION ("bypass")
    {
        midi.clear();
        plugin.processBlockBypassed (buffer, midi);
        REQUIRE (containsNoteOff (midi, 36));
    }

    SECTION ("state restore")
    {
        juce::MemoryBlock state;
        plugin.getStateInformation (state);
        plugin.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
        midi.clear();
        plugin.processBlock (buffer, midi);
        REQUIRE (containsNoteOff (midi, 36));
    }

    plugin.setPlayHead (nullptr);
}

TEST_CASE ("Buffer restarts deliver pending note-offs before any new attacks", "[plugin][bridge][realtime]")
{
    const bool bypass = GENERATE (false, true);
    PluginProcessor plugin;
    FixedPlayHead playHead;
    plugin.setPlayHead (&playHead);
    plugin.prepareToPlay (48000.0, 256);
    REQUIRE (plugin.dispatchUiEngineCommand ("cell", { 1, 1, 1, 1, 100, 100, 1 }));
    juce::AudioBuffer<float> audio (2, 256);
    juce::MidiBuffer midi;
    plugin.processBlock (audio, midi);
    REQUIRE (containsNoteOn (midi, 36));
    REQUIRE_FALSE (containsNoteOff (midi, 36));

    SECTION ("The host releases resources first") { plugin.releaseResources(); }
    SECTION ("The host prepares again directly") {}
    plugin.prepareToPlay (48000.0, 512);
    audio.setSize (2, 512);
    midi.clear();
    if (bypass)
        plugin.processBlockBypassed (audio, midi);
    else
        plugin.processBlock (audio, midi);
    REQUIRE_FALSE (midi.isEmpty());
    CHECK ((*midi.begin()).getMessage().isNoteOff());
    CHECK ((*midi.begin()).getMessage().getNoteNumber() == 36);
    CHECK ((*midi.begin()).samplePosition == 0);
    CHECK (countNoteOns (midi) == (bypass ? 0 : 1));
    midi.clear();
    playHead.setPpqPosition (512.0 / 24000.0);
    plugin.processBlock (audio, midi);
    CHECK_FALSE (containsNoteOff (midi, 36));
    plugin.setPlayHead (nullptr);
}

TEST_CASE ("in-app edits mark the project modified until it is saved or loaded", "[plugin][bridge][persistence]")
{
    PluginProcessor plugin;
    REQUIRE_FALSE (plugin.isDocumentModified());

    REQUIRE (plugin.dispatchUiEngineCommand ("cell", { 1, 1, 1, 1, 100, 100, 1 }));
    REQUIRE (plugin.isDocumentModified());

    juce::MemoryBlock state;
    plugin.getStateInformation (state);
    REQUIRE (plugin.loadStateFromData (state.getData(), static_cast<int> (state.getSize())));
    REQUIRE_FALSE (plugin.isDocumentModified());

    plugin.setProjectMetadata ("Renamed", {}, {}, {});
    REQUIRE (plugin.isDocumentModified());
    plugin.markDocumentClean();

    const std::string_view incomplete = R"({"v":1,"channels":[],"sourceChannelMutes":[],"cells":[]})";
    REQUIRE_FALSE (plugin.loadStateFromData (incomplete.data(), static_cast<int> (incomplete.size())));
    REQUIRE (plugin.engineStateSnapshot().sources[0][0][0].enabled);
}

TEST_CASE ("Processor startup callbacks are independent of previous memory contents", "[plugin][bridge][startup]")
{
    // The engine reports its first change from inside its constructor. Reuse
    // storage with both flag values and the byte seen in the sanitizer report.
    struct alignas (PluginProcessor) Storage { std::byte bytes[sizeof (PluginProcessor)]; };
    auto storage = std::make_unique<Storage>();
    const auto revisionAfterLaunch = [&] (std::byte fill)
    {
        std::fill_n (storage->bytes, sizeof (PluginProcessor), fill);
        juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Standalone);
        auto* plugin = std::construct_at (reinterpret_cast<PluginProcessor*> (storage->bytes));
        juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
        const auto revision = plugin->getUiBridge().getRevision();
        std::destroy_at (plugin);
        return revision;
    };
    const auto zeroed = revisionAfterLaunch (std::byte { 0 });
    CHECK (revisionAfterLaunch (std::byte { 1 }) == zeroed);
    CHECK (revisionAfterLaunch (std::byte { 0x40 }) == zeroed);
}

TEST_CASE ("ui revision bumps without an editor and leaves the default project intact", "[plugin][bridge]")
{
    PluginProcessor plugin;
    const auto before = plugin.getUiBridge().getRevision();

    REQUIRE (plugin.dispatchUiEngineCommand ("swing", { 12 }));
    REQUIRE_FALSE (plugin.dispatchUiEngineCommand ("not_a_command", {}));

    CHECK (plugin.getUiBridge().getRevision() > before);
    const auto engine = plugin.engineStateSnapshot();
    REQUIRE (engine.stepCount == 16);
    REQUIRE_FALSE (engine.sources[0][0][0].enabled);
}

TEST_CASE ("ui command applies cell edit", "[plugin][bridge]")
{
    PluginProcessor plugin;

    REQUIRE (plugin.dispatchUiEngineCommand ("cell", { 1,1,5,1,90,100,1 }));

    const auto engine = plugin.engineStateSnapshot();
    REQUIRE (engine.sources[0][0][4].enabled);
    REQUIRE (engine.sources[0][0][4].velocity == 90);
}

TEST_CASE ("processor command setVelocityHumanize does not crash", "[plugin][bridge]")
{
    PluginProcessor plugin;
    REQUIRE (plugin.dispatchUiEngineCommand ("cell", { 1, 1, 1, 1, 100, 100, 1 }));

    REQUIRE (plugin.dispatchUiEngineCommand ("velocity_humanize", { 1 }));

    REQUIRE (plugin.engineStateSnapshot().deviceActive);
}

TEST_CASE ("ui humanize commands republish playback safely", "[plugin][bridge]")
{
    PluginProcessor plugin;
    REQUIRE (plugin.dispatchUiEngineCommand ("cell", { 1, 1, 1, 1, 100, 100, 1 }));

    REQUIRE (plugin.dispatchUiEngineCommand ("velocity_humanize", { 1 }));
    REQUIRE (plugin.engineStateSnapshot().deviceActive);

    REQUIRE (plugin.dispatchUiEngineCommand ("timing_humanize", { 1 }));
    REQUIRE (plugin.engineStateSnapshot().deviceActive);
}

TEST_CASE ("ui humanize commands survive processBlock", "[plugin][bridge]")
{
    PluginProcessor plugin;
    plugin.prepareToPlay (44100.0, 512);
    REQUIRE (plugin.dispatchUiEngineCommand ("cell", { 1, 1, 1, 1, 100, 100, 1 }));

    REQUIRE (plugin.dispatchUiEngineCommand ("velocity_humanize", { 1 }));

    juce::AudioBuffer<float> buffer (2, 512);
    juce::MidiBuffer midi;
    plugin.processBlock (buffer, midi);

    REQUIRE (plugin.engineStateSnapshot().deviceActive);
}

TEST_CASE ("ui playback edits do not retrigger the current step", "[plugin][bridge][transport]")
{
    PluginProcessor plugin;
    FixedPlayHead playHead;
    plugin.setPlayHead (&playHead);
    plugin.prepareToPlay (44100.0, 512);

    REQUIRE (plugin.dispatchUiEngineCommand ("cell", { 1, 1, 1, 1, 100, 100, 1 }));

    juce::AudioBuffer<float> buffer (2, 512);
    juce::MidiBuffer midi;
    plugin.processBlock (buffer, midi);
    REQUIRE (countNoteOns (midi) == 1);

    REQUIRE (plugin.dispatchUiEngineCommand ("swing", { 37 }));

    midi.clear();
    plugin.processBlock (buffer, midi);
    REQUIRE (countNoteOns (midi) == 0);

    REQUIRE (plugin.dispatchUiEngineCommand ("cell", { 1,1,2,1,100,100,1 }));

    midi.clear();
    plugin.processBlock (buffer, midi);
    REQUIRE (countNoteOns (midi) == 0);
}

TEST_CASE ("ui macro commands update host parameters", "[plugin][bridge]")
{
    PluginProcessor plugin;

    REQUIRE (plugin.dispatchUiEngineCommand ("swing", { 37 }));
    REQUIRE (plugin.dispatchUiEngineCommand ("rate", { "8n" }));

    REQUIRE (plugin.getValueTreeState().getRawParameterValue ("swing")->load() == 37.0f);
    REQUIRE (plugin.getValueTreeState().getRawParameterValue ("rate")->load() == 2.0f);
}

TEST_CASE ("ui swing subdivision command updates engine state", "[plugin][bridge]")
{
    PluginProcessor plugin;

    const int target = GENERATE (0, 1, 2);
    REQUIRE (plugin.dispatchUiEngineCommand ("swing_subdivision", { target }));
    REQUIRE (plugin.engineStateSnapshot().swingSubdivisionIndex == std::min (target, 1));
}

TEST_CASE ("host macro parameter changes update engine", "[plugin][bridge]")
{
    PluginProcessor plugin;
    auto* swing = plugin.getValueTreeState().getParameter ("swing");

    REQUIRE (swing != nullptr);

    swing->setValueNotifyingHost (swing->convertTo0to1 (41.0f));
    PluginProcessorTestPeer::tick (plugin);

    REQUIRE (plugin.engineStateSnapshot().swing == 41);
}

TEST_CASE ("ui channel audition emits midi note", "[plugin][bridge]")
{
    PluginProcessor plugin;
    plugin.prepareToPlay (44100.0, 512);
    REQUIRE (plugin.dispatchUiEngineCommand ("channel_note", { 2, 42 }));

    REQUIRE (plugin.dispatchUiEngineCommand ("channel_audition", { 2 }));

    juce::AudioBuffer<float> buffer (2, 512);
    juce::MidiBuffer midi;
    plugin.processBlock (buffer, midi);

    REQUIRE (containsNoteOn (midi, 42));
}

TEST_CASE ("triggerTrackFromUi queues audition without engine lock", "[plugin][bridge][latency]")
{
    PluginProcessor plugin;
    plugin.prepareToPlay (44100.0, 512);
    REQUIRE (plugin.dispatchUiEngineCommand ("channel_note", { 1, 55 }));
    REQUIRE (plugin.dispatchUiEngineCommand ("channel_note", { 3, 60 }));

    REQUIRE (plugin.triggerTrackFromUi (0, 100));
    REQUIRE (plugin.triggerTrackFromUi (2, 110));

    juce::AudioBuffer<float> buffer (2, 512);
    juce::MidiBuffer midi;
    plugin.processBlock (buffer, midi);

    REQUIRE (containsNoteOnWithVelocity (midi, 55, 100));
    REQUIRE (containsNoteOnWithVelocity (midi, 60, 110));
}

TEST_CASE ("Recording passes undo MIDI and keyboard overdubs across loop iterations", "[plugin][record][record-undo]")
{
    PluginProcessor plugin;
    FixedPlayHead playHead;
    plugin.setPlayHead (&playHead);
    plugin.prepareToPlay (44100.0, 512);
    const int steps = GENERATE (16, 64);
    const double loopBeats = steps * 0.25;
    REQUIRE (plugin.dispatchUiEngineCommand ("source_steps", { 1, steps }));
    REQUIRE (plugin.dispatchUiEngineCommand ("cell", { 1, 1, 1, 1, 72, 63, 4, 5, 3 }));
    ksh::ui::EditorController controller (plugin);
    const auto original = snapshotEditorDocument (plugin);
    juce::AudioBuffer<float> buffer (2, 512);
    const auto midiHit = [&] (double beat, int note, int velocity)
    {
        playHead.setPpqPosition (beat);
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::noteOn (1, note, static_cast<juce::uint8> (velocity)), 0);
        plugin.processBlock (buffer, midi);
    };
    controller.command ("pattern_record_enabled", { 1, 1 });
    const auto session = PluginProcessorTestPeer::recordingSession (plugin);
    midiHit (0.0, 36, 100);
    (void) controller.poll();
    REQUIRE (controller.canUndo());
    REQUIRE (plugin.triggerTrackFromUi (2, 91));
    (void) controller.poll();
    midiHit (loopBeats - 0.25, 36, 92);
    (void) controller.poll();
    midiHit (loopBeats + 0.25, 36, 85); // Second traversal of the same loop.
    (void) controller.poll();
    midiHit (loopBeats * 2.0, 36, 110); // A later overwrite belongs to the same pass.
    (void) controller.poll();

    controller.begin ("Manual edit during recording");
    auto manual = controller.cell ({ 1, 5 });
    manual.enabled = true;
    manual.probability = 42;
    controller.editCell ({ 1, 5 }, manual);
    controller.commit();
    midiHit (loopBeats * 2.0 + 0.5, 36, 80); // Still queued when Record is clicked off.
    controller.command ("pattern_record_enabled", { 0, 1 });
    const auto recorded = snapshotEditorDocument (plugin);
    CHECK (recorded->sources[0][0][0].velocity == 110);
    CHECK (recorded->sources[0][0][1].enabled);
    CHECK (recorded->sources[0][0][2].enabled);
    CHECK (recorded->sources[0][0][static_cast<size_t> (steps - 1)].velocity == 92);
    CHECK (recorded->sources[0][2][0].enabled);
    CHECK_FALSE (plugin.isPatternRecordingEnabled());

    controller.undo();
    const auto expected = std::make_unique<ksh::DocumentState> (*original);
    expected->sources[0][1][5] = manual;
    CHECK (*snapshotEditorDocument (plugin) == *expected);
    controller.redo();
    CHECK (*snapshotEditorDocument (plugin) == *recorded);
    controller.undo();
    controller.undo();
    CHECK (*snapshotEditorDocument (plugin) == *original);
    CHECK_FALSE (controller.canUndo());

    // An in-flight audio block cannot resurrect a stopped take after undo.
    REQUIRE (PluginProcessorTestPeer::enqueueLateRecord (plugin, session));
    PluginProcessorTestPeer::tick (plugin);
    CHECK (*snapshotEditorDocument (plugin) == *original);
}

TEST_CASE ("Recording undo separates passes and supports undo while still armed", "[plugin][record][record-undo]")
{
    PluginProcessor plugin;
    FixedPlayHead playHead;
    plugin.setPlayHead (&playHead);
    plugin.prepareToPlay (44100.0, 512);
    ksh::ui::EditorController controller (plugin);
    const auto original = snapshotEditorDocument (plugin);
    juce::AudioBuffer<float> buffer (2, 512);
    juce::MidiBuffer midi;
    plugin.processBlock (buffer, midi);
    controller.command ("pattern_record_enabled", { 1, 1 });
    controller.command ("pattern_record_enabled", { 0, 1 });
    CHECK_FALSE (controller.canUndo());
    controller.command ("pattern_record_enabled", { 1, 1 });
    REQUIRE (plugin.triggerTrackFromUi (0, 90));
    controller.command ("pattern_record_enabled", { 0, 1 });
    const auto firstPass = snapshotEditorDocument (plugin);
    REQUIRE (*firstPass != *original);

    controller.command ("pattern_record_enabled", { 1, 1 });
    REQUIRE (plugin.triggerTrackFromUi (1, 80));
    const bool stopBeforeUndo = GENERATE (false, true);
    if (stopBeforeUndo)
        controller.command ("pattern_record_enabled", { 0, 1 });
    controller.undo();
    CHECK (*snapshotEditorDocument (plugin) == *firstPass);
    CHECK (plugin.isPatternRecordingEnabled() == !stopBeforeUndo);
    if (!stopBeforeUndo)
    {
        REQUIRE (plugin.triggerTrackFromUi (2, 70));
        controller.command ("pattern_record_enabled", { 0, 1 });
        controller.undo();
        CHECK (*snapshotEditorDocument (plugin) == *firstPass);
    }
    controller.undo();
    CHECK (*snapshotEditorDocument (plugin) == *original);
}

TEST_CASE ("Recording undo preserves intervening and later edits to the same cell", "[plugin][record][record-undo]")
{
    PluginProcessor plugin;
    FixedPlayHead playHead;
    plugin.setPlayHead (&playHead);
    plugin.prepareToPlay (44100.0, 512);
    REQUIRE (plugin.dispatchUiEngineCommand ("cell", { 1, 1, 1, 1, 72, 63, 4, 5, 3 }));
    ksh::ui::EditorController controller (plugin);
    auto expected = snapshotEditorDocument (plugin);
    juce::AudioBuffer<float> buffer (2, 512);
    juce::MidiBuffer midi;
    plugin.processBlock (buffer, midi);
    controller.command ("pattern_record_enabled", { 1, 1 });
    REQUIRE (plugin.dispatchUiEngineCommand ("pattern_record_track", { 1, 90 }));
    if (GENERATE (false, true))
        (void) controller.poll();
    const auto previous = snapshotEditorDocument (plugin)->sources[0][0][0];
    auto external = previous;
    external.velocity = 55;
    external.probability = 33;
    REQUIRE (plugin.applyNativeCellEdits ({ { 0, 0, 0, previous, external } }, controller.state.documentEpoch));
    REQUIRE (plugin.dispatchUiEngineCommand ("pattern_record_track", { 1, 110 }));
    controller.command ("pattern_record_enabled", { 0, 1 });
    const auto recorded = snapshotEditorDocument (plugin);
    expected->sources[0][0][0].velocity = 55;
    expected->sources[0][0][0].probability = 33;
    controller.undo();
    CHECK (*snapshotEditorDocument (plugin) == *expected);
    controller.redo();
    CHECK (*snapshotEditorDocument (plugin) == *recorded);

    auto later = recorded->sources[0][0][0];
    later.probability = 41;
    REQUIRE (plugin.applyNativeCellEdits ({ { 0, 0, 0, recorded->sources[0][0][0], later } }, controller.state.documentEpoch));
    controller.undo();
    expected->sources[0][0][0].probability = 41;
    CHECK (*snapshotEditorDocument (plugin) == *expected);
}

TEST_CASE ("Replacing the project discards recording history and in-flight hits", "[plugin][record][record-undo]")
{
    PluginProcessor plugin;
    FixedPlayHead playHead;
    plugin.setPlayHead (&playHead);
    plugin.prepareToPlay (44100.0, 512);
    ksh::ui::EditorController controller (plugin);
    juce::MemoryBlock saved;
    plugin.getStateInformation (saved);
    const auto original = plugin.editorDocument();
    juce::AudioBuffer<float> buffer (2, 512);
    juce::MidiBuffer midi;
    plugin.processBlock (buffer, midi);
    controller.command ("pattern_record_enabled", { 1, 1 });
    const auto session = PluginProcessorTestPeer::recordingSession (plugin);
    REQUIRE (plugin.triggerTrackFromUi (0, 90));
    (void) controller.poll();
    REQUIRE (controller.canUndo());
    if (GENERATE (false, true))
        plugin.resetProject();
    else
        plugin.setStateInformation (saved.getData(), static_cast<int> (saved.getSize()));
    REQUIRE (PluginProcessorTestPeer::enqueueLateRecord (plugin, session));
    (void) controller.poll();
    CHECK_FALSE (plugin.isPatternRecordingEnabled());
    CHECK_FALSE (controller.canUndo());
    CHECK_FALSE (controller.canRedo());
    CHECK (plugin.editorDocument() == original);
}

TEST_CASE ("triggerTrackFromUi records while auditioning when armed", "[plugin][bridge][latency][record]")
{
    PluginProcessor plugin;
    FixedPlayHead playHead;
    playHead.setBpm (20.0);
    plugin.setPlayHead (&playHead);
    plugin.prepareToPlay (44100.0, 512);

    REQUIRE (plugin.dispatchUiEngineCommand ("pattern_record_enabled", { 1, 2 }));

    juce::AudioBuffer<float> buffer (2, 512);
    juce::MidiBuffer midi;
    plugin.processBlock (buffer, midi);

    REQUIRE (plugin.triggerTrackFromUi (2, 91));
    REQUIRE (PluginProcessorTestPeer::pendingRecordCounts (plugin) == std::array<size_t, 2> { 0, 1 });

    midi.clear();
    plugin.processBlock (buffer, midi);
    REQUIRE (containsNoteOnWithVelocity (midi, 38, 91));

    PluginProcessorTestPeer::tick (plugin);

    const auto engine = plugin.engineStateSnapshot();
    REQUIRE (engine.sources[1][2][0].enabled);
    REQUIRE (engine.sources[1][2][0].velocity == 91);
}

TEST_CASE ("MIDI and UI recording have independent producer queues", "[plugin][bridge][record][realtime]")
{
    PluginProcessor plugin;
    FixedPlayHead playHead;
    playHead.setBpm (20.0);
    plugin.setPlayHead (&playHead);
    plugin.prepareToPlay (48000.0, 64);
    plugin.setPatternRecordingEnabled (true, 0);
    juce::AudioBuffer<float> buffer (2, 64);
    juce::MidiBuffer midi;
    midi.addEvent (juce::MidiMessage::noteOn (1, 36, static_cast<juce::uint8> (81)), 0);
    plugin.processBlock (buffer, midi);
    REQUIRE (plugin.triggerTrackFromUi (1, 93));

    REQUIRE (PluginProcessorTestPeer::pendingRecordCounts (plugin) == std::array<size_t, 2> { 1, 1 });
    PluginProcessorTestPeer::tick (plugin);
    REQUIRE (PluginProcessorTestPeer::pendingRecordCounts (plugin) == std::array<size_t, 2> { 0, 0 });
    const auto state = plugin.engineStateSnapshot();
    REQUIRE (state.sources[0][0][0].enabled);
    REQUIRE (state.sources[0][0][0].velocity == 81);
    REQUIRE (state.sources[0][1][0].enabled);
    REQUIRE (state.sources[0][1][0].velocity == 93);
}

TEST_CASE ("MIDI and UI recording preserve both streams under concurrent input", "[plugin][bridge][record][realtime]")
{
    PluginProcessor plugin;
    FixedPlayHead playHead;
    // Within the UI extrapolation window, triggers always quantize to step one.
    playHead.setBpm (20.0);
    plugin.setPlayHead (&playHead);
    plugin.prepareToPlay (48000.0, 64);
    plugin.setPatternRecordingEnabled (true, 0);
    constexpr int rounds = 256;
    juce::AudioBuffer<float> initialBuffer (2, 64);
    juce::MidiBuffer initialMidi;
    plugin.processBlock (initialBuffer, initialMidi);
    PluginProcessorTestPeer::tick (plugin);
    std::atomic<int> requested { 0 }, completed { 0 };
    std::atomic<bool> cancelled { false };
    std::thread audio ([&]
    {
        juce::AudioBuffer<float> buffer (2, 64);
        juce::MidiBuffer midi;
        midi.ensureSize (32768);
        for (int round = 1; round <= rounds; ++round)
        {
            while (requested.load (std::memory_order_acquire) < round)
            {
                if (cancelled.load (std::memory_order_acquire))
                    return;
                std::this_thread::yield();
            }
            midi.clear();
            midi.addEvent (juce::MidiMessage::noteOn (1, 36, static_cast<juce::uint8> (round % 127 + 1)), 0);
            plugin.processBlock (buffer, midi);
            completed.store (round, std::memory_order_release);
        }
    });
    const juce::ScopeGuard joinAudio { [&]
    {
        cancelled.store (true, std::memory_order_release);
        audio.join();
    } };

    for (int round = 1; round <= rounds; ++round)
    {
        CAPTURE (round);
        requested.store (round, std::memory_order_release);
        const int uiVelocity = (round + 31) % 127 + 1;
        REQUIRE (plugin.triggerTrackFromUi (1, uiVelocity));
        while (completed.load (std::memory_order_acquire) < round)
            std::this_thread::yield();
        PluginProcessorTestPeer::tick (plugin);
        const auto state = plugin.engineStateSnapshot();
        REQUIRE (state.sources[0][0][0].velocity == round % 127 + 1);
        REQUIRE (state.sources[0][1][0].velocity == uiVelocity);
        REQUIRE (PluginProcessorTestPeer::pendingRecordCounts (plugin) == std::array<size_t, 2> { 0, 0 });
    }
}

TEST_CASE ("incoming MIDI notes 0-16 select source patterns and M", "[plugin][bridge][midi-input]")
{
    PluginProcessor plugin;
    // Keep only one full snapshot on the stack at a time in Debug builds.
    const auto selectedSource = [&plugin] { return plugin.engineStateSnapshot().staticSource; };
    plugin.prepareToPlay (44100.0, 512);
    REQUIRE (plugin.dispatchUiEngineCommand ("static_source", { 5 }));

    juce::AudioBuffer<float> buffer (2, 512);
    juce::MidiBuffer midi;
    midi.addEvent (juce::MidiMessage::noteOn (1, 0, static_cast<juce::uint8> (100)), 0);

    plugin.processBlock (buffer, midi);

    REQUIRE_FALSE (containsNoteOn (midi, 0));

    REQUIRE (PluginProcessorTestPeer::messageThreadWorkPending (plugin));
    PluginProcessorTestPeer::tick (plugin);
    REQUIRE (selectedSource() == 0);

    midi.clear();
    midi.addEvent (juce::MidiMessage::noteOn (1, 7, static_cast<juce::uint8> (100)), 0);

    plugin.processBlock (buffer, midi);

    REQUIRE_FALSE (containsNoteOn (midi, 7));

    PluginProcessorTestPeer::tick (plugin);
    REQUIRE (selectedSource() == 7);

    midi.clear();
    midi.addEvent (juce::MidiMessage::noteOn (1, 15, static_cast<juce::uint8> (100)), 0);

    plugin.processBlock (buffer, midi);

    REQUIRE_FALSE (containsNoteOn (midi, 15));

    PluginProcessorTestPeer::tick (plugin);
    REQUIRE (selectedSource() == 15);

    midi.clear();
    midi.addEvent (juce::MidiMessage::noteOn (1, 16, static_cast<juce::uint8> (100)), 0);

    plugin.processBlock (buffer, midi);

    REQUIRE_FALSE (containsNoteOn (midi, 16));

    PluginProcessorTestPeer::tick (plugin);
    REQUIRE (selectedSource() == ksh::Constants::mutedStaticSource);
}

TEST_CASE ("incoming MIDI source selector affects beat one playback immediately", "[plugin][bridge][midi-input]")
{
    PluginProcessor plugin;
    FixedPlayHead playHead;
    plugin.setPlayHead (&playHead);
    plugin.prepareToPlay (44100.0, 512);

    REQUIRE (plugin.dispatchUiEngineCommand ("static_source", { 5 }));
    REQUIRE (plugin.dispatchUiEngineCommand ("cell", { 1, 1, 1, 1, 100, 100, 1 }));

    juce::AudioBuffer<float> buffer (2, 512);
    juce::MidiBuffer midi;
    midi.addEvent (juce::MidiMessage::noteOn (1, 0, static_cast<juce::uint8> (100)), 0);

    plugin.processBlock (buffer, midi);

    REQUIRE_FALSE (containsNoteOn (midi, 0));
    REQUIRE (containsNoteOn (midi, 36));

    PluginProcessorTestPeer::tick (plugin);
    REQUIRE (plugin.engineStateSnapshot().staticSource == 0);
}

TEST_CASE ("An explicit pattern choice supersedes MIDI selections the audio thread has not acknowledged", "[plugin][bridge][midi-input]")
{
    const bool synchronized = GENERATE (false, true);
    const int selected = GENERATE (1, 3);
    PluginProcessor plugin;
    FixedPlayHead playHead;
    plugin.setPlayHead (&playHead);
    plugin.prepareToPlay (48000.0, 512);
    REQUIRE (plugin.dispatchUiEngineCommand ("cell", { 1, 1, 2, 1, 71, 100, 1 }));
    REQUIRE (plugin.dispatchUiEngineCommand ("cell", { 2, 1, 1, 1, 82, 100, 1 }));
    REQUIRE (plugin.dispatchUiEngineCommand ("cell", { 2, 1, 2, 1, 82, 100, 1 }));
    REQUIRE (plugin.dispatchUiEngineCommand ("cell", { 3, 1, 2, 1, 93, 100, 1 }));
    juce::AudioBuffer<float> buffer (2, 512);
    juce::MidiBuffer midi;
    midi.addEvent (juce::MidiMessage::noteOn (1, 1, juce::uint8 { 100 }), 0);
    plugin.processBlock (buffer, midi);
    REQUIRE (containsNoteOn (midi, 36));
    if (synchronized)
        PluginProcessorTestPeer::tick (plugin);

    REQUIRE (plugin.dispatchUiEngineCommand ("static_source", { selected }));
    playHead.setPpqPosition (0.25);
    midi.clear();
    plugin.processBlock (buffer, midi);
    REQUIRE (countNoteOns (midi) == 1);
    for (const auto event : midi)
        if (event.getMessage().isNoteOn())
            CHECK (event.getMessage().getVelocity() == (selected == 1 ? 71 : 93));
    PluginProcessorTestPeer::tick (plugin);
    CHECK (plugin.engineStateSnapshot().staticSource == selected - 1);
    plugin.setPlayHead (nullptr);
}

TEST_CASE ("incoming MIDI source selector notes filter note-offs and preserve other MIDI", "[plugin][bridge][midi-input]")
{
    PluginProcessor plugin;
    plugin.prepareToPlay (44100.0, 512);
    REQUIRE (plugin.dispatchUiEngineCommand ("static_source", { 4 }));

    juce::AudioBuffer<float> buffer (2, 512);
    juce::MidiBuffer midi;
    midi.addEvent (juce::MidiMessage::noteOff (1, 16), 0);
    midi.addEvent (juce::MidiMessage::noteOn (1, 64, static_cast<juce::uint8> (100)), 8);

    plugin.processBlock (buffer, midi);

    REQUIRE_FALSE (containsNoteOff (midi, 16));
    REQUIRE (containsNoteOn (midi, 64));

    PluginProcessorTestPeer::tick (plugin);
    REQUIRE (plugin.engineStateSnapshot().staticSource == 3);
}

TEST_CASE ("filtered MIDI keeps SysEx and controllers intact beside generated notes", "[plugin][bridge][midi-input][realtime]")
{
    PluginProcessor plugin;
    FixedPlayHead playHead;
    plugin.setPlayHead (&playHead);
    plugin.prepareToPlay (44100.0, 512);
    REQUIRE (plugin.dispatchUiEngineCommand ("cell", { 1, 1, 1, 1, 100, 100, 1 }));

    std::array<juce::uint8, 300> sysex {};
    for (size_t i = 0; i < sysex.size(); ++i)
        sysex[i] = static_cast<juce::uint8> (i & 0x7f);

    juce::AudioBuffer<float> buffer (2, 512);
    juce::MidiBuffer midi;
    midi.addEvent (juce::MidiMessage::noteOn (1, 0, static_cast<juce::uint8> (100)), 0);
    midi.addEvent (juce::MidiMessage::createSysExMessage (sysex.data(), static_cast<int> (sysex.size())), 3);
    midi.addEvent (juce::MidiMessage::controllerEvent (1, 74, 20), 5);

    plugin.processBlock (buffer, midi);

    CHECK_FALSE (containsNoteOn (midi, 0));
    CHECK (containsNoteOn (midi, 36));
    bool sysexIntact = false, controllerIntact = false;
    for (const auto metadata : midi)
    {
        const auto message = metadata.getMessage();
        if (message.isSysEx() && metadata.samplePosition == 3 && message.getSysExDataSize() == static_cast<int> (sysex.size()))
            sysexIntact = std::equal (sysex.begin(), sysex.end(), message.getSysExData());
        if (message.isController() && metadata.samplePosition == 5)
            controllerIntact = message.getControllerNumber() == 74 && message.getControllerValue() == 20;
    }
    CHECK (sysexIntact);
    CHECK (controllerIntact);
    plugin.setPlayHead (nullptr);
}

TEST_CASE ("host tempo outside the engine range is applied once instead of every block", "[plugin][bridge][realtime]")
{
    PluginProcessor plugin;
    FixedPlayHead playHead;
    playHead.setBpm (400.0);
    plugin.setPlayHead (&playHead);
    plugin.prepareToPlay (48000.0, 512);
    juce::AudioBuffer<float> buffer (2, 512);
    juce::MidiBuffer midi;

    plugin.processBlock (buffer, midi);
    REQUIRE (PluginProcessorTestPeer::hostTempoPending (plugin));
    PluginProcessorTestPeer::tick (plugin);
    CHECK (std::abs (plugin.engineStateSnapshot().tempo - 300.0) < 0.001);

    for (int block = 1; block <= 4; ++block)
    {
        midi.clear();
        playHead.setPpqPosition (block * 0.02);
        plugin.processBlock (buffer, midi);
        CHECK_FALSE (PluginProcessorTestPeer::hostTempoPending (plugin));
    }
    plugin.setPlayHead (nullptr);
}

TEST_CASE ("host tempo ramps are applied at a bounded rate and settle on the latest tempo", "[plugin][bridge][realtime]")
{
    PluginProcessor plugin;
    FixedPlayHead playHead;
    playHead.setBpm (130.0);
    plugin.setPlayHead (&playHead);
    plugin.prepareToPlay (48000.0, 512);
    juce::AudioBuffer<float> buffer (2, 512);
    juce::MidiBuffer midi;

    plugin.processBlock (buffer, midi);
    PluginProcessorTestPeer::tick (plugin);
    REQUIRE (std::abs (plugin.engineStateSnapshot().tempo - 130.0) < 0.001);

    for (const double bpm : { 131.0, 132.0, 133.0 })
    {
        playHead.setBpm (bpm);
        midi.clear();
        plugin.processBlock (buffer, midi);
        PluginProcessorTestPeer::tick (plugin);
    }
    CHECK (std::abs (plugin.engineStateSnapshot().tempo - 130.0) < 0.001);
    CHECK (PluginProcessorTestPeer::hostTempoPending (plugin));

    juce::Thread::sleep (120);
    PluginProcessorTestPeer::tick (plugin);
    CHECK (std::abs (plugin.engineStateSnapshot().tempo - 133.0) < 0.001);
    CHECK_FALSE (PluginProcessorTestPeer::hostTempoPending (plugin));
    plugin.setPlayHead (nullptr);
}

TEST_CASE ("incoming track MIDI notes monitor when pattern recording is off", "[plugin][bridge][midi-input]")
{
    PluginProcessor plugin;
    plugin.prepareToPlay (44100.0, 512);

    REQUIRE (plugin.dispatchUiEngineCommand ("cell", { 1,1,1,1,100,100,1 }));

    juce::AudioBuffer<float> buffer (2, 512);
    juce::MidiBuffer midi;
    midi.addEvent (juce::MidiMessage::noteOn (1, 38, static_cast<juce::uint8> (91)), 0);

    plugin.processBlock (buffer, midi);

    REQUIRE (containsNoteOnWithVelocity (midi, 38, 91));

    const auto engine = plugin.engineStateSnapshot();
    REQUIRE_FALSE (engine.sources[0][2][0].enabled);
}

TEST_CASE ("Recording indicator pulses on transport beats only while armed", "[plugin][bridge][record]")
{
    PluginProcessor plugin;
    FixedPlayHead playHead;
    playHead.setBpm (20.0);
    plugin.setPlayHead (&playHead);
    plugin.prepareToPlay (44100.0, 512);
    juce::AudioBuffer<float> buffer (2, 512);
    juce::MidiBuffer midi;

    CHECK (plugin.getRecordingPulseForUi() == 1.0f);
    plugin.setPatternRecordingEnabled (true, 0);
    CHECK (plugin.getRecordingPulseForUi() == 1.0f);
    for (double beat : { 0.0, 0.5, 1.0, 1.5, 4.0, -0.5 })
    {
        playHead.setPpqPosition (beat);
        plugin.processBlock (buffer, midi);
        const float pulse = plugin.getRecordingPulseForUi();
        if (beat == std::floor (beat))
            CHECK (pulse > 0.9f);
        else
            CHECK (pulse < 0.5f);
        CHECK (pulse >= 0.35f);
    }
    plugin.setPatternRecordingEnabled (false, 0);
    CHECK (plugin.getRecordingPulseForUi() == 1.0f);
    plugin.setPlayHead (nullptr);
    plugin.processBlock (buffer, midi);
    plugin.setPatternRecordingEnabled (true, 0);
    CHECK (plugin.getRecordingPulseForUi() == 1.0f);
}

TEST_CASE ("armed pattern recording captures incoming track MIDI notes", "[plugin][bridge][midi-input][record]")
{
    PluginProcessor plugin;
    FixedPlayHead playHead;
    plugin.setPlayHead (&playHead);
    plugin.prepareToPlay (44100.0, 512);

    REQUIRE (plugin.dispatchUiEngineCommand ("pattern_record_enabled", { 1, 2 }));

    juce::AudioBuffer<float> buffer (2, 512);
    juce::MidiBuffer midi;
    midi.addEvent (juce::MidiMessage::noteOn (1, 38, static_cast<juce::uint8> (91)), 0);

    plugin.processBlock (buffer, midi);

    REQUIRE (containsNoteOnWithVelocity (midi, 38, 91));

    PluginProcessorTestPeer::tick (plugin);

    const auto engine = plugin.engineStateSnapshot();
    REQUIRE (engine.sources[1][2][0].enabled);
    REQUIRE (engine.sources[1][2][0].velocity == 91);
}

TEST_CASE ("armed pattern recording captures qwerty track command at current step", "[plugin][bridge][record]")
{
    PluginProcessor plugin;
    FixedPlayHead playHead;
    plugin.setPlayHead (&playHead);
    plugin.prepareToPlay (44100.0, 512);

    REQUIRE (plugin.dispatchUiEngineCommand ("pattern_record_enabled", { 1, 3 }));

    juce::AudioBuffer<float> buffer (2, 512);
    juce::MidiBuffer midi;
    plugin.processBlock (buffer, midi);

    REQUIRE (plugin.dispatchUiEngineCommand ("pattern_record_track", { 4, 77 }));

    midi.clear();
    plugin.processBlock (buffer, midi);

    const auto engine = plugin.engineStateSnapshot();
    REQUIRE (engine.sources[2][3][0].enabled);
    REQUIRE (engine.sources[2][3][0].velocity == 77);
    REQUIRE (containsNoteOnWithVelocity (midi, 39, 77));
}

TEST_CASE ("armed qwerty recording quantizes late first step to next step", "[plugin][bridge][record]")
{
    PluginProcessor plugin;
    FixedPlayHead playHead;
    playHead.setPpqPosition (0.13);
    plugin.setPlayHead (&playHead);
    plugin.prepareToPlay (44100.0, 512);

    REQUIRE (plugin.dispatchUiEngineCommand ("cell", { 4, 4, 1, 0, 100, 100, 1 }));
    REQUIRE (plugin.dispatchUiEngineCommand ("cell", { 4, 4, 2, 0, 100, 100, 1 }));
    REQUIRE (plugin.dispatchUiEngineCommand ("pattern_record_enabled", { 1, 4 }));

    juce::AudioBuffer<float> buffer (2, 512);
    juce::MidiBuffer midi;
    plugin.processBlock (buffer, midi);

    REQUIRE (plugin.dispatchUiEngineCommand ("pattern_record_track", { 4, 73 }));

    const auto engine = plugin.engineStateSnapshot();
    REQUIRE_FALSE (engine.sources[3][3][0].enabled);
    REQUIRE (engine.sources[3][3][1].enabled);
    REQUIRE (engine.sources[3][3][1].velocity == 73);
}

TEST_CASE ("armed qwerty recording quantizes late last step back to first step", "[plugin][bridge][record]")
{
    PluginProcessor plugin;
    FixedPlayHead playHead;
    playHead.setPpqPosition (3.89);
    plugin.setPlayHead (&playHead);
    plugin.prepareToPlay (44100.0, 512);

    REQUIRE (plugin.dispatchUiEngineCommand ("cell", { 5, 4, 1, 0, 100, 100, 1 }));
    REQUIRE (plugin.dispatchUiEngineCommand ("cell", { 5, 4, 16, 0, 100, 100, 1 }));
    REQUIRE (plugin.dispatchUiEngineCommand ("pattern_record_enabled", { 1, 5 }));

    juce::AudioBuffer<float> buffer (2, 512);
    juce::MidiBuffer midi;
    plugin.processBlock (buffer, midi);

    REQUIRE (plugin.dispatchUiEngineCommand ("pattern_record_track", { 4, 74 }));

    const auto engine = plugin.engineStateSnapshot();
    REQUIRE (engine.sources[4][3][0].enabled);
    REQUIRE (engine.sources[4][3][0].velocity == 74);
    REQUIRE_FALSE (engine.sources[4][3][15].enabled);
}

TEST_CASE ("Unlocked recording retains played timing across audio buffer sizes", "[plugin][record][record-timing]")
{
    const int blockSize = GENERATE (64, 128, 256, 512, 1024);
    PluginProcessor plugin;
    FixedPlayHead playHead;
    plugin.setPlayHead (&playHead);
    plugin.prepareToPlay (48000.0, blockSize);
    plugin.setPatternRecordingQuantized (false);
    plugin.setPatternRecordingEnabled (true, 0);
    constexpr std::array<int, 5> inputSamples { 6337, 11619, 30323, 47521, 95523 };
    int monitored = 0;
    for (int sample = 0, block = 0; sample < 96000; ++block)
    {
        const int size = std::min (block % 2 == 0 ? blockSize : 73, 96000 - sample);
        juce::AudioBuffer<float> buffer (2, size);
        juce::MidiBuffer midi;
        for (size_t hit = 0; hit < inputSamples.size(); ++hit)
            if (inputSamples[hit] >= sample && inputSamples[hit] < sample + size)
                midi.addEvent (juce::MidiMessage::noteOn (1, 36 + static_cast<int> (hit), static_cast<juce::uint8> (90)), inputSamples[hit] - sample);
        playHead.setPpqPosition (static_cast<double> (sample) / 24000.0);
        plugin.processBlock (buffer, midi);
        monitored += countNoteOns (midi);
        PluginProcessorTestPeer::tick (plugin);
        sample += size;
    }
    // Capture monitoring is independent of quantization and does not double-trigger
    // a newly committed early note on the next callback.
    CHECK (monitored == static_cast<int> (inputSamples.size()));
    plugin.setPatternRecordingEnabled (false, 0);
    const auto snapshot = plugin.enginePlaybackSnapshot();
    std::array<int, 5> replaySamples {};
    replaySamples.fill (-1);
    ksh::MidiPlaybackRunner runner;
    runner.prepare (48000.0);
    for (int sample = 0; sample < 96000; sample += blockSize)
    {
        juce::MidiBuffer midi;
        runner.processBlock (snapshot, static_cast<double> (sample) / 24000.0, 120.0, true,
                             std::min (blockSize, 96000 - sample), midi);
        for (const auto event : midi)
            if (event.getMessage().isNoteOn() && sample + event.samplePosition > 0)
            {
                const int channel = event.getMessage().getNoteNumber() - 36;
                if (channel >= 0 && channel < 5)
                    replaySamples[static_cast<size_t> (channel)] = sample + event.samplePosition;
            }
    }
    for (size_t hit = 0; hit < inputSamples.size(); ++hit)
    {
        CAPTURE (blockSize, hit, replaySamples[hit]);
        REQUIRE (replaySamples[hit] >= 0);
        CHECK (std::abs (replaySamples[hit] - inputSamples[hit]) <= 31);
    }
    CHECK (replaySamples == std::array<int, 5> { 6360, 11640, 30300, 47520, 95520 });
    CHECK (snapshot.sources[0][0][1].nudge == 6);
    CHECK (snapshot.sources[0][1][2].nudge == -6);
    CHECK (snapshot.sources[0][4][0].nudge == -8);
}

TEST_CASE ("Pad recording uses the touch timestamp even when dispatch is delayed", "[plugin][record][record-timing]")
{
    PluginProcessor plugin;
    plugin.prepareToPlay (48000.0, 512);
    plugin.setPatternRecordingQuantizeStrength (0);
    plugin.setPatternRecordingEnabled (true, 0);
    PluginProcessorTestPeer::setRecordingClock (plugin, 0.2, 1000.0);
    REQUIRE (plugin.triggerTrackFromUi (0, 93, 1015.0));
    REQUIRE (plugin.takePatternRecordingEdits().cells.size() == 1);
    const auto cell = plugin.editorDocument().sources[0][0][1];
    CHECK (cell.enabled);
    CHECK (cell.velocity == 93);
    CHECK (cell.nudge == -8);
}

TEST_CASE ("Standalone timestamp capture agrees with the keyboard clock before block remapping", "[plugin][record][record-timing]")
{
    const int blockSize = GENERATE (64, 128, 256, 512, 1024);
    const int strength = GENERATE (0, 50, 100);
    PluginProcessor plugin;
    FixedPlayHead playHead;
    plugin.setPlayHead (&playHead);
    plugin.prepareToPlay (48000.0, blockSize);
    plugin.setTimestampedStandaloneMidiInput (true);
    plugin.setPatternRecordingQuantizeStrength (strength);
    plugin.setPatternRecordingEnabled (true, 0);
    PluginProcessorTestPeer::setRecordingClock (plugin, 0.2, 1000.0);
    const auto keyboard = PluginProcessorTestPeer::uiPositionAt (plugin, 0, 0, 1015.0);
    REQUIRE (keyboard.has_value());
    CHECK (keyboard->step == 1);
    CHECK (keyboard->nudge == (strength == 100 ? 0 : strength == 50 ? -4 : -8));
    auto note = juce::MidiMessage::noteOn (1, 36, static_cast<juce::uint8> (93));
    note.setTimeStamp (1.015);
    plugin.captureStandaloneMidiInput (note);
    // Queue decisions survive a mode/offset change before audio or UI catches up.
    plugin.setPatternRecordingQuantized (true);
    plugin.setPatternRecordingOffsetMs (25);
    playHead.setPpqPosition (0.25);
    juce::AudioBuffer<float> buffer (2, blockSize);
    juce::MidiBuffer midi;
    midi.addEvent (note, 0); // JUCE collector representation must not record it a second time.
    plugin.processBlock (buffer, midi);
    PluginProcessorTestPeer::tick (plugin);
    const auto recorded = plugin.editorDocument().sources[0][0][1];
    CHECK (recorded.enabled);
    CHECK (recorded.velocity == 93);
    CHECK (recorded.nudge == keyboard->nudge);
    CHECK (countNoteOns (midi) == 1);
}

TEST_CASE ("Recording timing accounts for swing channel loops and playback direction", "[plugin][record][record-timing]")
{
    const auto mode = GENERATE (ksh::PlaybackMode::normal, ksh::PlaybackMode::reverse,
                                ksh::PlaybackMode::ping_pong, ksh::PlaybackMode::reverse_ping_pong);
    PluginProcessor plugin;
    auto document = plugin.editorDocument();
    document.settings.swing = 50;
    document.settings.swingSubdivisionIndex = 0; // 1x swings alternating grid steps.
    document.settings.sourceSettings[0].playbackModes[0] = mode;
    document.settings.sourceSettings[0].loopRanges[0] = { 3, 4 };
    REQUIRE (plugin.applyEditorDocument (document));
    const auto snapshot = plugin.enginePlaybackSnapshot();
    const auto grid = ksh::patternRecordingGrid (snapshot, 0);
    // Occurrence 1 sounds at 0.3125 PPQ with this swing, so 0.33 is 7% late.
    const auto position = ksh::patternRecordingPosition (grid, 0, 0.33, 0);
    CHECK (position.nudge == 7);
    CHECK (position.step == (mode == ksh::PlaybackMode::reverse || mode == ksh::PlaybackMode::reverse_ping_pong ? 5 : 4));
    CHECK (std::abs (position.onsetPpq - 0.33) < 0.0013);
    const auto half = ksh::patternRecordingPosition (grid, 0, 0.33, 50);
    CHECK (half.nudge == 4);
    const auto locked = ksh::patternRecordingPosition (grid, 0, 0.33, 100);
    CHECK (locked.nudge == 0);

    plugin.setPatternRecordingQuantized (false);
    plugin.setPatternRecordingOffsetMs (-10);
    PluginProcessorTestPeer::setRecordingClock (plugin, 0.005, 2000.0, { true, 0.0, 4.0 });
    const auto wrapped = PluginProcessorTestPeer::uiPositionAt (plugin, 0, 0, 2000.0);
    REQUIRE (wrapped.has_value());
    CHECK (wrapped->nudge == -6); // Calibration advances across the loop seam.
    PluginProcessorTestPeer::setRecordingClock (plugin, 3.99, 3000.0, { true, 0.0, 4.0 });
    plugin.setPatternRecordingOffsetMs (0);
    const auto nextLoop = PluginProcessorTestPeer::uiPositionAt (plugin, 0, 0, 3010.0);
    REQUIRE (nextLoop.has_value());
    CHECK (nextLoop->nudge == 4);
    CHECK_FALSE (PluginProcessorTestPeer::uiPositionAt (plugin, 0, 0, 3300.0).has_value());
    PluginProcessorTestPeer::setRecordingClock (plugin, 0.0, 4000.0, {}, false);
    CHECK_FALSE (PluginProcessorTestPeer::uiPositionAt (plugin, 0, 0, 4010.0).has_value());
}

TEST_CASE ("Captured nudges survive deferred application overwrites undo and saving", "[plugin][record][record-timing][record-undo]")
{
    PluginProcessor plugin;
    FixedPlayHead playHead;
    plugin.setPlayHead (&playHead);
    plugin.prepareToPlay (48000.0, 64);
    REQUIRE (plugin.dispatchUiEngineCommand ("cell", { 1, 1, 2, 1, 72, 100, 1 }));
    REQUIRE (plugin.dispatchUiEngineCommand ("cell_nudge", { 1, 1, 2, -30 }));
    ksh::ui::EditorController controller (plugin);
    const auto before = snapshotEditorDocument (plugin);
    plugin.setPatternRecordingQuantized (false);
    controller.command ("pattern_record_enabled", { 1, 1 });
    juce::AudioBuffer<float> buffer (2, 64);
    for (const auto beat : { 0.27, 4.30 })
    {
        playHead.setPpqPosition (beat);
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::noteOn (1, 36, static_cast<juce::uint8> (95)), 0);
        plugin.processBlock (buffer, midi);
    }
    // Deliberately do not service the message thread until both hits have been captured.
    plugin.setPatternRecordingQuantized (true);
    controller.command ("pattern_record_enabled", { 0, 1 });
    (void) controller.poll();
    const auto recorded = snapshotEditorDocument (plugin);
    CHECK (recorded->sources[0][0][1].nudge == 20);
    CHECK (recorded->sources[0][0][1].velocity == 95);
    controller.undo();
    CHECK (*snapshotEditorDocument (plugin) == *before);
    controller.redo();
    CHECK (*snapshotEditorDocument (plugin) == *recorded);
    const auto saved = plugin.enginePersistenceState().dump();
    PluginProcessor restored;
    REQUIRE (restored.loadStateFromData (saved.data(), static_cast<int> (saved.size())));
    CHECK (*snapshotEditorDocument (restored) == *recorded);
}

TEST_CASE ("Transport seeks invalidate queued and already scheduled recording monitors", "[plugin][record][record-timing]")
{
    const bool queuedBeforeSeek = GENERATE (true, false);
    PluginProcessor plugin;
    FixedPlayHead playHead;
    plugin.setPlayHead (&playHead);
    plugin.prepareToPlay (48000.0, 64);
    REQUIRE (plugin.dispatchUiEngineCommand ("cell", { 1, 1, 2, 1, 100, 100, 1 }));
    plugin.setPatternRecordingEnabled (true, 0);
    juce::AudioBuffer<float> buffer (2, 64);
    juce::MidiBuffer midi;
    plugin.processBlock (buffer, midi);
    PluginProcessorTestPeer::queueRecordingMonitor (plugin, 0.25);
    if (!queuedBeforeSeek)
    {
        playHead.setPpqPosition (64.0 / 24000.0);
        midi.clear();
        plugin.processBlock (buffer, midi);
    }
    const int begin = queuedBeforeSeek ? 64 : 128;
    int notes = 0;
    for (int sample = begin; sample < 6200; sample += 64)
    {
        // Jump exactly one pattern ahead. Its next cell has the same monotonic
        // sample deadline as the old monitor, but belongs to the new transport pass.
        playHead.setPpqPosition (4.0 + static_cast<double> (sample) / 24000.0);
        midi.clear();
        plugin.processBlock (buffer, midi);
        notes += countNoteOns (midi);
    }
    CHECK (notes == 1);
}

TEST_CASE ("Standalone metronome clicks at quarter notes across audio callbacks", "[plugin][metronome]")
{
    const int blockSize = GENERATE (128, 511);
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Standalone);
    PluginProcessor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    REQUIRE (processor.dispatchUiEngineCommand ("channel_cc", { 1, 0, 1, 1 }));
    CHECK_FALSE (processor.isMidiEffect());
    processor.setStandaloneTempoBpm (120.0);
    processor.prepareToPlay (48000.0, blockSize);
    REQUIRE (processor.dispatchUiEngineCommand ("melodic", ksh::MelodicSettings {}.json()));
    processor.setStandaloneMetronomeEnabled (true);
    juce::AudioBuffer<float> audio (2, blockSize);
    juce::MidiBuffer midi;
    processor.processBlock (audio, midi);
    CHECK (audio.hasBeenCleared());
    CHECK (midi.isEmpty());

    processor.setStandaloneTransportPlaying (true);
    std::vector<int> clicks;
    bool wasAudible = false;
    for (int offset = 0; offset < 96500; offset += blockSize)
    {
        processor.processBlock (audio, midi);
        CHECK (std::equal (audio.getReadPointer (0), audio.getReadPointer (0) + blockSize, audio.getReadPointer (1)));
        for (int sample = 0; sample < blockSize; ++sample)
        {
            const float left = audio.getSample (0, sample);
            const bool audible = std::abs (left) > 0.001f;
            if (audible && !wasAudible && (clicks.empty() || offset + sample - clicks.back() > 1000))
                clicks.push_back (offset + sample);
            wasAudible = audible;
        }
        CHECK (midi.isEmpty());
    }
    CHECK (clicks == std::vector<int> { 1, 24001, 48001, 72001, 96001 });
    CHECK (processor.getStandaloneMidiActivity() == 0);
    REQUIRE (processor.auditionTrackFromUi (0));
    processor.setStandaloneMetronomeEnabled (false);
    processor.processBlock (audio, midi);
    CHECK (audio.hasBeenCleared());
    CHECK_FALSE (midi.isEmpty());
    CHECK (processor.getStandaloneMidiActivity() == 1);
}

TEST_CASE ("Standalone metronome settings change the click independently of transport", "[plugin][metronome]")
{
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Standalone);
    PluginProcessor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    processor.setStandaloneTempoBpm (120.0);
    processor.prepareToPlay (48000.0, 256);
    processor.setStandaloneMetronomeEnabled (true);
    juce::AudioBuffer<float> audio (2, 256);
    juce::MidiBuffer midi;
    const auto renderClick = [&]
    {
        processor.setStandaloneTransportPlaying (true);
        processor.processBlock (audio, midi);
        processor.setStandaloneTransportPlaying (false);
        return audio.getSample (0, 10);
    };
    const auto classic = renderClick();
    REQUIRE (std::abs (classic) > 0.01f);
    processor.setMetronomeVolume (50);
    CHECK (renderClick() == Catch::Approx (classic * 0.5f));
    processor.setMetronomeVolume (0);
    CHECK (renderClick() == Catch::Approx (0.0f));
    processor.setMetronomeVolume (100);
    processor.setMetronomePitch (1);
    CHECK (renderClick() != Catch::Approx (classic));
    processor.setMetronomePitch (0);
    processor.setMetronomeSound (PluginProcessor::MetronomeSound::wood);
    const auto wood = renderClick();
    CHECK (wood != Catch::Approx (classic));
    processor.setMetronomeSound (PluginProcessor::MetronomeSound::claves);
    CHECK (renderClick() != Catch::Approx (wood));
    CHECK (processor.isStandaloneMetronomeEnabled());
}

TEST_CASE ("Standalone MIDI discovery excludes its virtual output and preserves external input choices", "[plugin][standalone-midi][realtime]")
{
    const juce::MidiDeviceInfo output { "KSH Output", "ksh-source" };
    const juce::MidiDeviceInfo keyboard { "USB keyboard", "keyboard" };
    const juce::MidiDeviceInfo app { "External controller", "controller" };
    juce::Array<juce::MidiDeviceInfo> previous;
    std::map<juce::String, bool> enabled;
    enabled[output.identifier] = true; // Simulate a restored setting that would feed back.
    const auto reconcile = [&] (const juce::Array<juce::MidiDeviceInfo>& available, bool autoOpen = true)
    {
        ksh::updateStandaloneMidiInputs (available, previous, output, autoOpen,
                                         [&] (const juce::String& id, bool value) { enabled[id] = value; });
    };
    reconcile ({ keyboard, output });
    CHECK (enabled[keyboard.identifier]);
    CHECK_FALSE (enabled[output.identifier]);
    enabled[keyboard.identifier] = false; // The user disables this controller.
    enabled[output.identifier] = true;    // Even a manual enable cannot persist for KSH Output.
    reconcile ({ keyboard, output, app });
    CHECK_FALSE (enabled[keyboard.identifier]);
    CHECK_FALSE (enabled[output.identifier]);
    CHECK (enabled[app.identifier]);
    reconcile ({ output, app });
    CHECK_FALSE (enabled[keyboard.identifier]);
    reconcile ({ keyboard, output, app });
    CHECK (enabled[keyboard.identifier]); // Reconnected hardware follows auto-open policy.
    previous.clear();
    enabled.clear();
    enabled[output.identifier] = true;
    reconcile ({ keyboard, output }, false);
    CHECK_FALSE (enabled[output.identifier]);
    CHECK (enabled.count (keyboard.identifier) == 0); // Desktop/manual input mode stays manual.
}

TEST_CASE ("Standalone MIDI input guard breaks note and controller feedback without filtering external performances", "[plugin][standalone-midi][realtime]")
{
    const juce::MidiDeviceInfo output { "KSH Output", "ksh-source" };
    CHECK (ksh::isStandaloneMidiOutputSource ({ "Renamed source", "ksh-source" }, output));
    CHECK (ksh::isStandaloneMidiOutputSource ({ "KSH Output", "another-ksh-instance" }, output));
    CHECK_FALSE (ksh::isStandaloneMidiOutputSource ({ "Keyboard", "keyboard" }, output));
    CHECK_FALSE (ksh::isStandaloneMidiOutputSource ({ "KSH Output controller", "keyboard" }, output));
    CHECK_FALSE (ksh::isStandaloneMidiOutputSource ({ "Keyboard", "keyboard" }, {}));
    PluginProcessor plugin;
    plugin.prepareToPlay (48000.0, 64);
    juce::MidiBuffer incoming;
    const auto receive = [&] (const juce::MidiDeviceInfo& source, const juce::MidiMessage& message)
    {
        // The holder applies the same guard before both player forwarding and recording capture.
        if (!ksh::isStandaloneMidiOutputSource (source, output))
            incoming.addEvent (message, 0);
    };
    const juce::MidiDeviceInfo keyboard { "Keyboard", "keyboard" };
    receive (keyboard, juce::MidiMessage::noteOn (1, 60, static_cast<juce::uint8> (100)));
    receive (keyboard, juce::MidiMessage::controllerEvent (1, 7, 96));
    receive (keyboard, juce::MidiMessage::noteOff (1, 60));
    juce::AudioBuffer<float> audio (2, 64);
    plugin.processBlock (audio, incoming);
    REQUIRE (incoming.getNumEvents() == 3);
    for (const auto event : incoming)
        receive (output, event.getMessage());
    // Self-generated events add nothing to the input stream, including note-offs/CC.
    CHECK (incoming.getNumEvents() == 3);
    incoming.clear();
    plugin.processBlock (audio, incoming);
    CHECK (incoming.isEmpty());
}

TEST_CASE ("Standalone MIDI Thru is opt-in while playback and input recording stay active", "[plugin][standalone-midi][realtime]")
{
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Standalone);
    PluginProcessor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    for (int track = 1; track <= 2; ++track)
        REQUIRE (processor.dispatchUiEngineCommand ("channel_cc", { track, 0, 1, 1 }));
    // A Note track may share a pitch with the first eight drum slots.
    const int pitch = GENERATE (38, 58);
    const size_t destination = pitch == 38 ? 2 : 1;
    REQUIRE_FALSE (processor.isStandaloneMidiThruEnabled());
    REQUIRE (processor.dispatchUiEngineCommand ("channel_note", { 2, pitch }));
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 1, 1, 97 }));
    processor.prepareToPlay (48000.0, 64);
    processor.setStandaloneTransportPlaying (true);
    processor.setPatternRecordingEnabled (true, 0);
    juce::AudioBuffer<float> audio (2, 64);
    juce::MidiBuffer midi;

    midi.addEvent (juce::MidiMessage::noteOn (1, pitch, static_cast<juce::uint8> (81)), 5);
    midi.addEvent (juce::MidiMessage::midiClock(), 9);
    processor.processBlock (audio, midi);
    REQUIRE (countNoteOns (midi) == 1);
    CHECK (containsNoteOn (midi, 36));
    for (const auto event : midi)
        CHECK_FALSE (event.getMessage().isMidiClock());
    PluginProcessorTestPeer::tick (processor);
    const auto recorded = processor.engineStateSnapshot();
    CHECK (recorded.sources[0][destination][0].enabled);
    CHECK (recorded.sources[0][destination][0].velocity == 81);

    CHECK_FALSE (recorded.sources[0][3 - destination][0].enabled);
    processor.setStandaloneMidiThru (true);
    midi.clear();
    midi.addEvent (juce::MidiMessage::noteOn (1, 60, static_cast<juce::uint8> (90)), 10);
    midi.addEvent (juce::MidiMessage::midiStart(), 11);
    midi.addEvent (juce::MidiMessage::midiClock(), 12);
    midi.addEvent (juce::MidiMessage::controllerEvent (1, 64, 127), 13);
    processor.processBlock (audio, midi);
    REQUIRE (midi.getNumEvents() == 4);
    CHECK (containsNoteOn (midi, 60));

    processor.setStandaloneMidiThru (false);
    midi.clear();
    midi.addEvent (juce::MidiMessage::midiClock(), 0);
    processor.processBlock (audio, midi);
    REQUIRE (midi.getNumEvents() == 3);
    CHECK (containsNoteOff (midi, 60));
    auto event = midi.begin();
    CHECK ((*event).getMessage().isSustainPedalOff());
    std::advance (event, 2);
    CHECK ((*event).getMessage().isMidiStop());

    midi.clear();
    midi.addEvent (juce::MidiMessage::midiClock(), 0);
    processor.processBlockBypassed (audio, midi);
    for (const auto bypassedEvent : midi)
        CHECK_FALSE (bypassedEvent.getMessage().isMidiClock());
}

TEST_CASE ("Network MIDI destination listed by JUCE is not duplicated beside the native route", "[plugin][standalone-midi]")
{
    const juce::MidiDeviceInfo usb { "USB MIDI", "usb" };
    const auto listed = ksh::withoutStandaloneNetworkDestination ({ usb, { "Network Session 1", "1 2" } }, "1 2");
    REQUIRE (listed.size() == 1);
    CHECK (listed[0] == usb);
    const auto missing = ksh::withoutStandaloneNetworkDestination ({ usb }, {});
    REQUIRE (missing.size() == 1);
    CHECK (missing[0] == usb);
}

TEST_CASE ("Sound tracks render independent one shots without sending MIDI", "[plugin][sound]")
{
    using S = ksh::TrackSound;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Standalone);
    PluginProcessor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    processor.setStandaloneMetronomeEnabled (false);
    constexpr int frames = 8192;
    processor.prepareToPlay (48000, frames);
    juce::AudioBuffer<float> audio (2, frames);
    juce::MidiBuffer midi;
    const auto set = [&] (int track, int id, int value)
    {
        REQUIRE (processor.dispatchUiEngineCommand ("channel_sound", { track, id, value }));
    };
    set (1, S::module, 0);
    set (1, S::pan, -100);
    set (2, S::module, 0);
    set (2, S::pan, 100);
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 1, 1, 100 }));
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 2, 1, 1, 50 }));
    processor.setStandaloneTransportPlaying (true);
    processor.processBlock (audio, midi);
    REQUIRE (countNoteOns (midi) == 0);
    REQUIRE (audio.getMagnitude (0, 0, frames) > 0.01f);
    CHECK (audio.getMagnitude (0, 0, frames) == Catch::Approx (2 * audio.getMagnitude (1, 0, frames)));
    processor.setStandaloneTransportPlaying (false);
    processor.processBlock (audio, midi);
    for (int module = 0; module < 4; ++module)
    {
        set (1, S::module, module);
        set (2, S::module, module);
        set (2, S::pan, 100);
        set (2, S::sample, 0);
        set (1, S::sample, 0);
        for (int track : { 1, 2 })
            set (track, S::drive, 100);
        processor.prepareToPlay (48000, frames);
        processor.setStandaloneTransportPlaying (true);
        midi.clear();
        processor.processBlock (audio, midi);
        REQUIRE (audio.getMagnitude (0, 0, frames) > 0.001f);
        CHECK (audio.getMagnitude (0, 0, frames) == Catch::Approx (2 * audio.getMagnitude (1, 0, frames)));
        processor.setStandaloneTransportPlaying (false);
        processor.processBlock (audio, midi);
        for (int track : { 1, 2 })
            set (track, S::drive, 0);
        const int endSlot = module == 3 ? S::kitSize : module + 1;
        for (int sample = 0; sample < S::kitCount; ++sample)
        {
            for (int slot = module; slot < endSlot; ++slot)
            {
                CAPTURE (module, sample, slot);
                processor.prepareToPlay (48000, frames);
                set (slot + 1, S::module, module);
                set (slot + 1, S::pan, -100);
                set (slot + 1, S::sample, S::kitSample (sample, slot));
                REQUIRE (processor.auditionTrackFromUi (slot));
                midi.clear();
                processor.processBlock (audio, midi);
                CHECK (countNoteOns (midi) == 0);
                // A live audition can start on the final frame of the first callback.
                auto peak = audio.getMagnitude (0, 0, frames);
                CHECK (audio.getMagnitude (1, 0, frames) == 0.0f);
                midi.clear();
                processor.processBlock (audio, midi);
                CHECK (countNoteOns (midi) == 0);
                CHECK (std::max (peak, audio.getMagnitude (0, 0, frames)) > 0.001f);
                CHECK (audio.getMagnitude (1, 0, frames) == 0.0f);
            }
        }
    }
    set (1, S::sample, 19); // Any FX track can load the final sound in kit D.
    set (1, S::tune, -12);
    set (1, S::decay, 37);
    set (1, S::filter, -40);
    set (1, S::filterType, 5);
    set (1, S::filterEnv, -67);
    set (1, S::filterTime, 4);
    set (1, S::resonance, 100);
    set (1, S::decaySlope, 3);
    set (1, S::drive, 15);
    set (1, S::reverb, 33);
    set (1, S::reverbType, 2);
    set (1, S::driveType, 3);
    set (1, S::delay, 40);
    set (1, S::division, 4);
    set (1, S::delayFeedback, 3);
    set (1, S::volume, 55);
    set (1, S::module, 1);
    set (1, S::sample, 2);
    REQUIRE (processor.dispatchUiEngineCommand ("channel_cc", { 1, 1, 42, 2 }));
    juce::MemoryBlock saved;
    processor.getStateInformation (saved);
    set (1, S::module, 0);
    processor.setStateInformation (saved.getData(), static_cast<int> (saved.getSize()));
    const auto restored = processor.editorDocument().settings.channels[0];
    CHECK (restored.controller);
    CHECK_FALSE (restored.sound.enabled);
    CHECK (restored.sound.selected == 1);
    CHECK (restored.sound.current().sampleIndex == 2);
    CHECK (restored.sound.patches[3] == S::Patch { 19, -40, 15, -12, 37, -67 });
    CHECK (restored.sound.room == 33);
    CHECK (restored.sound.reverbMode == 2);
    CHECK (restored.sound.filterMode == 5);
    CHECK (restored.sound.slope == 3);
    CHECK (restored.sound.resonanceTenths == 1000);
    CHECK (restored.sound.driveMode == 3);
    CHECK (restored.sound.echo == 40);
    CHECK (restored.sound.sync == 4);
    CHECK (restored.sound.feedbackMode == 3);
    CHECK (restored.sound.filterTimeIndex == 4);
    CHECK (restored.sound.level == 55);
    CHECK (restored.sound.balance == -100);
}

TEST_CASE ("Drum tracks limit overlapping hits after effects and pan before summing", "[plugin][sound]")
{
    using S = ksh::TrackSound;
    ksh::SoundEngine synth;
    synth.prepare (48000);
    auto state = std::make_unique<ksh::PlaybackSnapshot>();
    for (int tracks : { 1, 2 })
    {
        synth.reset();
        juce::AudioBuffer<float> audio (2, 24000);
        audio.clear();
        ksh::SoundEngine::Block block (synth, audio, *state, 120);
        for (int i = 0; i < tracks; ++i)
        {
            auto& sound = state->channels[static_cast<size_t> (i)].sound;
            sound.set (S::module, 0);
            sound.set (S::volume, 100);
            sound.set (S::pan, -60);
            sound.set (S::delay, 100);
            sound.set (S::reverb, 100);
            for (int hit = 0; hit < 12; ++hit) block.triggerSound (i, 0, 127);
        }
        block.finish();
        const auto peaks = synth.takeActivity (0).peaks;
        CHECK (peaks[0] == Catch::Approx (0.9885531f).margin (0.00001f));
        CHECK (peaks[1] == Catch::Approx (0.5f * peaks[0]));
        CHECK (audio.getMagnitude (0, 0, audio.getNumSamples()) == Catch::Approx (peaks[0] * static_cast<float> (tracks)));
    }
}

TEST_CASE ("Silent instruments sleep between hits without dropping delayed repeats", "[sound][idle]")
{
    using S = ksh::TrackSound;
    using P = ksh::MelodicPatch;
    const bool melodic = GENERATE (false, true);
    constexpr int frames = 480;
    ksh::SoundEngine drums;
    ksh::MelodicSynth synth;
    drums.prepare (48000);
    synth.prepare (48000);
    auto state = std::make_unique<ksh::PlaybackSnapshot>();
    auto& sound = state->channels[0].sound;
    sound.set (S::module, 0);
    sound.set (S::decay, 0);
    sound.set (S::delay, 100);
    sound.sync = 5;
    sound.feedbackMode = 0;
    ksh::MelodicSettings settings { true, {} };
    auto& patch = settings.patch.values;
    patch[P::release] = patch[P::delayFeedback] = 0;
    patch[P::delay] = 100;
    patch[P::division] = 5;
    juce::AudioBuffer<float> audio (2, frames);
    const auto render = [&] (bool hit = false)
    {
        audio.clear();
        ksh::SoundEngine::Block block (drums, audio, *state, 20);
        juce::MidiBuffer live, notes;
        if (hit && melodic)
        {
            live.addEvent (juce::MidiMessage::noteOn (1, 64, 1.0f), 120);
            live.addEvent (juce::MidiMessage::noteOff (1, 64), 375);
        }
        if (hit && !melodic) block.triggerSound (0, 120, 120);
        block.finishTracks (false);
        synth.render (audio, settings, notes, live, false, 20);
        block.finish();
    };
    render();
    CHECK (audio.hasBeenCleared());
    render (true);
    REQUIRE (audio.getMagnitude (120, frames - 120) > 0.001f);
    for (int i = 1; i < 300; ++i) render();
    CHECK (audio.getMagnitude (0, frames) < 1.0e-7f);
    render();
    CHECK (audio.getMagnitude (120, frames - 120) > 0.001f);
    for (int i = 0; i < 310; ++i) render();
    CHECK (audio.hasBeenCleared());
    render (true);
    CHECK (audio.getMagnitude (0, 120) == 0.0f);
    CHECK (audio.getMagnitude (120, frames - 120) > 0.001f);
}

TEST_CASE ("Sound delay follows tempo and effects stay on the assigned track", "[plugin][sound]")
{
    using S = ksh::TrackSound;
    ksh::SoundEngine synth;
    synth.prepare (48000);
    auto state = std::make_unique<ksh::PlaybackSnapshot>();
    auto& sound = state->channels[0].sound;
    sound.set (S::module, 0);
    sound.set (S::pan, -100);
    const auto render = [&] (double bpm)
    {
        synth.reset();
        juce::AudioBuffer<float> audio (2, 32000);
        audio.clear();
        ksh::SoundEngine::Block block (synth, audio, *state, bpm);
        block.triggerSound (0, 37, 127);
        block.finish();
        const auto activity = synth.takeActivity (0);
        CHECK (activity.noteOn);
        CHECK (activity.peaks[0] == Catch::Approx (audio.getMagnitude (0, 0, 32000)));
        CHECK (activity.peaks[1] == 0.0f);
        CHECK_FALSE (synth.takeActivity (1).noteOn);
        CHECK_FALSE (synth.takeActivity (0).noteOn);
        CHECK (synth.takeActivity (0).peaks[0] == 0.0f);
        CHECK (audio.getMagnitude (1, 0, 32000) == 0.0f);
        CHECK (audio.getMagnitude (0, 0, 37) == 0.0f);
        return audio;
    };
    const auto dry = render (120);
    sound.set (S::tune, 12);
    const auto fast = render (120);
    sound.set (S::tune, -12);
    const auto slow = render (120);
    for (int i : { 10, 55, 200, 997, 1800 })
    {
        CHECK (fast.getSample (0, 37 + i) == Catch::Approx (dry.getSample (0, 37 + 2 * i)));
        CHECK (slow.getSample (0, 37 + 2 * i) == Catch::Approx (dry.getSample (0, 37 + i)));
    }
    sound.set (S::tune, 0);
    sound.set (S::decay, 0);
    const auto shortHit = render (120);
    CHECK (shortHit.getSample (0, 37 + 192) == Catch::Approx (0.25f * dry.getSample (0, 37 + 192)).margin (1.0e-6));
    CHECK (shortHit.getMagnitude (0, 37 + 385, 5000) == 0.0f);
    CHECK (dry.getMagnitude (0, 37 + 385, 5000) > 0.01f);
    for (int mode = 0; mode < 4; ++mode)
    {
        sound.set (S::delay, 100);
        sound.set (S::delayFeedback, mode);
        const auto repeats = render (120);
        constexpr std::array ratios { 0.0f, 0.325f, 0.65f, 0.8775f };
        CHECK (repeats.getMagnitude (0, 24000, 1000) / repeats.getMagnitude (0, 12000, 1000)
               == Catch::Approx (ratios[static_cast<size_t> (mode)]));
    }
    sound.set (S::delayFeedback, 2);
    sound.set (S::decay, 100);
    sound.set (S::delay, 100);
    for (const int bpm : { 60, 120 })
    {
        auto wet = render (bpm);
        wet.addFrom (0, 0, dry, 0, 0, 32000, -1.0f);
        const int lag = 48000 * 30 / bpm;
        CHECK (wet.getMagnitude (0, 0, lag) == 0.0f);
        CHECK (wet.getMagnitude (0, lag, 6000) == Catch::Approx (dry.getMagnitude (0, 0, 6000)));
    }
    sound.set (S::decay, 0);
    for (int amount : { 10, 50, 100 })
    {
        sound.set (S::delay, amount);
        const auto repeats = render (120);
        const auto peak = shortHit.getMagnitude (0, 0, 1000);
        const auto first = repeats.getMagnitude (0, 12000, 1000);
        CHECK (first == Catch::Approx (peak * amount / 100.0f));
        const auto feedback = repeats.getMagnitude (0, 24000, 1000) / first;
        CHECK (feedback == Catch::Approx (amount == 10 ? 0.056 : amount == 50 ? 0.30 : 0.65));
    }
    sound.set (S::decay, 100);
    sound.set (S::delay, 0);
    for (const auto id : { S::reverb, S::filter, S::drive })
    {
        sound.set (id, 80);
        auto wet = render (120);
        wet.addFrom (0, 0, dry, 0, 0, 32000, -1.0f);
        CHECK (wet.getMagnitude (0, 0, 32000) > 0.001f);
        if (id != S::filter)
        {
            const auto type = id == S::drive ? S::driveType : S::reverbType;
            auto previous = render (120);
            for (int mode = 1; mode <= (id == S::drive ? S::bitcrusher : 2); ++mode)
            {
                sound.set (type, mode);
                auto next = render (120);
                previous.addFrom (0, 0, next, 0, 0, 32000, -1.0f);
                CHECK (previous.getMagnitude (0, 0, 32000) > 0.001f);
                previous = std::move (next);
            }
        }
        sound.set (id, 0);
    }
}

TEST_CASE ("Capture launches the first module hit while the previous pad rings out", "[plugin][jam][sound]")
{
    using S = ksh::TrackSound;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Standalone);
    PluginProcessor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    processor.setStandaloneMetronomeEnabled (false);
    constexpr int frames = 512;
    processor.prepareToPlay (48000, frames);
    for (int track : { 1, 2 })
    {
        REQUIRE (processor.dispatchUiEngineCommand ("channel_sound", { track, S::module, 0 }));
        REQUIRE (processor.dispatchUiEngineCommand ("channel_sound", { track, S::pan, track == 1 ? -100 : 100 }));
    }
    auto controller = std::make_unique<ksh::ui::EditorController> (processor);
    juce::AudioBuffer<float> audio (2, frames);
    juce::MidiBuffer midi;
    REQUIRE (processor.startJamCapture());
    REQUIRE (processor.triggerTrackFromUi (0, 115));
    const auto start = PluginProcessorTestPeer::jamFirstHitTime (processor);
    for (int i = 0; i < 100; ++i)
        processor.processBlock (audio, midi);
    REQUIRE (processor.auditionTrackFromUi (1));
    processor.processBlock (audio, midi);
    processor.processBlock (audio, midi);
    REQUIRE (processor.takeSoundActivity (1).noteOn);
    processor.takeSoundActivity (0);
    processor.takeMasterPeaks();
    const auto take = processor.finishJamCapture (start + 2000.0);
    REQUIRE (take);
    REQUIRE (controller->applyJamTake (*take, 0, processor.getUiBridge().getDocumentEpoch()));
    processor.processBlock (audio, midi);
    CHECK (processor.takeSoundActivity (0).noteOn);
    CHECK_FALSE (processor.takeSoundActivity (1).noteOn);
    const auto peaks = processor.takeMasterPeaks();
    for (int ch : { 0, 1 })
    {
        CHECK (audio.getMagnitude (ch, 0, frames) > 0.001f);
        CHECK (peaks[static_cast<size_t> (ch)] == Catch::Approx (audio.getMagnitude (ch, 0, frames)));
    }
    processor.setMasterLevel (0);
    processor.processBlock (audio, midi);
    processor.processBlock (audio, midi);
    CHECK (audio.getMagnitude (0, frames) == 0.0f);
    CHECK_FALSE (processor.takeSoundActivity (0).noteOn);
}

TEST_CASE ("Melodic plays generated VST3 notes without consuming MIDI", "[melodic][sound]")
{
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_VST3);
    PluginProcessor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    REQUIRE (processor.hasSoundOutput());
    FixedPlayHead head;
    processor.setPlayHead (&head);
    processor.prepareToPlay (48000, 512);
    for (int track = 1; track <= 2; ++track)
    {
        REQUIRE (processor.dispatchUiEngineCommand ("channel_cc", { track, 0, 1, 1 }));
        REQUIRE (processor.dispatchUiEngineCommand ("channel_note", { track, 60 + track }));
        REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, track, 1, 1, 100, 100, 1 }));
    }
    auto original = processor.enginePersistenceState();
    REQUIRE (original.at ("melodic").at ("enabled") == true);
    original.erase ("melodic"); // Exercise migration from a project without a synth.
    ksh::MelodicSettings settings { true, {} };
    settings.patch.values[0] = 87;
    REQUIRE (processor.dispatchUiEngineCommand ("melodic", settings.json()));
    juce::AudioBuffer<float> audio (2, 512);
    juce::MidiBuffer midi;
    processor.processBlock (audio, midi);
    CHECK (containsNoteOn (midi, 61));
    CHECK (containsNoteOn (midi, 62));
    CHECK (audio.getMagnitude (0, 512) > 0.001f);
    const auto project = processor.enginePersistenceState();
    REQUIRE (project.at ("melodic") == settings.json());
    auto bad = project;
    bad["melodic"]["patch"][0] = 101;
    CHECK_FALSE (processor.applyPersistenceFromUi (bad));
    REQUIRE (processor.applyPersistenceFromUi (original));
    CHECK_FALSE (processor.enginePersistenceState().contains ("melodic"));
    REQUIRE (processor.applyPersistenceFromUi (project));
    CHECK (processor.enginePersistenceState().at ("melodic") == settings.json());
    processor.setPlayHead (nullptr);
}

TEST_CASE ("Live desktop drum keys take priority without doubling the synth", "[live-drums][sound]")
{
    using AP = juce::AudioProcessor;
    AP::setTypeOfNextNewPlugin (AP::wrapperType_Standalone);
    PluginProcessor processor;
    AP::setTypeOfNextNewPlugin (AP::wrapperType_Undefined);
    processor.prepareToPlay (48000, 512);
    const bool thru = GENERATE (false, true);
    processor.setStandaloneMidiThru (thru);
    juce::AudioBuffer<float> audio (2, 512);
    juce::MidiBuffer midi;
    for (int i = 0; i < 8; ++i)
        midi.addEvent (juce::MidiMessage::noteOn (1, 36 + i, 0.9f), 100 + i * 40);
    processor.processBlock (audio, midi);
    CHECK (audio.getMagnitude (0, 100) < 1.0e-7f);
    CHECK (audio.getMagnitude (100, 412) > 0.001f);
    for (int i = 0; i < 8; ++i)
    {
        CHECK (processor.takeSoundActivity (static_cast<size_t> (i)).noteOn);
        CHECK (containsNoteOn (midi, 36 + i) == thru);
    }
    CHECK_FALSE (processor.takeMelodicHit());
    REQUIRE (processor.dispatchUiEngineCommand ("channel_cc", { 2, 0, 1, 1 }));
    midi.clear();
    midi.addEvent (juce::MidiMessage::noteOn (1, 37, 0.9f), 0);
    processor.processBlock (audio, midi);
    CHECK_FALSE (processor.takeSoundActivity (1).noteOn);
    CHECK (processor.takeMelodicHit());
}

TEST_CASE ("Melodic plays live while stopped with MIDI thru off and respects event offsets", "[melodic][sound]")
{
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Standalone);
    PluginProcessor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    processor.prepareToPlay (48000, 512);
    processor.setStandaloneMidiThru (false);
    ksh::MelodicSettings settings { true, {} };
    REQUIRE (processor.dispatchUiEngineCommand ("melodic", settings.json()));
    juce::AudioBuffer<float> audio (2, 512);
    juce::MidiBuffer midi;
    midi.addEvent (juce::MidiMessage::noteOn (1, 64, 1.0f), 200);
    processor.processBlock (audio, midi);
    CHECK_FALSE (containsNoteOn (midi, 64));
    CHECK (audio.getMagnitude (0, 200) < 1.0e-7f);
    CHECK (audio.getMagnitude (200, 312) > 0.001f);
    settings.enabled = false;
    REQUIRE (processor.dispatchUiEngineCommand ("melodic", settings.json()));
    midi.clear();
    processor.processBlock (audio, midi);
    CHECK (audio.getMagnitude (0, 512) < 1.0e-7f);
}

TEST_CASE ("Melodic separates held live notes from generated gates and CC tracks", "[melodic][sound]")
{
    ksh::MelodicSynth synth;
    synth.prepare (48000);
    ksh::MelodicSettings settings { true, {} };
    settings.patch.values[ksh::MelodicPatch::release] = 0;
    juce::AudioBuffer<float> audio (2, 512);
    juce::MidiBuffer live, out;
    live.addEvent (juce::MidiMessage::noteOn (1, 4, 1.0f), 0);
    live.addEvent (juce::MidiMessage::noteOn (1, 65, 1.0f), 0);
    out.addEvent (juce::MidiMessage::noteOn (1, 65, 1.0f), 0);
    out.addEvent (juce::MidiMessage::noteOn (1, 65, 1.0f), 0);
    out.addEvent (juce::MidiMessage::noteOff (1, 65), 60);
    out.addEvent (juce::MidiMessage::allSoundOff (1), 100);
    audio.clear();
    synth.render (audio, settings, out, live, true);
    CHECK (audio.getMagnitude (250, 250) > 0.001f);
    live.clear();
    live.addEvent (juce::MidiMessage::noteOff (1, 65), 0);
    audio.clear();
    synth.render (audio, settings, live, live, true);
    CHECK (audio.getMagnitude (250, 250) < 1.0e-7f);
}

TEST_CASE ("Bitcrusher holds quantized samples at a rate independent of the host", "[sound][melodic]")
{
    ksh::soundEffects::Drive effect;
    constexpr auto mode = ksh::TrackSound::bitcrusher;
    for (const int rate : { 48000, 96000 })
    {
        CHECK (juce::exactlyEqual (effect.process (0.123f, 0, mode, rate), 0.123f));
        // At full drive the held signal has a step of 1/12 and a 10% dry path.
        CHECK (effect.process (0.14f, 10, mode, rate) == Catch::Approx (0.164f));
        for (int i = 1; i < rate / 1500; ++i)
            CHECK (effect.process (0, 10, mode, rate) == Catch::Approx (0.15f));
        CHECK (effect.process (0, 10, mode, rate) == 0.0f);
        CHECK (effect.process (0, 2, 1, rate) == 0.0f);
        CHECK (effect.process (-0.14f, 10, mode, rate) == Catch::Approx (-0.164f));
    }
}

TEST_CASE ("The three Melodic macros are independently lockable", "[melodic][locks]")
{
    using P = ksh::MelodicPatch;
    P patch;
    ksh::SoundLocks locks {};
    locks[0] = 101;
    locks[1] = 76;
    locks[11] = 1;
    ksh::MelodicRack::apply (patch, locks);
    CHECK (patch.values[P::impact] == 100);
    CHECK (patch.values[P::material] == 75);
    CHECK (patch.values[P::motion] == -100);
    CHECK (P::parse (patch.values) == patch);
    auto previous = nlohmann::json (patch.values);
    // The 29-field legacy layout predates Glide, Voice and Portamento.
    previous.erase (previous.begin() + 27, previous.end());
    previous[2] = 0;
    previous.insert (previous.begin() + 24, { 100, 0 });
    CHECK (P::parse (previous) == patch);
    previous[2] = previous[25] = 100;
    CHECK (P::parse (previous) == patch);
    for (auto key : { P::material, P::impact, P::motion })
    {
        auto invalid = patch.values;
        invalid[key] = 101;
        CHECK_FALSE (P::parse (invalid));
    }
}

TEST_CASE ("Melodic Material colours the note and Motion moves brightness across its attack", "[melodic][sound]")
{
    using P = ksh::MelodicPatch;
    ksh::MelodicSynth synth;
    synth.prepare (48000);
    juce::AudioBuffer<float> audio (2, 14400);
    juce::MidiBuffer notes;
    notes.addEvent (juce::MidiMessage::noteOn (1, 57, 1.0f), 0);
    ksh::MelodicSettings settings { true, {} };
    const auto render = [&] (int material, int motion)
    {
        synth.reset();
        audio.clear();
        settings.patch.values[P::material] = material;
        settings.patch.values[P::motion] = motion;
        synth.render (audio, settings, notes, {}, false);
        REQUIRE (audio.getMagnitude (0, audio.getNumSamples()) < 1.0f);
    };
    // RMS of the first difference relative to the signal weights high
    // frequencies more heavily, independent of the amp envelope and level.
    const auto brightness = [&] (int start)
    {
        const auto* samples = audio.getReadPointer (0, start);
        double energy = 0, slope = 0;
        for (int i = 1; i < 2000; ++i)
        {
            const double delta = samples[i] - samples[i - 1];
            slope += delta * delta;
            energy += samples[i] * samples[i];
        }
        REQUIRE (energy > 1.0e-6);
        return std::sqrt (slope / energy);
    };
    render (0, 0);
    const auto pure = brightness (0);
    render (100, 0);
    CHECK (brightness (0) > 2 * pure);
    // A3 should keep its octave at 440 Hz through the upper half of Material.
    for (int material : { 65, 75, 85, 95, 100 })
    {
        CAPTURE (material);
        render (material, 0);
        const auto energyAt = [&] (double hz)
        {
            double real = 0, imag = 0;
            for (int i = 0; i < 4800; ++i)
            {
                const double angle = juce::MathConstants<double>::twoPi * hz * i / 48000;
                real += audio.getSample (0, i) * std::cos (angle);
                imag += audio.getSample (0, i) * std::sin (angle);
            }
            return real * real + imag * imag;
        };
        CHECK (energyAt (440) > 4 * energyAt (606));
    }
    for (int material : { 0, 50, 100 })
    {
        CAPTURE (material);
        render (material, -100);
        const auto brightAttack = brightness (0);
        const auto softTail = brightness (11000);
        render (material, 100);
        CHECK (brightness (0) < brightAttack);
        CHECK (brightness (11000) > 1.5 * softTail);
    }
}

TEST_CASE ("Melodic stays bounded through a full voice bank and repeated XY changes", "[melodic][sound]")
{
    ksh::MelodicSynth synth;
    synth.prepare (44100);
    ksh::MelodicSettings settings { true, {} };
    juce::AudioBuffer<float> audio (2, 512);
    juce::MidiBuffer live, out;
    for (int note = 20; note < 68; ++note)
        out.addEvent (juce::MidiMessage::noteOn (1, note, 1.0f), note);
    for (int block = 0; block < 16; ++block)
    {
        settings.patch.values[ksh::MelodicPatch::tilt] = (block % 2) * 100;
        settings.patch.values[ksh::MelodicPatch::focus] = ((block / 2) % 2) * 100;
        audio.clear();
        synth.render (audio, settings, out, live, false);
        out.clear();
        REQUIRE (audio.getMagnitude (0, 512) > 0.001f);
        CAPTURE (block, audio.getMagnitude (0, 512));
        for (int ch = 0; ch < 2; ++ch)
            CHECK (std::all_of (audio.getReadPointer (ch), audio.getReadPointer (ch) + 512,
                                [] (float sample) { return std::isfinite (sample) && std::abs (sample) <= 1; }));
    }
}

TEST_CASE ("Melodic Classic resonance rings at the cutoff and leaves the centre bypassed", "[melodic][sound]")
{
    using P = ksh::MelodicPatch;
    ksh::MelodicSynth synth;
    synth.prepare (48000);
    ksh::MelodicSettings settings { true, {} };
    auto& p = settings.patch.values;
    p[P::material] = 0;
    p[P::impact] = 95;
    juce::MidiBuffer notes;
    notes.addEvent (juce::MidiMessage::noteOn (1, 69, 0.2f), 0);
    juce::AudioBuffer<float> audio (2, 9600);
    const auto render = [&] (int filter, int resonance)
    {
        synth.reset();
        audio.clear();
        p[P::filter] = filter;
        p[P::filterResonance] = resonance;
        synth.render (audio, settings, notes, {}, false);
        REQUIRE (audio.getMagnitude (0, 9600) < 1.0f);
        return audio.getRMSLevel (0, 0, 4800);
    };
    const auto bypass = render (0, 0);
    CHECK (render (0, 100) == Catch::Approx (bypass));
    // Sweep through A4 with both the shared and per-note filters.
    for (const int env : { 0, 1 })
    {
        p[P::filterEnv] = env;
        const auto dry = render (-66, 0);
        const auto middle = render (-66, 57);
        const auto high = render (-66, 100);
        CHECK (middle > 3 * dry);
        CHECK (high > middle);
        CHECK (high > 2 * render (-48, 100));
    }
}

TEST_CASE ("Melodic slopes shape each stage without changing its duration", "[melodic][sound]")
{
    using P = ksh::MelodicPatch;
    ksh::MelodicSettings settings { true, {} };
    auto& p = settings.patch.values;
    p[P::attack] = p[P::decay] = p[P::release] = 20;
    p[P::sustain] = 40;
    ksh::MelodicSynth synth;
    synth.prepare (48000);
    juce::MidiBuffer notes, live;
    notes.addEvent (juce::MidiMessage::noteOn (1, 60, 1.0f), 0);
    notes.addEvent (juce::MidiMessage::noteOff (1, 60), 3600);
    juce::AudioBuffer<float> audio (2, 7200);
    for (auto [slope, start] : { std::pair { P::attackSlope, 450 }, std::pair { P::decaySlope, 1850 }, std::pair { P::releaseSlope, 4650 } })
    {
        const auto render = [&] (int amount)
        {
            synth.reset();
            audio.clear();
            p[slope] = amount;
            synth.render (audio, settings, notes, live, false);
            CHECK (audio.getMagnitude (6200, 1000) < 1.0e-6f);
            return audio.getRMSLevel (0, start, 320);
        };
        const auto low = render (-85);
        const auto high = render (85);
        CHECK (high > low * 1.2f);
        p[slope] = 0;
    }
}

TEST_CASE ("Melodic effects ring beyond the gate and legacy patches start dry", "[melodic][sound]")
{
    using P = ksh::MelodicPatch;
    ksh::MelodicSettings settings { true, {} };
    auto legacy = settings.json();
    auto& values = legacy["patch"];
    for (auto [key, maximum] : { std::pair { P::driveType, 3 }, std::pair { P::reverbType, 2 },
                                 std::pair { P::filterResonance, 100 }, std::pair { P::division, ksh::TrackSound::lastDivision } })
    {
        for (int invalid : { -1, maximum + 1 })
        {
            auto bad = legacy;
            bad["patch"][key] = invalid;
            CHECK_FALSE (ksh::MelodicSettings::parse (bad));
        }
    }
    values[P::division] = ksh::TrackSound::lastDivision;
    REQUIRE (ksh::MelodicSettings::parse (legacy));
    while (values.size() > P::motion)
        values.erase (values.size() - 1);
    for (int old = 0; old <= 4; ++old)
    {
        values[P::filterResonance] = old;
        const auto migrated = ksh::MelodicSettings::parse (legacy);
        REQUIRE (migrated);
        CHECK (migrated->patch.values[P::filterResonance] == old * 25);
        CHECK (migrated->patch.values[P::filterEnv] == 0);
    }
    while (values.size() > P::driveType)
        values.erase (values.size() - 1);
    CHECK (ksh::MelodicSettings::parse (legacy) == settings);
    while (values.size() > P::attackSlope)
        values.erase (values.size() - 1);
    CHECK (ksh::MelodicSettings::parse (legacy) == settings);
    while (values.size() > P::octaveShift)
        values.erase (values.size() - 1);
    CHECK (ksh::MelodicSettings::parse (legacy) == settings);
    auto& p = settings.patch.values;
    p[P::octaveShift] = -2;
    p[P::semitones] = 7;
    p[P::filter] = -35;
    p[P::release] = 0;
    CHECK (ksh::MelodicSettings::parse (settings.json()) == settings);
    p[P::semitones] = 13;
    CHECK_FALSE (ksh::MelodicSettings::parse (settings.json()));
    p[P::semitones] = 7;
    ksh::MelodicSynth synth;
    synth.prepare (48000);
    juce::MidiBuffer notes, live;
    notes.addEvent (juce::MidiMessage::noteOn (1, 60, 1.0f), 0);
    notes.addEvent (juce::MidiMessage::noteOff (1, 60), 1000);
    juce::AudioBuffer<float> audio (2, 14000);
    const auto render = [&]
    {
        synth.reset();
        audio.clear();
        synth.render (audio, settings, notes, live, false, 120);
    };
    render();
    CHECK (audio.getMagnitude (0, 240) > 0.001f);
    CHECK (audio.getMagnitude (2000, 12000) < 1.0e-6f);
    p[P::delay] = 70;
    render();
    CHECK (audio.getMagnitude (2000, 10000) < 1.0e-6f);
    CHECK (audio.getMagnitude (12000, 1000) > 0.001f);
    p[P::division] = 1;
    render();
    CHECK (audio.getMagnitude (2000, 4000) < 1.0e-6f);
    CHECK (audio.getMagnitude (6000, 1000) > 0.001f);
    p[P::delay] = 0;
    p[P::reverb] = 70;
    render();
    CHECK (audio.getMagnitude (2000, 10000) > 0.0001f);
    p[P::reverbType] = 2;
    render();
    CHECK (audio.getMagnitude (2000, 1700) > 0.0001f);
    CHECK (audio.getMagnitude (5000, 9000) < 1.0e-6f);
    p[P::reverb] = 0;
    p[P::drive] = 100;
    const auto energy = [&] (P::Control key, int value)
    {
        p[key] = value;
        render();
        return audio.getRMSLevel (0, 0, 1000);
    };
    const auto soft = energy (P::driveType, 0);
    const auto hard = energy (P::driveType, 1);
    const auto crushed = energy (P::driveType, 3);
    CHECK (ksh::MelodicSettings::parse (settings.json()) == settings);
    const auto fold = energy (P::driveType, 2);
    CHECK (crushed > 0);
    CHECK (std::abs (crushed - fold) > 1.0e-6f);
    CHECK (std::abs (soft - hard) > 1.0e-6f);
    CHECK (std::abs (hard - fold) > 1.0e-6f);
    CHECK (std::abs (energy (P::filterResonance, 100) - fold) > 1.0e-6f);
    // Keep the fundamental above the closed cutoff and avoid a resonant
    // peak boosting the fundamental as the filter closes.
    p[P::octaveShift] = 1;
    p[P::filterResonance] = 0;
    p[P::filter] = -60;
    p[P::drive] = 0;
    for (int style : { 0, 1, 2 })
    {
        p[P::filterType] = style;
        const auto up = energy (P::filterEnv, 65);
        const auto down = energy (P::filterEnv, -65);
        CHECK (up > down);
    }
    p[P::filter] = 0;
    p[P::filterType] = 0;
    const float dry = energy (P::filterEnv, 0);
    for (int style : { 3, 4, 5 })
    {
        p[P::filterType] = style;
        CHECK (ksh::MelodicSettings::parse (settings.json()) == settings);
        const auto centre = energy (P::filterEnv, 0);
        CHECK (centre > 0);
        CHECK (centre < dry);
        CHECK (std::abs (energy (P::filterEnv, 60) - centre) > 1.0e-6f);
    }
}

TEST_CASE ("Solo Melodic silences rack audio while generated notes still play", "[melodic][sound]")
{
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_VST3);
    PluginProcessor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    FixedPlayHead head;
    processor.setPlayHead (&head);
    processor.prepareToPlay (48000, 1024);
    REQUIRE (processor.dispatchUiEngineCommand ("channel_sound", { 1, ksh::TrackSound::module, 0 }));
    REQUIRE (processor.dispatchUiEngineCommand ("channel_cc", { 2, 0, 1, 1 }));
    REQUIRE (processor.dispatchUiEngineCommand ("channel_note", { 2, 60 }));
    for (int track : { 1, 2 })
        REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, track, 1, 1, 100, 100, 1 }));
    ksh::MelodicSettings settings { true, {} };
    settings.patch.values[ksh::MelodicPatch::width] = 0;
    REQUIRE (processor.dispatchUiEngineCommand ("channel_sound", { 1, ksh::TrackSound::pan, -100 }));
    REQUIRE (processor.dispatchUiEngineCommand ("melodic", settings.json()));
    const auto before = processor.enginePersistenceState();
    processor.setMelodicSolo (true);
    juce::MidiBuffer midi;
    juce::AudioBuffer<float> audio (2, 1024);
    processor.processBlock (audio, midi);
    CHECK (containsNoteOn (midi, 60));
    CHECK (audio.getMagnitude (1, 256, 768) > 0.001f);
    audio.addFrom (0, 0, audio, 1, 0, 1024, -1.0f);
    CHECK (audio.getMagnitude (0, 256, 768) < 1.0e-6f);
    CHECK (processor.enginePersistenceState() == before);
    processor.setMelodicSolo (false);
    midi.clear();
    processor.processBlock (audio, midi);
    audio.addFrom (0, 0, audio, 1, 0, 1024, -1.0f);
    CHECK (audio.getMagnitude (0, 256, 768) > 0.001f);
    processor.setPlayHead (nullptr);
}

TEST_CASE ("Both ladder slopes reject the opposite frequency band on either side of zero", "[sound][melodic]")
{
    ksh::Ladder ladder;
    ladder.prepare (48000, 2);
    const auto response = [&] (int style, int tone, double hz)
    {
        ladder.clear();
        REQUIRE (ladder.configure (style, tone, 48000));
        float peak = 0;
        for (int n = 0; n < 4096; ++n)
        {
            const auto input = static_cast<float> (0.1 * std::sin (juce::MathConstants<double>::twoPi * hz * n / 48000));
            std::array<float, 2> frame { input, input };
            ladder.stereo (frame);
            if (n >= 2048) peak = std::max (peak, std::abs (frame[0]));
        }
        return peak;
    };
    for (int style : { 1, 2 })
    {
        CHECK (response (style, -50, 100) > 5 * response (style, -50, 8000));
        CHECK (response (style, 50, 8000) > 5 * response (style, 50, 100));
        CHECK_FALSE (ladder.configure (style, 0, 48000));
    }
    for (int style : { 3, 4, 5 })
    {
        CHECK (response (style, 0, 1000) > 0.095f);
        CHECK (response (style, 0, 1000) > 3 * response (style, 0, 100));
        CHECK (response (style, -50, 250) > response (style, -50, 4000));
        CHECK (response (style, 50, 4000) > response (style, 50, 250));
    }
    CHECK (response (3, 0, 500) > response (4, 0, 500));
    CHECK (response (4, 0, 500) > response (5, 0, 500));
    CHECK (response (2, -50, 8000) < response (1, -50, 8000));
    CHECK (response (2, 50, 100) < response (1, 50, 100));
}

TEST_CASE ("Compact starter kits split drum and C minor pentatonic banks without changing edited or restored projects", "[iphone][starter-kit]")
{
    using AP = juce::AudioProcessor;
    AP::setTypeOfNextNewPlugin (AP::wrapperType_Standalone);
    PluginProcessor processor;
    AP::setTypeOfNextNewPlugin (AP::wrapperType_Undefined);
    const bool phone = GENERATE (true, false);
    const size_t count = phone ? 6 : 5;
    const auto checkKit = [&]
    {
        const auto document = processor.editorDocument();
        constexpr std::array notes { 48, 51, 53, 55, 58, 60 };
        for (size_t i = 0; i < count; ++i)
        {
            const auto& drum = document.settings.channels[i].sound;
            CHECK (drum.enabled);
            CHECK (drum.selected == std::min (static_cast<int> (i), 3));
            const auto& track = document.settings.channels[i + count];
            CHECK_FALSE (track.sound.enabled);
            CHECK_FALSE (track.controller);
            CHECK (track.note == notes[i]);
        }
        CHECK_FALSE (processor.isDocumentModified());
    };
    SECTION ("First presentation and New Project")
    {
        CHECK (processor.setStarterLayout (phone, !phone));
        checkKit();
        processor.resetProject();
        checkKit();
        CHECK_FALSE (processor.setStarterLayout (false, false));
        checkKit();
    }
    SECTION ("Edited or restored project")
    {
        const bool restore = GENERATE (false, true);
        REQUIRE (processor.dispatchUiEngineCommand ("channel_sound", { 6, 0, 1 }));
        if (restore)
        {
            juce::MemoryBlock data;
            processor.getStateInformation (data);
            processor.setStateInformation (data.getData(), static_cast<int> (data.getSize()));
        }
        const auto before = processor.editorDocument();
        CHECK_FALSE (processor.setStarterLayout (phone, !phone));
        CHECK (processor.editorDocument() == before);
    }
}

TEST_CASE ("Filter time changes only the synth sweep and attack can start immediately", "[melodic][sound]")
{
    using P = ksh::MelodicPatch;
    ksh::MelodicSettings settings { true, {} };
    auto& patch = settings.patch;
    patch.values[P::attack] = 0;
    CHECK (patch.seconds (P::attack) == Catch::Approx (0.0));
    patch.values[P::attack] = 1;
    CHECK (patch.seconds (P::attack) > 0);
    CHECK (patch.seconds (P::attack) < 0.0005f);
    patch.values[P::attack] = 10;
    CHECK (patch.seconds (P::attack) == Catch::Approx (0.0035));
    patch.values[P::attack] = 0;
    patch.values[P::filter] = -60;
    juce::MidiBuffer notes;
    notes.addEvent (juce::MidiMessage::noteOn (1, 60, 0.6f), 0);
    const auto render = [&] (int timing, int amount)
    {
        ksh::MelodicSynth synth;
        synth.prepare (48000);
        juce::AudioBuffer<float> audio (2, 4800);
        audio.clear();
        patch.filterTimeIndex = timing;
        patch.values[P::filterEnv] = amount;
        synth.render (audio, settings, notes, {}, false);
        return audio.getRMSLevel (0, 2400, 2400);
    };
    CHECK (render (0, 0) == Catch::Approx (render (4, 0)));
    CHECK (std::abs (render (0, 60) - render (4, 60)) > 1.0e-6f);
    CHECK (ksh::MelodicSettings::parse (settings.json()) == settings);
}

TEST_CASE ("Legato ties retain the ringing voice while Mono retriggers", "[melodic][glide]")
{
    using P = ksh::MelodicPatch;
    ksh::MelodicSynth synth;
    synth.prepare (48000);
    ksh::MelodicSettings settings { true, {} };
    settings.patch.set (P::glide, 20);
    settings.patch.set (P::release, 0);
    const auto render = [&] (int mode, bool tie)
    {
        synth.reset();
        settings.patch.set (P::voiceMode, mode);
        juce::AudioBuffer<float> audio (2, 12000);
        audio.clear();
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::noteOn (1, 48, 1.0f), 0);
        if (tie)
        {
            midi.addEvent (juce::MidiMessage::noteOff (1, 48), 4800);
            midi.addEvent (juce::MidiMessage::noteOn (1, 48, 1.0f), 6000);
        }
        midi.addEvent (juce::MidiMessage::noteOff (1, 48), 10500);
        const std::array notes { ksh::MelodicArticulation { 6001, false, true }, ksh::MelodicArticulation { 0, true, false } };
        synth.render (audio, settings, midi, {}, false, 120, {}, notes);
        return audio;
    };
    auto tie = render (P::legato, true);
    CHECK (tie.getMagnitude (4900, 1000) > 0.001f);
    CHECK (tie.getMagnitude (11000, 900) < 1e-6f);
    const auto continuous = render (P::legato, false);
    tie.addFrom (0, 0, continuous, 0, 0, 12000, -1.0f);
    CHECK (tie.getMagnitude (0, 0, 12000) < 1e-6f);
    auto retrigger = render (P::mono, true);
    retrigger.addFrom (0, 0, continuous, 0, 0, 12000, -1.0f);
    CHECK (retrigger.getMagnitude (0, 6000, 2000) > 0.001f);
}

TEST_CASE ("Live portamento distinguishes overlaps, separated chords and held key return", "[melodic][glide]")
{
    using P = ksh::MelodicPatch;
    ksh::MelodicSynth synth;
    synth.prepare (48000);
    ksh::MelodicSettings settings { true, {} };
    settings.patch.set (P::release, 0);
    const auto render = [&] (int mode, int port, int glide, bool overlap)
    {
        synth.reset();
        settings.patch.set (P::voiceMode, mode);
        settings.patch.set (P::portamento, port);
        settings.patch.set (P::glide, glide);
        juce::AudioBuffer<float> audio (2, 15000);
        audio.clear();
        juce::MidiBuffer live;
        for (int root : { 48, 55 })
        {
            live.addEvent (juce::MidiMessage::noteOn (1, root, 1.0f), 0);
            live.addEvent (juce::MidiMessage::noteOff (1, root), overlap ? 13000 : 3000);
            live.addEvent (juce::MidiMessage::noteOn (1, root + 3, 1.0f), 5000);
            live.addEvent (juce::MidiMessage::noteOff (1, root + 3), 10000);
            if (mode != P::poly) break;
        }
        synth.render (audio, settings, {}, live, false);
        return audio;
    };
    for (int mode : { P::poly, P::mono, P::legato })
    {
        const auto plain = render (mode, P::always, 0, false);
        for (int port : { P::steps, P::overlap, P::always })
        {
            auto separated = render (mode, port, 20, false);
            separated.addFrom (0, 0, plain, 0, 0, 15000, -1.0f);
            CHECK ((separated.getMagnitude (0, 5000, 3500) > 0.001f) == (port == P::always));
            auto held = render (mode, port, 20, true);
            CHECK (held.getMagnitude (10500, 2000) > 0.001f);
            CHECK (held.getMagnitude (13500, 1000) < 1e-6f);
            const auto direct = render (mode, port, 0, true);
            held.addFrom (0, 0, direct, 0, 0, 15000, -1.0f);
            CHECK (held.getMagnitude (0, 5000, 3500) > 0.001f);
        }
    }
}

TEST_CASE ("Melodic Level adds gain above 60 while preserving the lower range", "[melodic][sound]")
{
    const auto render = [] (int level)
    {
        ksh::MelodicSynth synth;
        synth.prepare (48000);
        ksh::MelodicSettings settings { true, {} };
        settings.patch.values[ksh::MelodicPatch::level] = level;
        juce::MidiBuffer notes;
        notes.addEvent (juce::MidiMessage::noteOn (1, 60, 0.6f), 0);
        juce::AudioBuffer<float> audio (2, 4800);
        audio.clear();
        synth.render (audio, settings, notes, {}, false);
        return audio.getRMSLevel (0, 2400, 2400);
    };
    const auto reference = render (60);
    REQUIRE (reference > 0.0001f);
    CHECK (render (0) < 1.0e-7f);
    const auto factory = render (ksh::MelodicPatch {}.values[ksh::MelodicPatch::level]);
    CHECK (factory > reference * 1.05f);
    CHECK (factory < reference * 1.10f);
    CHECK (render (30) == Catch::Approx (reference * 0.5f));
    CHECK (render (100) == Catch::Approx (reference * 200.0f / 60.0f));
}
