#include "EngineTestHelpers.h"

#include <PluginProcessor.h>
#include <engine/KshMidiPlayback.h>
#include <engine/KshMath.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cmath>
#include <set>

using namespace ksh;
using ksh::test::EngineFixture;

namespace
{
struct TestMidiPlaybackResult : MidiPlaybackResult
{
    juce::MidiBuffer midi;
};

TestMidiPlaybackResult runPlaybackBlock (MidiPlaybackRunner& runner,
                                         const PlaybackSnapshot& snapshot,
                                         double ppqPosition,
                                         double bpm,
                                         bool isPlaying,
                                         int numSamples)
{
    TestMidiPlaybackResult out;
    static_cast<MidiPlaybackResult&> (out) =
        runner.processBlock (snapshot, ppqPosition, bpm, isPlaying, numSamples, out.midi);
    return out;
}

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
} // namespace

TEST_CASE ("Playback reuses event storage without reporting hits from the previous block", "[engine][transport][startup]")
{
    auto engine = std::make_unique<KickSnareHatEngine>();
    engine->setCell (0, 0, 0, Cell { .enabled = true });
    auto snapshot = std::make_unique<PlaybackSnapshot>();
    engine->fillPlaybackSnapshot (*snapshot);
    MidiPlaybackRunner runner;
    runner.prepare (48000);
    juce::MidiBuffer midi;
    const auto& first = runner.processBlock (*snapshot, 0, 120, true, 512, midi);
    REQUIRE (first.noteHitCount == 1);
    REQUIRE (first.cycleVisitCount > 0);
    REQUIRE (first.playing);
    const auto* storage = &first;
    for (int frames : { 0, 512 })
    {
        midi.clear();
        const auto& next = runner.processBlock (*snapshot, 0, 120, false, frames, midi);
        CHECK (&next == storage);
        CHECK (next.noteHitCount == 0);
        CHECK (next.cycleVisitCount == 0);
        CHECK_FALSE (next.playing);
        CHECK (next.currentStepOneBased == 0);
        CHECK (next.stepFraction == 0.0f);
    }
}

TEST_CASE ("Page loops repeat only visible MIDI steps and respect track direction", "[engine][transport][step-pager]")
{
    const bool reverse = GENERATE (false, true);
    EngineFixture fixture;
    fixture.clearAll();
    fixture.engine.setChannelCount (2);
    fixture.engine.setStepCount (37);
    fixture.engine.setRate ("16n");
    fixture.engine.setChannelLoopLength (0, 37);
    fixture.engine.setChannelLoopLength (1, 16);
    if (reverse)
        fixture.engine.setChannelPlaybackMode (0, PlaybackMode::reverse);
    for (int step : { 0, 31, 32, 36 })
        fixture.engine.setCell (0, 0, step, Cell { .enabled = true, .velocity = 60 + step });
    fixture.engine.setCell (0, 1, 0, Cell { .enabled = true, .velocity = 55 });
    const auto snapshot = fixture.engine.makePlaybackSnapshot();
    MidiPlaybackRunner runner;
    runner.prepare (48000.0);
    juce::MidiBuffer midi;

    std::vector<int> hits;
    for (int step = 0; step < 10; ++step)
    {
        midi.clear();
        const auto result = runner.processBlock (snapshot, step * 0.25, 120.0, true, 6000, midi,
                                                 {}, {}, 0.0, std::nullopt, 0, nullptr, { 0, 32, 5 });
        CHECK (result.currentStepOneBased == 33 + step % 5);
        for (const auto event : midi)
            if (const auto message = event.getMessage(); message.isNoteOn())
                hits.push_back (message.getVelocity());
    }
    const std::vector<int> expected = reverse ? std::vector { 96, 92, 96, 92 } : std::vector { 92, 96, 92, 96 };
    CHECK (hits == expected);
}

TEST_CASE ("Performance step mutes silence queued roll and CC hits while clocks keep advancing", "[engine][mute-mode]")
{
    EngineFixture fixture;
    fixture.clearAll();
    fixture.engine.setChannelCount (2);
    fixture.engine.setStepCount (4);
    fixture.engine.setChannelLoopLength (0, 4);
    fixture.engine.setChannelLoopLength (1, 4);
    fixture.engine.setRate ("16n");
    fixture.engine.setChannelController (1, true, 74, 4);
    fixture.engine.setCell (0, 0, 0, Cell { .enabled = true, .velocity = 90, .cycle = 2, .cycleMask = 3, .roll = 3 });
    fixture.engine.setCell (0, 1, 0, Cell { .enabled = true, .roll = 3, .ccValue = 55 });
    auto snapshot = fixture.engine.makePlaybackSnapshot();
    PerformanceStepMutes mutes;
    snapshot.stepMutes = &mutes;
    MidiPlaybackRunner runner;
    runner.prepare (48000.0);
    const auto first = runPlaybackBlock (runner, snapshot, 0.0, 120.0, true, 500);
    CHECK (countNoteOns (first.midi) == 1);
    CHECK (first.cycleVisitCount == 2);

    mutes.patterns[0].set (0).set (Constants::maxSteps);
    const auto pendingRoll = runPlaybackBlock (runner, snapshot, 500.0 / 24000.0, 120.0, true, 5500);
    CHECK (countNoteOns (pendingRoll.midi) == 0);
    for (const auto event : pendingRoll.midi)
        CHECK_FALSE (event.getMessage().isController());
    runPlaybackBlock (runner, snapshot, 0.25, 120.0, true, 18000);
    const auto mutedVisit = runPlaybackBlock (runner, snapshot, 1.0, 120.0, true, 6000);
    CHECK (mutedVisit.cycleVisitCount == 2);
    CHECK (mutedVisit.cycleVisits[0].cycleStep == 2);
    CHECK (mutedVisit.midi.isEmpty());

    mutes.patterns[0].reset();
    runPlaybackBlock (runner, snapshot, 1.25, 120.0, true, 18000);
    const auto restored = runPlaybackBlock (runner, snapshot, 2.0, 120.0, true, 6000);
    CHECK (restored.cycleVisits[0].cycleStep == 1);
    CHECK (countNoteOns (restored.midi) == 3);
}

TEST_CASE ("CC tracks send zero and glide independently of note playback and block size", "[engine][transport][cc]")
{
    const bool glide = GENERATE (false, true);
    const bool conditionalEnd = GENERATE (false, true);
    EngineFixture fixture;
    fixture.clearAll();
    fixture.engine.setChannelCount (2);
    fixture.engine.setStepCount (4);
    fixture.engine.setChannelLoopLength (0, 4);
    fixture.engine.setChannelLoopLength (1, 4);
    fixture.engine.setRate ("16n");
    fixture.engine.setChannelController (0, true, 74, 4);
    fixture.engine.setCell (0, 0, 0, Cell { .enabled = true, .velocity = 90, .ccValue = 0, .ccGlide = glide ? 1 : 0 });
    fixture.engine.setCell (0, 0, 2, Cell { .enabled = true, .probability = conditionalEnd ? 0 : 100, .ccValue = 120 });
    fixture.engine.setCell (0, 1, 1, Cell { .enabled = true, .velocity = 86 });
    const auto snapshot = fixture.engine.makePlaybackSnapshot();
    const auto render = [&] (int blockSize)
    {
        auto runner = std::make_unique<MidiPlaybackRunner>();
        runner->prepare (48000.0);
        std::vector<std::pair<int, int>> cc, notes;
        constexpr int end = 18000;
        for (int start = 0; start < end; start += blockSize)
        {
            const auto block = runPlaybackBlock (*runner, snapshot, start / 24000.0, 120.0, true, std::min (end - start, blockSize));
            for (const auto event : block.midi)
            {
                const auto message = event.getMessage();
                const int sample = start + event.samplePosition;
                if (message.isController())
                {
                    CHECK (message.getControllerNumber() == 74);
                    CHECK (message.getChannel() == 4);
                    cc.emplace_back (sample, message.getControllerValue());
                }
                else if (message.isNoteOn())
                {
                    CHECK (message.getChannel() == Constants::defaultMidiChannel);
                    notes.emplace_back (sample, message.getVelocity());
                }
            }
        }
        return std::pair { cc, notes };
    };
    const auto [cc, notes] = render (257);
    CHECK (render (8192) == std::pair { cc, notes });
    CHECK (notes == std::vector<std::pair<int, int>> { { 6000, 86 } });
    REQUIRE_FALSE (cc.empty());
    CHECK (cc.front() == std::pair { 0, 0 });
    if (conditionalEnd)
        CHECK (cc.size() == 1);
    else
    {
        REQUIRE (cc.size() == (glide ? 97 : 2));
        CHECK (cc.back() == std::pair { 12000, 120 });
        if (glide)
            CHECK (cc[48] == std::pair { 6000, 60 });
    }
}

TEST_CASE ("A CC ramp stops when transport switches patterns", "[engine][transport][cc]")
{
    EngineFixture fixture;
    fixture.clearAll();
    fixture.engine.setChannelCount (1);
    fixture.engine.setStepCount (4);
    fixture.engine.setChannelLoopLength (0, 4);
    fixture.engine.setRate ("16n");
    fixture.engine.setChannelController (0, true, 74, 1);
    fixture.engine.setCell (0, 0, 0, Cell { .enabled = true, .ccValue = 0, .ccGlide = 1 });
    fixture.engine.setCell (0, 0, 3, Cell { .enabled = true, .ccValue = 120 });
    fixture.engine.setCell (1, 0, 1, Cell { .enabled = true, .ccValue = 64 });
    const auto snapshot = fixture.engine.makePlaybackSnapshot();
    auto runner = std::make_unique<MidiPlaybackRunner>();
    runner->prepare (48000.0);
    MidiPatternSelectionBlock selections;
    selections.add (6001, 1);
    juce::MidiBuffer midi;
    runner->processBlock (snapshot, 0, 120.0, true, 24000, midi, selections);
    std::vector<std::pair<int, int>> changes;
    for (const auto event : midi)
    {
        REQUIRE (event.getMessage().isController());
        changes.emplace_back (event.samplePosition, event.getMessage().getControllerValue());
    }
    REQUIRE_FALSE (changes.empty());
    CHECK (changes.front() == std::pair { 0, 0 });
    CHECK (changes.back() == std::pair { 6001, 64 });
    REQUIRE (changes.size() == 42);
    CHECK (changes[40] == std::pair { 6000, 40 });
}

TEST_CASE ("Spanned CC splits play their values and gates at triplet intervals", "[engine][transport][cc][split-edits]")
{
    const bool reverse = GENERATE (false, true);
    EngineFixture fixture;
    fixture.clearAll();
    fixture.engine.setChannelCount (1);
    fixture.engine.setStepCount (4);
    fixture.engine.setChannelLoopLength (0, 4);
    fixture.engine.setRate ("16n");
    fixture.engine.setChannelPlaybackMode (0, reverse ? PlaybackMode::reverse : PlaybackMode::normal);
    fixture.engine.setChannelController (0, true, 74, 4);
    Cell triplet { .enabled = true, .velocity = 88, .roll = 3, .span = 2, .ccValue = 48, .ccGlide = 1 };
    triplet.setSplitControllerValue (0, 0);
    triplet.setSplitControllerValue (1, 99);
    triplet.setSplitControllerValue (2, 127);
    triplet.splitGates[1].setProbability (0);
    triplet.splitGates[2].setCycle (2, 0b10);
    fixture.engine.setCell (0, 0, 0, triplet);
    const auto snapshot = fixture.engine.makePlaybackSnapshot();
    const auto render = [&] (int blockSize)
    {
        auto runner = std::make_unique<MidiPlaybackRunner>();
        runner->prepare (48000.0);
        std::vector<std::pair<int, int>> changes;
        for (int start = 0; start < 48000; start += blockSize)
        {
            const auto block = runPlaybackBlock (*runner, snapshot, start / 24000.0, 120.0, true, std::min (48000 - start, blockSize));
            for (const auto event : block.midi)
            {
                const auto message = event.getMessage();
                REQUIRE (message.isController());
                CHECK (message.getControllerNumber() == 74);
                CHECK (message.getChannel() == 4);
                changes.emplace_back (start + event.samplePosition, message.getControllerValue());
            }
        }
        return changes;
    };
    const int offset = reverse ? 12000 : 0;
    const std::vector<std::pair<int, int>> expected { { offset, 0 }, { offset + 24000, 0 }, { offset + 32000, 127 } };
    CHECK (render (257) == expected);
    CHECK (render (8192) == expected);
}

TEST_CASE ("CC Glide interpolates between unconditional split points", "[engine][transport][cc][split-edits]")
{
    EngineFixture fixture;
    fixture.clearAll();
    fixture.engine.setChannelCount (1);
    fixture.engine.setStepCount (4);
    fixture.engine.setChannelLoopLength (0, 4);
    fixture.engine.setRate ("16n");
    fixture.engine.setChannelController (0, true, 74, 4);
    Cell split { .enabled = true, .roll = 2, .span = 2, .ccValue = 0, .ccGlide = 1 };
    split.setSplitControllerValue (1, 120);
    fixture.engine.setCell (0, 0, 0, split);
    fixture.engine.setCell (0, 0, 2, Cell { .enabled = true, .ccValue = 0 });
    const auto snapshot = fixture.engine.makePlaybackSnapshot();
    auto runner = std::make_unique<MidiPlaybackRunner>();
    runner->prepare (48000.0);
    std::vector<std::pair<int, int>> changes;
    for (int start = 0; start < 12001; start += 257)
    {
        const auto block = runPlaybackBlock (*runner, snapshot, start / 24000.0, 120.0, true, std::min (12001 - start, 257));
        for (const auto event : block.midi)
            changes.emplace_back (start + event.samplePosition, event.getMessage().getControllerValue());
    }
    REQUIRE (changes.size() == 97);
    CHECK (changes[0] == std::pair { 0, 0 });
    CHECK (changes[24] == std::pair { 3000, 60 });
    CHECK (changes[48] == std::pair { 6000, 120 });
    CHECK (changes[72] == std::pair { 9000, 60 });
    CHECK (changes[96] == std::pair { 12000, 0 });
}

TEST_CASE ("Split hits apply their own probability cycle and velocity on the original timing", "[engine][transport][split-edits]")
{
    const int span = GENERATE (1, 2);
    EngineFixture fixture;
    fixture.clearAll();
    fixture.engine.setChannelCount (1);
    fixture.engine.setStepCount (4);
    fixture.engine.setChannelLoopLength (0, 4);
    fixture.engine.setRate ("16n");
    fixture.engine.setTempo (120.0);
    Cell cell { .enabled = true, .velocity = 74, .cycle = 3, .cycleMask = 0b101, .roll = 3, .span = span };
    cell.splitGates[0].setCycle (2, 0b10);
    cell.splitGates[1].setProbability (0);
    cell.setSplitVelocity (0, 31);
    fixture.engine.setCell (0, 0, 0, cell);
    const auto snapshot = fixture.engine.makePlaybackSnapshot();
    MidiPlaybackRunner runner;
    runner.prepare (48000.0);
    constexpr int loopSamples = 24000;
    constexpr int blockSize = 503;
    std::vector<std::pair<int, int>> onsets;
    std::vector<int> splitPhases;
    for (int sample = 0; sample < 4 * loopSamples; sample += blockSize)
    {
        const auto played = runPlaybackBlock (runner, snapshot, sample / 24000.0, 120.0, true,
                                              std::min (blockSize, 4 * loopSamples - sample));
        for (size_t i = 0; i < played.cycleVisitCount; ++i)
            splitPhases.push_back (played.cycleVisits[i].splitSteps[0]);
        for (const auto event : played.midi)
            if (const auto message = event.getMessage(); message.isNoteOn())
                onsets.emplace_back (sample + event.samplePosition, message.getVelocity());
    }
    const int lastHit = span * 4000;
    CHECK (splitPhases == std::vector<int> { 1, 2, 1, 2 });
    CHECK (onsets == std::vector<std::pair<int, int>> { { lastHit, 74 }, { 2 * loopSamples + lastHit, 74 },
                                                       { 3 * loopSamples, 31 }, { 3 * loopSamples + lastHit, 74 } });
}

TEST_CASE ("Spanned rolls play evenly on a swung sixteenth grid", "[engine][transport][realtime][triplets]")
{
    const int span = GENERATE (2, 4, 8);
    const int hits = GENERATE (3, 5);
    const int blockSize = GENERATE (257, 8192);
    const auto mode = GENERATE (PlaybackMode::normal, PlaybackMode::reverse, PlaybackMode::ping_pong, PlaybackMode::reverse_ping_pong);
    const bool reversed = mode == PlaybackMode::reverse || mode == PlaybackMode::reverse_ping_pong;
    EngineFixture fixture;
    fixture.clearAll();
    fixture.engine.setChannelCount (1);
    fixture.engine.setRate ("16n");
    fixture.engine.setSwing (72);
    fixture.engine.setChannelPlaybackMode (0, mode);
    fixture.engine.setCell (0, 0, 1, Cell { .enabled = true, .velocity = 79, .cycle = 2, .cycleMask = 1, .roll = hits, .nudge = 10, .span = span });
    const auto snapshot = fixture.engine.makePlaybackSnapshot();
    MidiPlaybackRunner runner;
    runner.prepare (48000.0);
    std::vector<int> onsets;
    int cycleVisits = 0;
    // Use a host tempo different from the snapshot to check beat-relative spacing.
    constexpr double bpm = 144.0;
    constexpr int stepSamples = 5000;
    const int cycleLength = 16 * stepSamples;
    for (int sample = 0; sample < 2 * cycleLength; sample += blockSize)
    {
        const auto result = runPlaybackBlock (runner, snapshot, static_cast<double> (sample) / 20000.0, bpm, true,
                                              std::min (blockSize, 2 * cycleLength - sample));
        cycleVisits += static_cast<int> (result.cycleVisitCount);
        for (const auto event : result.midi)
            if (event.getMessage().isNoteOn())
                onsets.push_back (sample + event.samplePosition);
    }
    CHECK (cycleVisits == 2);
    REQUIRE (onsets.size() == static_cast<size_t> (hits));
    const int leadStep = reversed ? 15 - span : 1;
    for (int hit = 0; hit < hits; ++hit)
        CHECK (onsets[static_cast<size_t> (hit)] == leadStep * stepSamples + 500 + static_cast<int> (std::lround (static_cast<double> (stepSamples * span * hit) / hits)));
}

TEST_CASE ("Spanned rolls respect track and host loop boundaries", "[engine][transport][realtime][triplets]")
{
    EngineFixture fixture;
    fixture.clearAll();
    fixture.engine.setChannelCount (1);
    fixture.engine.setRate ("16n");
    fixture.engine.setTempo (120.0);
    fixture.engine.setCell (0, 0, 0, Cell { .enabled = true, .roll = 3, .span = 4 });
    const bool shortened = GENERATE (false, true);
    if (shortened)
        fixture.engine.setChannelLoopLength (0, 2);
    const auto snapshot = fixture.engine.makePlaybackSnapshot();
    MidiPlaybackRunner runner;
    runner.prepare (48000.0);
    const HostLoopRange loop { true, 0.0, 0.5 };
    std::vector<int> attacks;
    for (int sample = 0; sample < 24000; sample += 1000)
    {
        juce::MidiBuffer midi;
        runner.processBlock (snapshot, static_cast<double> (sample % 12000) / 24000.0, 120.0, true, 1000, midi, {}, loop);
        for (const auto event : midi)
            if (event.getMessage().isNoteOn())
                attacks.push_back (sample + event.samplePosition);
    }
    if (shortened)
        CHECK (attacks == std::vector<int> { 0, 2000, 4000, 12000, 14000, 16000 });
    else
        CHECK (attacks == std::vector<int> { 0, 8000, 12000, 20000 });
}

TEST_CASE ("Deferred split attacks follow host tempo changes in beat time", "[engine][transport][host-tempo]")
{
    const bool triplet = GENERATE (false, true);
    const int blockSize = GENERATE (127, 1024);
    EngineFixture fixture;
    fixture.clearAll();
    fixture.engine.setChannelCount (1);
    fixture.engine.setTempo (90.0);
    fixture.engine.setRate ("16n");
    fixture.engine.setCell (0, 0, 0, Cell { .enabled = true, .roll = triplet ? 3 : 4, .span = triplet ? 2 : 1 });
    const auto snapshot = fixture.engine.makePlaybackSnapshot();
    MidiPlaybackRunner runner;
    runner.prepare (48000.0);
    std::vector<int> attacks;
    int lastRelease = 0;
    double ppq = 0.0;
    int sample = 0;
    for (const auto [end, bpm] : { std::pair { 600, 120.0 }, { 1200, 180.0 }, { 6400, 240.0 } })
    {
        while (sample < end)
        {
            const int count = std::min (blockSize, end - sample);
            const auto block = runPlaybackBlock (runner, snapshot, ppq, bpm, true, count);
            for (const auto event : block.midi)
                if (event.getMessage().isNoteOn())
                    attacks.push_back (sample + event.samplePosition);
                else if (event.getMessage().isNoteOff())
                    lastRelease = sample + event.samplePosition;
            ppq += count * bpm / (60.0 * 48000.0);
            sample += count;
        }
    }
    const auto expected = triplet ? std::vector<int> { 0, 2450, 4450 } : std::vector<int> { 0, 1200, 1950, 2700 };
    CHECK (attacks == expected);
    CHECK (lastRelease == (triplet ? 6226 : 3372));
}

TEST_CASE ("Swing and humanize ignore stale snapshot tempo during host playback", "[engine][transport][host-tempo]")
{
    EngineFixture fixture;
    fixture.clearAll();
    fixture.engine.setChannelCount (1);
    fixture.engine.setRate ("16n");
    fixture.engine.setSwing (64);
    fixture.engine.setTimingHumanize (80);
    for (int step = 0; step < 4; ++step)
        fixture.engine.setCell (0, 0, step, Cell { .enabled = true, .roll = 4 });

    const auto render = [&] (double storedTempo)
    {
        fixture.engine.setTempo (storedTempo);
        const auto snapshot = fixture.engine.makePlaybackSnapshot();
        MidiPlaybackRunner runner;
        runner.prepare (48000.0);
        std::vector<int> attacks;
        for (int sample = 0; sample < 12000; sample += 512)
        {
            const auto block = runPlaybackBlock (runner, snapshot, sample / 12000.0, 240.0, true, 512);
            for (const auto event : block.midi)
                if (event.getMessage().isNoteOn())
                    attacks.push_back (sample + event.samplePosition);
        }
        return attacks;
    };
    const auto expected = render (240.0);
    REQUIRE (expected.size() > 8);
    CHECK (render (90.0) == expected);
}

TEST_CASE ("Same-pitch retriggers turn off the old gate before the new attack", "[engine][transport][retrigger]")
{
    const int blockSize = GENERATE (512, 8192);
    EngineFixture fixture;
    fixture.clearAll();
    fixture.engine.setChannelCount (1);
    fixture.engine.setRate ("32n");
    fixture.engine.setTempo (120.0);
    fixture.engine.setCell (0, 0, 0, true, 90);
    fixture.engine.setCell (0, 0, 1, true, 110);
    const auto snapshot = fixture.engine.makePlaybackSnapshot();
    MidiPlaybackRunner runner;
    runner.prepare (48000.0);
    runner.queueAuditionNote ({ 36, 64, 2, 100 });
    std::vector<std::pair<int, bool>> sequenced, audition;
    for (int sample = 0; sample < 8192; sample += blockSize)
    {
        const auto block = runPlaybackBlock (runner, snapshot, sample / 24000.0, 120.0, true, blockSize);
        for (const auto event : block.midi)
        {
            const auto message = event.getMessage();
            auto& events = message.getChannel() == 1 ? sequenced : audition;
            events.emplace_back (sample + event.samplePosition, message.isNoteOn());
        }
    }
    CHECK (sequenced == std::vector<std::pair<int, bool>> { { 0, true }, { 3000, false }, { 3000, true }, { 7800, false } });
    CHECK (audition == std::vector<std::pair<int, bool>> { { 0, true }, { 4800, false } });
}

TEST_CASE ("Out-of-order nudges retrigger in audible order", "[engine][transport][retrigger]")
{
    EngineFixture fixture;
    fixture.clearAll();
    fixture.engine.setChannelCount (2);
    fixture.engine.setChannelNote (0, 36);
    fixture.engine.setChannelNote (1, 36);
    fixture.engine.setRate ("16n");
    fixture.engine.setTempo (120.0);
    fixture.engine.setCell (0, 0, 0, Cell { .enabled = true, .velocity = 90, .nudge = 50 });
    fixture.engine.setCell (0, 1, 0, Cell { .enabled = true, .velocity = 70 });
    const auto snapshot = fixture.engine.makePlaybackSnapshot();
    MidiPlaybackRunner runner;
    runner.prepare (48000.0);
    const auto block = runPlaybackBlock (runner, snapshot, 0.0, 120.0, true, 8192);
    std::vector<std::pair<int, int>> events;
    for (const auto event : block.midi)
        events.emplace_back (event.samplePosition, event.getMessage().isNoteOn() ? event.getMessage().getVelocity() : 0);
    CHECK (events == std::vector<std::pair<int, int>> { { 0, 70 }, { 3000, 0 }, { 3000, 90 }, { 7800, 0 } });
}

TEST_CASE ("Changing the current pattern releases queued hits from a spanned roll", "[engine][transport][realtime][triplets]")
{
    EngineFixture fixture;
    fixture.clearAll();
    fixture.engine.setChannelCount (1);
    fixture.engine.setRate ("16n");
    fixture.engine.setTempo (120.0);
    fixture.engine.setCell (0, 0, 0, Cell { .enabled = true, .roll = 3, .span = 8 });
    MidiPlaybackRunner runner;
    runner.prepare (48000.0);
    CHECK (countNoteOns (runPlaybackBlock (runner, fixture.engine.makePlaybackSnapshot(), 0.0, 120.0, true, 6000).midi) == 1);
    fixture.engine.setStaticSource (1);
    CHECK (countNoteOns (runPlaybackBlock (runner, fixture.engine.makePlaybackSnapshot(), 0.25, 120.0, true, 36000).midi) == 0);
}

TEST_CASE ("bipolar cell nudges move every roll hit by a percentage of the step", "[engine][transport][realtime][nudge]")
{
    const int nudge = GENERATE (-100, -50, -1, 0, 1, 50, 100);
    const int blockSize = GENERATE (64, 512, 4096, 13000);
    EngineFixture fixture;
    fixture.clearAll();
    fixture.engine.setChannelCount (1);
    fixture.engine.setGenerationMode (GenerationMode::staticSource);
    fixture.engine.setTempo (120.0);
    fixture.engine.setRate ("16n");
    fixture.engine.setCell (0, 0, 1, true, 100, 100, 1, 1, 2);
    fixture.engine.setCellNudge (0, 0, 1, nudge);
    const auto snapshot = fixture.engine.makePlaybackSnapshot();
    MidiPlaybackRunner runner;
    runner.prepare (48000.0);
    std::vector<int> ons;
    for (int sample = 0, block = 0; sample < 17000; ++block)
    {
        const int size = block % 2 == 0 ? blockSize : 73;
        const auto result = runPlaybackBlock (runner, snapshot, static_cast<double> (sample) / 24000.0, 120.0, true, size);
        for (const auto event : result.midi)
            if (event.getMessage().isNoteOn())
                ons.push_back (sample + event.samplePosition);
        sample += size;
    }
    CHECK (ons == std::vector<int> { 6000 + nudge * 60, 9000 + nudge * 60 });
}

TEST_CASE ("nudged generative playback is repeatable across different callback sizes", "[engine][transport][nudge]")
{
    EngineFixture fixture;
    fixture.clearAll();
    fixture.engine.setChannelCount (2);
    fixture.engine.setGenerationMode (GenerationMode::perChannel);
    fixture.engine.setRefreshSteps (4);
    fixture.engine.setTempo (120.0);
    fixture.engine.setRate ("16n");
    fixture.engine.setSwing (23);
    fixture.engine.setVelocityHumanize (11);
    fixture.engine.setTimingHumanize (12);
    for (int source = 0; source < 2; ++source)
        for (int channel = 0; channel < 2; ++channel)
            for (int step = 0; step < 16; ++step)
            {
                fixture.engine.setCell (source, channel, step, true, 75 + source * 20, 80, 2, 3, 2);
                fixture.engine.setCellNudge (source, channel, step, (step % 3 - 1) * 50);
            }
    const auto snapshot = fixture.engine.makePlaybackSnapshot();
    const auto render = [&] (int blockSize)
    {
        MidiPlaybackRunner runner;
        runner.prepare (48000.0);
        std::vector<std::tuple<int, int, int>> hits;
        for (int sample = 0; sample < 200000;)
        {
            const int size = std::min (blockSize, 200000 - sample);
            const auto result = runPlaybackBlock (runner, snapshot, static_cast<double> (sample) / 24000.0, 120.0, true, size);
            for (const auto event : result.midi)
                if (event.getMessage().isNoteOn())
                    hits.emplace_back (sample + event.samplePosition, event.getMessage().getNoteNumber(), event.getMessage().getVelocity());
            sample += size;
        }
        return hits;
    };
    const auto small = render (257);
    REQUIRE_FALSE (small.empty());
    CHECK (render (8189) == small);
}

TEST_CASE ("early loop-start cells wait for the host wrap without duplicate hits", "[engine][transport][nudge]")
{
    EngineFixture fixture;
    fixture.clearAll();
    fixture.engine.setChannelCount (1);
    fixture.engine.setGenerationMode (GenerationMode::staticSource);
    fixture.engine.setTempo (120.0);
    fixture.engine.setRate ("16n");
    fixture.engine.setCell (0, 0, 0, true, 100);
    fixture.engine.setCellNudge (0, 0, 0, -50);
    const auto snapshot = fixture.engine.makePlaybackSnapshot();
    MidiPlaybackRunner runner;
    runner.prepare (48000.0);
    std::vector<int> ons;
    constexpr int loopSamples = 24000;
    const HostLoopRange loop { true, 0.0, 1.0 };
    for (int sample = 0; sample < loopSamples * 3; sample += 300)
    {
        juce::MidiBuffer midi;
        runner.processBlock (snapshot, static_cast<double> (sample % loopSamples) / 24000.0,
                             120.0, true, 300, midi, {}, loop);
        for (const auto event : midi)
            if (event.getMessage().isNoteOn())
                ons.push_back (sample + event.samplePosition);
    }
    CHECK (ons == std::vector<int> { 0, 24000, 48000 });
}

TEST_CASE ("deferred roll notes and gates keep exact sample timing across buffer boundaries", "[engine][transport][realtime]")
{
    const int blockSize = GENERATE (64, 128, 512, 1024, 3000);
    const bool variableBlocks = GENERATE (false, true);
    CAPTURE (blockSize, variableBlocks);
    EngineFixture fixture;
    fixture.clearAll();
    fixture.engine.setChannelCount (1);
    fixture.engine.setStepCount (16);
    fixture.engine.setGenerationMode (GenerationMode::staticSource);
    fixture.engine.setTempo (120.0);
    fixture.engine.setRate ("16n");
    fixture.engine.setCell (0, 0, 0, true, 100, 100, 1, 0, false, 2);
    const auto snapshot = fixture.engine.makePlaybackSnapshot();
    MidiPlaybackRunner runner;
    runner.prepare (48000.0);
    std::vector<int> ons, offs;
    int block = 0;
    for (int sample = 0; sample < 7500; ++block)
    {
        const int size = variableBlocks && block % 2 != 0 ? 73 : blockSize;
        const auto result = runPlaybackBlock (runner, snapshot, static_cast<double> (sample) / 24000.0, 120.0, true, size);
        for (const auto event : result.midi)
        {
            const auto message = event.getMessage();
            if (message.isNoteOn())
                ons.push_back (sample + event.samplePosition);
            else if (message.isNoteOff())
                offs.push_back (sample + event.samplePosition);
        }
        sample += size;
    }
    REQUIRE (ons == std::vector<int> { 0, 3000 });
    REQUIRE (offs == std::vector<int> { 2688, 5688 });
}

TEST_CASE ("deferred swing and humanize timing matches a single block", "[engine][transport][realtime]")
{
    EngineFixture fixture;
    fixture.clearAll();
    fixture.engine.setChannelCount (1);
    fixture.engine.setStepCount (16);
    fixture.engine.setGenerationMode (GenerationMode::staticSource);
    fixture.engine.setTempo (120.0);
    fixture.engine.setRate ("16n");
    fixture.engine.setSwing (100);
    fixture.engine.setTimingHumanize (80);
    fixture.engine.setCell (0, 0, 1, true, 100, 100, 1, 0, false, 4);
    const auto snapshot = fixture.engine.makePlaybackSnapshot();
    auto timestamps = [&] (int blockSize) {
        MidiPlaybackRunner runner;
        runner.prepare (48000.0);
        std::vector<std::pair<int, bool>> events;
        for (int sample = 0; sample < 18000; sample += blockSize)
        {
            const auto result = runPlaybackBlock (runner, snapshot, static_cast<double> (sample) / 24000.0, 120.0, true, blockSize);
            for (const auto event : result.midi)
                events.emplace_back (sample + event.samplePosition, event.getMessage().isNoteOn());
        }
        return events;
    };
    const auto expected = timestamps (18000);
    REQUIRE (expected.size() == 8);
    REQUIRE (timestamps (64) == expected);
    REQUIRE (timestamps (512) == expected);
    REQUIRE (timestamps (3000) == expected);
}

TEST_CASE ("triangular timing humanize clusters near each swung or straight hit including rolls", "[engine][transport][realtime][humanize]")
{
    const int swing = GENERATE (0, 30);
    const int roll = GENERATE (1, 2);
    const int nudge = GENERATE (0, -100);
    CAPTURE (swing, roll, nudge);
    EngineFixture fixture;
    fixture.clearAll();
    fixture.engine.setChannelCount (1);
    fixture.engine.setStepCount (16);
    fixture.engine.setGenerationMode (GenerationMode::staticSource);
    fixture.engine.setTempo (120.0);
    fixture.engine.setRate ("16n");
    fixture.engine.setSwing (swing);
    fixture.engine.setTimingHumanize (40);
    for (int step = 0; step < 16; ++step)
    {
        fixture.engine.setCell (0, 0, step, true, 100, 100, 1, 1, roll);
        fixture.engine.setCellNudge (0, 0, step, nudge);
    }
    const auto snapshot = fixture.engine.makePlaybackSnapshot();
    constexpr int stepSamples = 6000;
    constexpr int stepCount = 128;
    const auto render = [&] (int blockSize)
    {
        MidiPlaybackRunner runner;
        runner.prepare (48000.0);
        std::vector<int> hits;
        for (int sample = 0; sample < (stepCount + 2) * stepSamples; sample += blockSize)
        {
            juce::MidiBuffer midi;
            runner.processBlock (snapshot, static_cast<double> (sample) / 24000.0,
                                 120.0, true, blockSize, midi, {}, {}, 0.0, stepCount);
            for (const auto event : midi)
                if (event.getMessage().isNoteOn())
                    hits.push_back (sample + event.samplePosition);
        }
        return hits;
    };
    const auto hits = render (64);
    REQUIRE (hits.size() == static_cast<size_t> (stepCount * roll));
    CHECK (render (8189) == hits);
    for (int rollIndex = 0; rollIndex < roll; ++rollIndex)
    {
        int early = 0, late = 0, insideHalfRange = 0;
        double sum = 0.0;
        for (int step = 2; step < stepCount; ++step)
        {
            const double position = step + static_cast<double> (rollIndex) / roll;
            const double center = (position + swingDelayStepsForPosition (position, swing, snapshot.swingSubdivisionIndex)
                                   + static_cast<double> (nudge) / 100.0) * stepSamples;
            const double offset = hits[static_cast<size_t> (step * roll + rollIndex)] - center;
            CHECK (std::abs (offset) <= 720.5);
            early += offset < -0.5 ? 1 : 0;
            late += offset > 0.5 ? 1 : 0;
            insideHalfRange += std::abs (offset) <= 360.0 ? 1 : 0;
            sum += offset;
        }
        // A fixed random phase exercises both halves without requiring exact equal counts.
        CHECK (early > 40);
        CHECK (late > 40);
        const double innerShare = static_cast<double> (insideHalfRange) / (stepCount - 2);
        CHECK (std::abs (innerShare - 0.75) < 0.12);
        CHECK (std::abs (sum / (stepCount - 2)) < 112.5);
    }
}

TEST_CASE ("humanized early hits respect host loop boundaries regardless of buffer size", "[engine][transport][humanize]")
{
    const int nudge = GENERATE (0, -100);
    EngineFixture fixture;
    fixture.clearAll();
    fixture.engine.setChannelCount (1);
    fixture.engine.setGenerationMode (GenerationMode::staticSource);
    fixture.engine.setTempo (120.0);
    fixture.engine.setRate ("16n");
    fixture.engine.setTimingHumanize (100);
    for (int step = 0; step < 4; ++step)
    {
        fixture.engine.setCell (0, 0, step, true, 100);
        fixture.engine.setCellNudge (0, 0, step, nudge);
    }
    const auto snapshot = fixture.engine.makePlaybackSnapshot();
    const auto render = [&] (int blockSize, bool looping)
    {
        MidiPlaybackRunner runner;
        runner.prepare (48000.0);
        std::vector<int> hits;
        constexpr int loopSamples = 24000;
        for (int sample = 0; sample < loopSamples * 8;)
        {
            const int count = std::min (blockSize, loopSamples - sample % loopSamples);
            juce::MidiBuffer midi;
            auto state = snapshot;
            if (! looping)
                state.stepCount = 4;
            runner.processBlock (state, static_cast<double> (looping ? sample % loopSamples : sample) / 24000.0,
                                 120.0, true, count, midi, {}, { looping, 0.0, 1.0 }, 0.0,
                                 looping ? std::nullopt : std::optional<int> { 32 });
            for (const auto event : midi)
                if (event.getMessage().isNoteOn())
                    hits.push_back (sample + event.samplePosition);
            sample += count;
        }
        return hits;
    };
    auto expected = render (64, false);
    REQUIRE (expected.size() == 32);
    for (size_t i = 0; i < expected.size(); ++i)
        expected[i] = std::max (expected[i], static_cast<int> (i / 4) * 24000);
    CHECK (render (64, true) == expected);
    CHECK (render (3000, true) == expected);
}

TEST_CASE ("host loop downbeats never anticipate the wrap or disappear between callbacks", "[engine][transport][humanize][loop-boundary]")
{
    const int loopSteps = GENERATE (1, 4, 16);
    const int blockSize = GENERATE (64, 512, 700, 4096);
    const int nudge = GENERATE (0, -100);
    CAPTURE (loopSteps, blockSize, nudge);
    EngineFixture fixture;
    fixture.clearAll();
    fixture.engine.setChannelCount (1);
    fixture.engine.setStepCount (loopSteps);
    fixture.engine.setGenerationMode (GenerationMode::staticSource);
    fixture.engine.setTempo (120.0);
    fixture.engine.setRate ("16n");
    fixture.engine.setTimingHumanize (100);
    fixture.engine.setCell (0, 0, 0, true, 100);
    fixture.engine.setCellNudge (0, 0, 0, nudge);
    const auto snapshot = fixture.engine.makePlaybackSnapshot();
    const int loopSamples = loopSteps * 6000;
    const auto render = [&] (bool looping)
    {
        MidiPlaybackRunner runner;
        runner.prepare (48000.0);
        std::vector<int> hits;
        for (int sample = 0; sample < loopSamples * 8; sample += blockSize)
        {
            juce::MidiBuffer midi;
            const int count = std::min (blockSize, loopSamples * 8 - sample);
            runner.processBlock (snapshot, static_cast<double> (looping ? sample % loopSamples : sample) / 24000.0,
                                 120.0, true, count, midi, {}, { looping, 0.0, loopSteps * 0.25 }, 0.0,
                                 looping ? std::nullopt : std::optional<int> { loopSteps * 8 });
            for (const auto event : midi)
                if (event.getMessage().isNoteOn())
                    hits.push_back (sample + event.samplePosition);
        }
        return hits;
    };
    auto expected = render (false);
    REQUIRE (expected.size() == 8);
    for (size_t i = 0; i < expected.size(); ++i)
        expected[i] = std::max (expected[i], static_cast<int> (i) * loopSamples);
    CHECK (render (true) == expected);
}

TEST_CASE ("the initial host loop downbeat cannot be humanized into the lead-in", "[engine][transport][humanize][loop-boundary]")
{
    const double loopStart = GENERATE (0.0, 4.0);
    const int blockSize = GENERATE (64, 512, 700);
    CAPTURE (loopStart, blockSize);
    EngineFixture fixture;
    fixture.clearAll();
    fixture.engine.setChannelCount (1);
    fixture.engine.setStepCount (4);
    fixture.engine.setGenerationMode (GenerationMode::staticSource);
    fixture.engine.setTempo (120.0);
    fixture.engine.setRate ("16n");
    fixture.engine.setVelocityHumanize (11);
    fixture.engine.setTimingHumanize (100);
    fixture.engine.setCell (0, 0, 0, true, 100);
    const auto snapshot = fixture.engine.makePlaybackSnapshot();
    const auto render = [&] (bool reportLoop)
    {
        MidiPlaybackRunner runner;
        runner.prepare (48000.0);
        std::vector<int> hits;
        for (int sample = 0; sample < 12000; sample += blockSize)
        {
            juce::MidiBuffer midi;
            runner.processBlock (snapshot, loopStart - 0.25 + static_cast<double> (sample) / 24000.0,
                                 120.0, true, blockSize, midi, {}, { reportLoop, loopStart, loopStart + 1.0 });
            for (const auto event : midi)
                if (event.getMessage().isNoteOn())
                    hits.push_back (sample + event.samplePosition);
        }
        return hits;
    };
    const auto unbounded = render (false);
    REQUIRE (unbounded.size() == 1);
    REQUIRE (unbounded.front() < 6000);
    CHECK (render (true) == std::vector<int> { 6000 });
}

TEST_CASE ("audition note gate expires at its exact sample deadline", "[engine][transport][realtime]")
{
    MidiPlaybackRunner runner;
    runner.prepare (48000.0);
    runner.queueAuditionNote ({ 42, 100, 1, 100, 0.0 });
    PlaybackSnapshot snapshot;
    std::vector<int> offs;
    int sample = 0;
    for (const int blockSize : { 512, 128, 1024, 64, 2048, 2048 })
    {
        const auto result = runPlaybackBlock (runner, snapshot, 0.0, 120.0, false, blockSize);
        for (const auto event : result.midi)
            if (event.getMessage().isNoteOff())
                offs.push_back (sample + event.samplePosition);
        sample += blockSize;
    }
    REQUIRE (offs == std::vector<int> { 4800 });
}

TEST_CASE ("midi playback emits kick on first transport step", "[engine][transport]")
{
    EngineFixture fixture;
    fixture.clearAll();
    fixture.engine.setStepCount (16);
    fixture.engine.setChannelCount (1);
    fixture.engine.setGenerationMode (GenerationMode::staticSource);
    fixture.engine.setRate ("16n");
    fixture.engine.setTempo (120.0);
    fixture.engine.setCell (0, 0, 0, true, 100, 100, 1);

    ksh::MidiPlaybackRunner runner;
    runner.prepare (44100.0);

    const auto result = runPlaybackBlock (runner, fixture.engine.makePlaybackSnapshot(), 0.0, 120.0, true, 512);

    REQUIRE (countNoteOns (result.midi) == 1);
    REQUIRE (containsNoteOn (result.midi, 36));
    REQUIRE (result.noteHitCount == 1);
}

TEST_CASE ("midi playback does not emit while stopped", "[engine][transport]")
{
    EngineFixture fixture;
    fixture.clearAll();
    fixture.engine.setCell (0, 0, 0, true, 100, 100, 1);

    ksh::MidiPlaybackRunner runner;
    runner.prepare (44100.0);

    const auto result = runPlaybackBlock (runner, fixture.engine.makePlaybackSnapshot(), 0.0, 120.0, false, 512);

    REQUIRE (countNoteOns (result.midi) == 0);
    REQUIRE (result.noteHitCount == 0);
}

TEST_CASE ("midi playback keeps cycle one active", "[engine][transport]")
{
    EngineFixture fixture;
    fixture.clearAll();
    fixture.engine.setStepCount (1);
    fixture.engine.setChannelCount (1);
    fixture.engine.setCell (0, 0, 0, true, 100, 100, 1, 0);

    ksh::MidiPlaybackRunner runner;
    runner.prepare (44100.0);

    const auto result = runPlaybackBlock (runner, fixture.engine.makePlaybackSnapshot(), 0.0, 120.0, true, 512);

    REQUIRE (countNoteOns (result.midi) == 1);
    REQUIRE (result.noteHitCount == 1);
}

TEST_CASE ("midi playback applies an inspector cycle pattern independently to multiple steps", "[engine][transport]")
{
    EngineFixture fixture;
    fixture.clearAll();
    fixture.engine.setStepCount (8);
    fixture.engine.setChannelCount (1);
    fixture.engine.setGenerationMode (GenerationMode::staticSource);
    fixture.engine.setRate ("16n");
    fixture.engine.setTempo (120.0);

    for (int step = 2; step <= 5; ++step)
        fixture.engine.setCell (0, 0, step, true, 100, 100, 3, 0b100);

    ksh::MidiPlaybackRunner runner;
    runner.prepare (44100.0);

    const auto snapshot = fixture.engine.makePlaybackSnapshot();
    const double beatsPerStep = snapshot.beatsPerStep;
    std::vector<int> hitSteps;

    for (int step = 0; step < 24; ++step)
    {
        const auto result = runPlaybackBlock (runner,
                                              snapshot,
                                              static_cast<double> (step) * beatsPerStep,
                                              120.0,
                                              true,
                                              512);

        if (countNoteOns (result.midi) > 0)
            hitSteps.push_back (step);
        for (size_t hit = 0; hit < result.noteHitCount; ++hit)
            CHECK (result.noteHits[hit].uiCycleStep == 3);
    }

    REQUIRE (hitSteps == std::vector<int> { 18, 19, 20, 21 });
}

TEST_CASE ("Probability only fires on the fourth visit of cycle-gated steps", "[engine][transport][cycle]")
{
    const int trackLength = GENERATE (4, 16);
    const bool split = GENERATE (false, true);
    EngineFixture fixture;
    fixture.clearAll();
    fixture.engine.setChannelCount (1);
    fixture.engine.setStepCount (16);
    fixture.engine.setChannelLoopLength (0, trackLength);
    fixture.engine.setGenerationMode (GenerationMode::staticSource);
    fixture.engine.setRate ("16n");

    for (int step = 0; step < 4; ++step)
    {
        Cell cell { .enabled = true, .probability = 75, .cycle = 4, .cycleMask = 0b1000 };
        if (split)
        {
            cell = Cell { .enabled = true, .roll = 2 };
            for (int part = 0; part < cell.roll; ++part)
            {
                auto& gate = cell.splitGates[static_cast<size_t> (part)];
                gate.setCycle (4, 0b1000);
                gate.setProbability (75);
            }
        }
        fixture.engine.setCell (0, 0, step, cell);
    }

    const auto snapshot = fixture.engine.makePlaybackSnapshot();
    MidiPlaybackRunner runner;
    runner.prepare (48000.0);
    constexpr int stepSamples = 6000;
    constexpr int blockSize = 503;
    const int trackSamples = trackLength * stepSamples;
    const int endSample = 16 * 4 * stepSamples;
    int hits = 0;
    for (int start = 0; start < endSample; start += blockSize)
    {
        const auto block = runPlaybackBlock (runner, snapshot, start / 24000.0, 120.0, true,
                                             std::min (blockSize, endSample - start));
        for (const auto event : block.midi)
            if (event.getMessage().isNoteOn())
            {
                const int trackPass = (start + event.samplePosition) / trackSamples + 1;
                CHECK (trackPass % 4 == 0);
                ++hits;
            }
    }
    CHECK (hits > 0);
}

TEST_CASE ("Returning mid-loop to a pattern resumes each step's cycle phase", "[engine][transport][cycle]")
{
    const bool midiLaunch = GENERATE (false, true);
    EngineFixture fixture;
    fixture.clearAll();
    fixture.engine.setChannelCount (1);
    fixture.engine.setGenerationMode (GenerationMode::staticSource);
    for (int source : { 1, 0 })
    {
        fixture.engine.setStaticSource (source);
        fixture.engine.setStepCount (2);
        fixture.engine.setChannelLoopLength (0, 2);
        fixture.engine.setRate ("16n");
    }
    for (int step = 0; step < 2; ++step)
        fixture.engine.setCell (0, 0, step, Cell { .enabled = true, .probability = 75, .cycle = 4, .cycleMask = 0b1000 });
    fixture.engine.setCell (1, 0, 1, Cell { .enabled = true, .velocity = 32 });

    MidiPlaybackRunner runner;
    runner.prepare (48000.0);
    std::vector<int> patternOnePhases;
    std::vector<int> patternOneHits;
    for (int step = 0; step < 10; ++step)
    {
        CAPTURE (midiLaunch, step);
        // Leave after the first step's third visit and return before its fourth.
        const int selection = step == 5 ? 1 : step == 6 ? 0 : -1;
        MidiPatternSelectionBlock selections;
        if (selection >= 0)
        {
            if (midiLaunch)
                selections.add (0, selection);
            else
                fixture.engine.setStaticSource (selection);
        }

        juce::MidiBuffer midi;
        const auto played = runner.processBlock (fixture.engine.makePlaybackSnapshot(), step * 0.25, 120.0, true, 6000, midi, selections);
        REQUIRE (played.cycleVisitCount == 1);
        const auto& visit = played.cycleVisits[0];
        CHECK (visit.source == (step == 5 ? 2 : 1));
        if (visit.source == 1)
        {
            patternOnePhases.push_back (visit.cycleStep);
            if (countNoteOns (midi) > 0)
                patternOneHits.push_back (step);
        }
        if (midiLaunch && selection >= 0)
            fixture.engine.setStaticSource (selection);
    }
    CHECK (patternOnePhases == std::vector { 1, 1, 2, 2, 3, 4, 3, 1, 4 });
    CHECK (patternOneHits == std::vector { 6, 9 });
}

TEST_CASE ("cycle feedback reports inactive turns without emitting notes", "[engine][transport]")
{
    EngineFixture fixture;
    fixture.clearAll();
    fixture.engine.setStepCount (1);
    fixture.engine.setChannelCount (1);
    fixture.engine.setGenerationMode (GenerationMode::staticSource);
    fixture.engine.setCell (0, 0, 0, true, 100, 100, 3, 0b101);
    const auto snapshot = fixture.engine.makePlaybackSnapshot();
    MidiPlaybackRunner runner;
    runner.prepare (44100.0);

    for (int turn = 0; turn < 6; ++turn)
    {
        const auto result = runPlaybackBlock (runner, snapshot, turn * snapshot.beatsPerStep, 120.0, true, 512);
        REQUIRE (result.cycleVisitCount == 1);
        const auto& visit = result.cycleVisits[0];
        CHECK (visit.source == 1);
        CHECK (visit.channel == 1);
        CHECK (visit.step == 1);
        CHECK (visit.cycleStep == turn % 3 + 1);
        CHECK (countNoteOns (result.midi) == (turn % 3 == 1 ? 0 : 1));
        CHECK (result.noteHitCount == (turn % 3 == 1 ? 0 : 1));
    }
}

TEST_CASE ("midi playback resets cycle phases when the playback definition changes", "[engine][transport]")
{
    EngineFixture fixture;
    fixture.clearAll();
    fixture.engine.setStepCount (2);
    fixture.engine.setChannelCount (1);
    fixture.engine.setGenerationMode (GenerationMode::staticSource);
    fixture.engine.setRate ("16n");
    fixture.engine.setTempo (120.0);
    fixture.engine.setCell (0, 0, 0, true, 100, 100, 3, 0b001);
    fixture.engine.setCell (0, 0, 1, true, 100, 100, 1, 0b001);

    ksh::MidiPlaybackRunner runner;
    runner.prepare (44100.0);

    const auto initialSnapshot = fixture.engine.makePlaybackSnapshot();
    const double beatsPerStep = initialSnapshot.beatsPerStep;

    [[maybe_unused]] const auto first = runPlaybackBlock (runner, initialSnapshot, 0.0, 120.0, true, 512);
    [[maybe_unused]] const auto second = runPlaybackBlock (runner, initialSnapshot, beatsPerStep, 120.0, true, 512);
    [[maybe_unused]] const auto third = runPlaybackBlock (runner, initialSnapshot, 2.0 * beatsPerStep, 120.0, true, 512);

    fixture.engine.setCellCycleMask (0, 0, 0, 0b100);
    fixture.engine.setCellCycle (0, 0, 1, 3);
    fixture.engine.setCellCycleMask (0, 0, 1, 0b100);
    const auto updatedSnapshot = fixture.engine.makePlaybackSnapshot();
    std::vector<int> hitSteps;

    for (int step = 3; step <= 8; ++step)
    {
        const auto result = runPlaybackBlock (runner,
                                              updatedSnapshot,
                                              static_cast<double> (step) * beatsPerStep,
                                              120.0,
                                              true,
                                              512);

        if (countNoteOns (result.midi) > 0)
            hitSteps.push_back (step);
    }

    REQUIRE (hitSteps == std::vector<int> { 7, 8 });
}

TEST_CASE ("midi playback preserves cycle phases across fresh snapshots", "[engine][transport]")
{
    EngineFixture fixture;
    fixture.clearAll();
    fixture.engine.setStepCount (1);
    fixture.engine.setChannelCount (1);
    fixture.engine.setGenerationMode (GenerationMode::staticSource);
    fixture.engine.setRate ("16n");
    fixture.engine.setTempo (120.0);
    fixture.engine.setCell (0, 0, 0, true, 100, 100, 3, 0b001);

    ksh::MidiPlaybackRunner runner;
    runner.prepare (44100.0);

    const double beatsPerStep = fixture.engine.beatsPerStep();
    std::vector<int> hitSteps;

    for (int step = 0; step < 6; ++step)
    {
        const auto result = runPlaybackBlock (runner,
                                              fixture.engine.makePlaybackSnapshot(),
                                              static_cast<double> (step) * beatsPerStep,
                                              120.0,
                                              true,
                                              512);

        if (countNoteOns (result.midi) > 0)
            hitSteps.push_back (step);
    }

    REQUIRE (hitSteps == std::vector<int> { 0, 3 });
}

TEST_CASE ("audition note emits while transport stopped", "[engine][transport]")
{
    EngineFixture fixture;
    fixture.clearAll();

    ksh::MidiPlaybackRunner runner;
    runner.prepare (44100.0);

    runner.queueAuditionNote ({ 42, 100, 1, 100, 0.0 });

    const auto result = runPlaybackBlock (runner, fixture.engine.makePlaybackSnapshot(), 0.0, 120.0, false, 512);

    REQUIRE (countNoteOns (result.midi) == 1);
    REQUIRE (containsNoteOn (result.midi, 42));
}

TEST_CASE ("midi playback does not emit when device inactive", "[engine][transport]")
{
    EngineFixture fixture;
    fixture.clearAll();
    fixture.engine.setCell (0, 0, 0, true, 100, 100, 1);
    fixture.engine.setDeviceActive (false);

    ksh::MidiPlaybackRunner runner;
    runner.prepare (44100.0);

    const auto result = runPlaybackBlock (runner, fixture.engine.makePlaybackSnapshot(), 0.0, 120.0, true, 512);

    REQUIRE (countNoteOns (result.midi) == 0);
}

TEST_CASE ("midi playback emits note_hit for step 1 on every loop wrap", "[engine][transport]")
{
    EngineFixture fixture;
    fixture.clearAll();
    fixture.engine.setStepCount (4);
    fixture.engine.setChannelCount (1);
    fixture.engine.setGenerationMode (GenerationMode::staticSource);
    fixture.engine.setRate ("16n");
    fixture.engine.setTempo (120.0);
    fixture.engine.setCell (0, 0, 0, true, 100, 100, 1);
    fixture.engine.setCell (0, 0, 2, true, 100, 100, 1);
    fixture.engine.generateWindow (0, 4, true);

    ksh::MidiPlaybackRunner runner;
    runner.prepare (44100.0);

    const auto snapshot = fixture.engine.makePlaybackSnapshot();
    const double beatsPerStep = snapshot.beatsPerStep;
    int step1Hits = 0;

    for (int globalStep = 0; globalStep < 12; ++globalStep)
    {
        const auto result = runPlaybackBlock (runner,
                                              snapshot,
                                              static_cast<double> (globalStep) * beatsPerStep,
                                              120.0,
                                              true,
                                              512);

        if (globalStep % 4 == 0)
        {
            REQUIRE (countNoteOns (result.midi) == 1);
            REQUIRE (result.noteHitCount == 1);
            REQUIRE (result.noteHits[0].uiGeneratedStep == 1);
            REQUIRE (result.noteHits[0].uiSourceStep == 1);
            ++step1Hits;
        }
    }

    REQUIRE (step1Hits == 3);
}

TEST_CASE ("midi playback does not emit on transport jump", "[engine][transport]")
{
    EngineFixture fixture;
    fixture.clearAll();
    fixture.engine.setStepCount (4);
    fixture.engine.setChannelCount (1);
    fixture.engine.setGenerationMode (GenerationMode::staticSource);
    fixture.engine.setRate ("16n");
    fixture.engine.setCell (0, 0, 0, true, 100, 100, 1);
    fixture.engine.setCell (0, 0, 1, true, 100, 100, 1);
    fixture.engine.setCell (0, 0, 2, true, 100, 100, 1);
    fixture.engine.setCell (0, 0, 3, true, 100, 100, 1);
    fixture.engine.generateWindow (0, 4, true);

    ksh::MidiPlaybackRunner runner;
    runner.prepare (44100.0);

    const auto snapshot = fixture.engine.makePlaybackSnapshot();
    [[maybe_unused]] const auto first = runPlaybackBlock (runner, snapshot, 0.0, 120.0, true, 512);
    const auto jumped = runPlaybackBlock (runner, snapshot, 0.8, 120.0, true, 512);

    REQUIRE (countNoteOns (jumped.midi) == 0);
    REQUIRE (jumped.currentStepOneBased == 4);

    const auto nextBoundary = runPlaybackBlock (runner, snapshot, 1.0, 120.0, true, 512);
    REQUIRE (countNoteOns (nextBoundary.midi) == 1);
    REQUIRE (nextBoundary.currentStepOneBased == 1);
}

TEST_CASE ("midi playback emits the landing step when a jump lands on its boundary", "[engine][transport]")
{
    EngineFixture fixture;
    fixture.clearAll();
    fixture.engine.setStepCount (4);
    fixture.engine.setChannelCount (1);
    fixture.engine.setGenerationMode (GenerationMode::staticSource);
    fixture.engine.setRate ("16n");
    fixture.engine.setCell (0, 0, 0, true, 100, 100, 1);
    fixture.engine.setCell (0, 0, 3, true, 100, 100, 1);

    ksh::MidiPlaybackRunner runner;
    runner.prepare (44100.0);

    const auto snapshot = fixture.engine.makePlaybackSnapshot();
    [[maybe_unused]] const auto first = runPlaybackBlock (runner, snapshot, 0.0, 120.0, true, 512);
    const auto jumped = runPlaybackBlock (runner, snapshot, 0.75, 120.0, true, 512);

    REQUIRE (countNoteOns (jumped.midi) == 1);
    REQUIRE (jumped.noteHitCount == 1);
    REQUIRE (jumped.noteHits[0].uiGeneratedStep == 4);
}

namespace
{
struct LoopRunEvents
{
    std::vector<int> kickSamples;
    int snares = 0;
};

// Plays a continuous transport that the "host" wraps from loopEnd to loopStart
// without splitting the block at the wrap point.
LoopRunEvents runHostLoop (const PlaybackSnapshot& snapshot, const HostLoopRange& reportedLoop, double loopEnd, int passes)
{
    MidiPlaybackRunner runner;
    runner.prepare (48000.0);
    constexpr int blockSize = 700;
    const int loopSamples = juce::roundToInt (loopEnd * 24000.0);
    LoopRunEvents events;
    // Keep internal wraps unsplit. End the last callback exactly at the
    // requested duration, otherwise it includes the next pass's downbeat.
    for (int sample = 0; sample < loopSamples * passes; sample += blockSize)
    {
        juce::MidiBuffer midi;
        const int count = std::min (blockSize, loopSamples * passes - sample);
        runner.processBlock (snapshot, (sample % loopSamples) / 24000.0, 120.0, true, count, midi, {}, reportedLoop);

        for (const auto metadata : midi)
        {
            const auto message = metadata.getMessage();

            if (message.isNoteOn() && message.getNoteNumber() == 36)
                events.kickSamples.push_back (sample + metadata.samplePosition);
            else if (message.isNoteOn() && message.getNoteNumber() == 38)
                ++events.snares;
        }
    }

    return events;
}
} // namespace

TEST_CASE ("host loop wraps play the loop-start step every pass and never the loop-end step", "[engine][transport]")
{
    EngineFixture fixture;
    fixture.clearAll();
    fixture.engine.setStepCount (8);
    fixture.engine.setChannelCount (2);
    fixture.engine.setGenerationMode (GenerationMode::staticSource);
    fixture.engine.setRate ("16n");
    fixture.engine.setTempo (120.0);
    fixture.engine.setChannelNote (0, 36);
    fixture.engine.setChannelNote (1, 38);
    fixture.engine.setCell (0, 0, 0, true, 100, 100, 1);
    fixture.engine.setCell (0, 1, 4, true, 100, 100, 1);
    const auto snapshot = fixture.engine.makePlaybackSnapshot();

    const auto events = runHostLoop (snapshot, { true, 0.0, 1.0 }, 1.0, 6);

    REQUIRE (events.kickSamples == std::vector<int> { 0, 24000, 48000, 72000, 96000, 120000 });
    REQUIRE (events.snares == 0);
}

TEST_CASE ("Plain host loops schedule notes and CC at the wrap sample", "[engine][transport][loop-boundary]")
{
    const int blockSize = GENERATE (64, 512, 700, 4096);
    const int startStep = GENERATE (0, 4);
    EngineFixture fixture;
    fixture.clearAll();
    fixture.engine.setChannelCount (2);
    fixture.engine.setStepCount (16);
    fixture.engine.setGenerationMode (GenerationMode::staticSource);
    fixture.engine.setRate ("16n");
    fixture.engine.setTimingHumanize (0);
    fixture.engine.setChannelController (1, true, 74, 4);
    fixture.engine.setCell (0, 0, startStep, true, 90);
    fixture.engine.setCell (0, 1, startStep, Cell { .enabled = true, .ccValue = 55 });
    fixture.engine.setCell (0, 0, startStep + 4, true, 100);
    const auto snapshot = fixture.engine.makePlaybackSnapshot();
    REQUIRE_FALSE (snapshot.hasEarlyCells);
    MidiPlaybackRunner runner;
    runner.prepare (48000.0);
    const double start = startStep * 0.25;
    const HostLoopRange loop { true, start, start + 1.0 };
    std::vector<int> notes, controls;
    for (int sample = 0; sample < 96000; sample += blockSize)
    {
        juce::MidiBuffer midi;
        runner.processBlock (snapshot, start + (sample % 24000) / 24000.0, 120.0, true,
                             std::min (blockSize, 96000 - sample), midi, {}, loop);
        for (const auto event : midi)
        {
            if (event.getMessage().isNoteOn()) notes.push_back (sample + event.samplePosition);
            if (event.getMessage().isController()) controls.push_back (sample + event.samplePosition);
        }
    }
    const std::vector<int> expected { 0, 24000, 48000, 72000 };
    CHECK (notes == expected);
    CHECK (controls == expected);
}

TEST_CASE ("Bypassed pads and stale auditions never burst on resume", "[engine][transport][audition]")
{
    EngineFixture fixture;
    fixture.clearAll();
    const auto snapshot = fixture.engine.makePlaybackSnapshot();
    MidiPlaybackRunner runner;
    runner.prepare (48000.0);
    juce::MidiBuffer midi;
    runner.queueAuditionNote ({ 36, 100, 1, 100 });
    runner.suspend (midi);
    runner.queueAuditionNote ({ 38, 100, 1, 100 });
    runner.processBlock (snapshot, 0.0, 120.0, false, 512, midi);
    CHECK (countNoteOns (midi) == 0);
    runner.queueAuditionNote ({ 40, 100, 1, 100, 0.0, 1000.0 });
    runner.queueAuditionNote ({ 42, 100, 1, 100, 0.0, 1495.0 });
    midi.clear();
    runner.processBlock (snapshot, 0.0, 120.0, false, 512, midi, {}, {}, 1500.0);
    REQUIRE (countNoteOns (midi) == 1);
    CHECK ((*midi.begin()).getMessage().getNoteNumber() == 42);
    CHECK ((*midi.begin()).samplePosition == 272);
}

TEST_CASE ("host loop wraps keep cycle phases running", "[engine][transport]")
{
    EngineFixture fixture;
    fixture.clearAll();
    fixture.engine.setStepCount (4);
    fixture.engine.setChannelCount (1);
    fixture.engine.setGenerationMode (GenerationMode::staticSource);
    fixture.engine.setRate ("16n");
    fixture.engine.setTempo (120.0);
    fixture.engine.setChannelNote (0, 36);
    fixture.engine.setCell (0, 0, 0, true, 100, 100, 2, 0b10);
    const auto snapshot = fixture.engine.makePlaybackSnapshot();

    const auto events = runHostLoop (snapshot, { true, 0.0, 1.0 }, 1.0, 6);

    REQUIRE (events.kickSamples == std::vector<int> { 24000, 72000, 120000 });
}

TEST_CASE ("Off-grid transport entry keeps upcoming hits on their original timeline", "[engine][transport][off-grid]")
{
    const int swing = GENERATE (0, 50);
    EngineFixture fixture;
    fixture.clearAll();
    fixture.engine.setStepCount (16);
    fixture.engine.setChannelCount (2);
    fixture.engine.setGenerationMode (GenerationMode::staticSource);
    fixture.engine.setRate ("16n");
    fixture.engine.setSwing (swing);
    fixture.engine.setCell (0, 0, 1, Cell { .enabled = true, .roll = 4 });
    fixture.engine.setCell (0, 1, 1, Cell { .enabled = true });
    fixture.engine.setCell (0, 0, 2, Cell { .enabled = true });
    const auto snapshot = fixture.engine.makePlaybackSnapshot();

    constexpr int start = 7200, end = 12500;
    const auto attacks = [] (const juce::MidiBuffer& midi, int from, int origin)
    {
        std::vector<std::pair<int, int>> result;
        for (const auto event : midi)
            if (event.samplePosition >= from && event.getMessage().isNoteOn())
                result.emplace_back (origin + event.samplePosition, event.getMessage().getNoteNumber());
        return result;
    };
    MidiPlaybackRunner reference;
    reference.prepare (48000.0);
    const auto full = runPlaybackBlock (reference, snapshot, 0, 120.0, true, end);
    const auto expected = attacks (full.midi, start, 0);
    REQUIRE (expected.size() > 1);

    MidiPlaybackRunner runner;
    runner.prepare (48000.0);
    int launchSample = 0;
    SECTION ("Press Play") {}
    SECTION ("Resume after bypass")
    {
        runPlaybackBlock (runner, snapshot, 0, 120.0, true, 128);
        juce::MidiBuffer muted;
        runner.suspend (muted);
    }
    SECTION ("Reactivate the device")
    {
        runPlaybackBlock (runner, snapshot, 0, 120.0, true, 128);
        auto inactiveSnapshot = snapshot;
        inactiveSnapshot.deviceActive = false;
        runPlaybackBlock (runner, inactiveSnapshot, 128.0 / 24000.0, 120.0, true, 128);
    }
    SECTION ("Start inside the audio callback") { launchSample = 64; }
    const int origin = start - launchSample;
    juce::MidiBuffer midi;
    runner.processBlock (snapshot, origin / 24000.0, 120.0, true, 256, midi, {}, {}, 0.0, {}, launchSample);
    const auto following = runPlaybackBlock (runner, snapshot, (origin + 256) / 24000.0, 120.0, true, end - origin - 256);
    auto actual = attacks (midi, 0, origin);
    const auto rest = attacks (following.midi, 0, origin + 256);
    actual.insert (actual.end(), rest.begin(), rest.end());
    CHECK (actual == expected);

    runner.reset();
    midi.clear();
    runner.processBlock (snapshot, 0.5, 120.0, true, 64, midi);
    REQUIRE (countNoteOns (midi) == 1);
    CHECK ((*midi.begin()).samplePosition == 0);
}

TEST_CASE ("Changing the live rate rebases scheduling at the new grid", "[engine][transport][rate-change]")
{
    const bool faster = GENERATE (true, false);
    const bool wrapping = GENERATE (true, false);
    EngineFixture fixture;
    fixture.clearAll();
    fixture.engine.setStepCount (16);
    fixture.engine.setChannelCount (1);
    fixture.engine.setGenerationMode (GenerationMode::staticSource);
    fixture.engine.setTempo (120.0);
    fixture.engine.setRate (faster ? "16n" : "32n");
    for (int step = 0; step < 16; ++step)
        fixture.engine.setCell (0, 0, step, true, 100, 100, 1);
    // Put a real hit just before the rate change so its gate is still open.
    fixture.engine.setCellNudge (0, 0, 15, 90);

    auto snapshot = std::make_unique<PlaybackSnapshot> (fixture.engine.makePlaybackSnapshot());
    MidiPlaybackRunner runner;
    runner.prepare (48000.0);
    constexpr int samples = 512;
    constexpr double blockBeats = samples / 24000.0;
    const HostLoopRange loop { wrapping, 384.0, 400.0 };
    juce::MidiBuffer midi;
    const int lastStepSamples = faster ? 6000 : 3000;
    runner.processBlock (*snapshot, 400.0 - lastStepSamples / 24000.0, 120.0, true, lastStepSamples, midi, {}, loop);
    REQUIRE (countNoteOns (midi) == 1);

    fixture.engine.setRate (faster ? "32n" : "16n");
    *snapshot = fixture.engine.makePlaybackSnapshot();
    const double landing = wrapping ? loop.startPpq : 400.0;
    midi.clear();
    runner.processBlock (*snapshot, landing, 120.0, true, samples, midi, {}, loop);
    REQUIRE (countNoteOns (midi) == 1);
    auto event = midi.begin();
    CHECK ((*event).getMessage().isNoteOff());
    ++event;
    REQUIRE (event != midi.end());
    CHECK ((*event).getMessage().isNoteOn());
    CHECK ((*event).samplePosition == 0);

    midi.clear();
    runner.processBlock (*snapshot, landing + blockBeats, 120.0, true, samples, midi, {}, loop);
    CHECK (countNoteOns (midi) == 0);
}

TEST_CASE ("A rate change mid-step discards deferred hits from the old grid", "[engine][transport][rate-change]")
{
    EngineFixture fixture;
    fixture.clearAll();
    fixture.engine.setChannelCount (1);
    fixture.engine.setTempo (120.0);
    fixture.engine.setRate ("16n");
    fixture.engine.setCell (0, 0, 0, Cell { .enabled = true, .roll = 4 });
    auto snapshot = std::make_unique<PlaybackSnapshot> (fixture.engine.makePlaybackSnapshot());
    MidiPlaybackRunner runner;
    runner.prepare (48000.0);
    CHECK (countNoteOns (runPlaybackBlock (runner, *snapshot, 0.0, 120.0, true, 1024).midi) == 1);

    fixture.engine.setRate ("32n");
    *snapshot = fixture.engine.makePlaybackSnapshot();
    const auto after = runPlaybackBlock (runner, *snapshot, 1024.0 / 24000.0, 120.0, true, 1900);
    CHECK (countNoteOns (after.midi) == 0);
}

TEST_CASE ("midi playback releases held notes on stop, seek, and device off", "[engine][transport][realtime]")
{
    EngineFixture fixture;
    fixture.clearAll();
    fixture.engine.setStepCount (16);
    fixture.engine.setChannelCount (1);
    fixture.engine.setGenerationMode (GenerationMode::staticSource);
    fixture.engine.setRate ("16n");
    fixture.engine.setTempo (120.0);
    fixture.engine.setCell (0, 0, 0, true, 100, 100, 1);
    const auto snapshot = fixture.engine.makePlaybackSnapshot();

    const auto expectReleasedAfter = [&snapshot] (auto&& secondBlock)
    {
        MidiPlaybackRunner runner;
        runner.prepare (48000.0);
        const auto first = runPlaybackBlock (runner, snapshot, 0.0, 120.0, true, 256);
        REQUIRE (containsNoteOn (first.midi, 36));

        juce::MidiBuffer midi;
        secondBlock (runner, midi);
        bool released = false;

        for (const auto metadata : midi)
            released = released || (metadata.getMessage().isNoteOff() && metadata.getMessage().getNoteNumber() == 36);

        REQUIRE (released);
    };

    SECTION ("transport stop")
    {
        expectReleasedAfter ([&snapshot] (MidiPlaybackRunner& runner, juce::MidiBuffer& midi)
                             { runner.processBlock (snapshot, 0.0107, 120.0, false, 256, midi); });
    }

    SECTION ("seek")
    {
        expectReleasedAfter ([&snapshot] (MidiPlaybackRunner& runner, juce::MidiBuffer& midi)
                             { runner.processBlock (snapshot, 2.6, 120.0, true, 256, midi); });
    }

    SECTION ("device off")
    {
        auto inactive = snapshot;
        inactive.deviceActive = false;
        expectReleasedAfter ([&inactive] (MidiPlaybackRunner& runner, juce::MidiBuffer& midi)
                             { runner.processBlock (inactive, 0.0107, 120.0, true, 256, midi); });
    }

    SECTION ("suspend")
    {
        expectReleasedAfter ([] (MidiPlaybackRunner& runner, juce::MidiBuffer& midi) { runner.suspend (midi); });
    }
}

TEST_CASE ("transport cancellation drops deferred rolls before emitting them", "[engine][transport][realtime]")
{
    const int blockSize = GENERATE (64, 128, 512, 1024);
    EngineFixture fixture;
    fixture.clearAll();
    fixture.engine.setChannelCount (1);
    fixture.engine.setStepCount (16);
    fixture.engine.setGenerationMode (GenerationMode::staticSource);
    fixture.engine.setTempo (120.0);
    fixture.engine.setRate ("16n");
    fixture.engine.setCell (0, 0, 0, true, 100, 100, 1, 0, false, 2);
    auto snapshot = fixture.engine.makePlaybackSnapshot();
    MidiPlaybackRunner runner;
    runner.prepare (48000.0);

    // The second roll hit is due at sample 3000, inside the next callback.
    const int cancelSample = 3000 - blockSize / 2;
    const auto first = runPlaybackBlock (runner, snapshot, 0.0, 120.0, true, cancelSample);
    REQUIRE (countNoteOns (first.midi) == 1);
    double ppq = static_cast<double> (cancelSample) / 24000.0;
    double bpm = 120.0;
    bool playing = true;

    SECTION ("stop") { playing = false; }
    SECTION ("device off") { snapshot.deviceActive = false; }
    SECTION ("invalid tempo") { bpm = 0.0; }
    SECTION ("seek to the middle of an empty step") { ppq = 2.6; }
    SECTION ("bypass")
    {
        juce::MidiBuffer released;
        runner.suspend (released);
        REQUIRE (countNoteOns (released) == 0);
        playing = false;
    }

    for (int block = 0; block < 8; ++block)
    {
        CAPTURE (blockSize, block);
        const auto result = runPlaybackBlock (runner, snapshot, ppq, bpm, playing, blockSize);
        REQUIRE (countNoteOns (result.midi) == 0);
        REQUIRE (result.noteHitCount == 0);
        ppq += static_cast<double> (blockSize) / 48000.0 * bpm / 60.0;
    }
}

TEST_CASE ("midi playback generates refresh windows on the audio thread deterministically", "[engine][transport][generation]")
{
    EngineFixture fixture;
    fixture.clearAll();
    fixture.engine.setStepCount (8);
    fixture.engine.setGeneratedStepCount (8);
    fixture.engine.setChannelCount (1);
    fixture.engine.setRate ("16n");
    fixture.engine.setTempo (120.0);
    fixture.engine.setRefreshSteps (4);
    fixture.engine.setGenerationMode (GenerationMode::stack);

    for (int step = 0; step < 8; ++step)
    {
        fixture.engine.setCell (0, 0, step, true, 40, 100, 1);
        fixture.engine.setCell (1, 0, step, true, 90, 100, 1);
    }

    const auto snapshot = fixture.engine.makePlaybackSnapshot();

    const auto render = [&snapshot]
    {
        MidiPlaybackRunner runner;
        runner.prepare (48000.0);
        std::vector<std::pair<int, int>> sourcesByStep;
        int boundaryFrames = 0;

        for (int step = 0; step < 64; ++step)
        {
            const auto result = runPlaybackBlock (runner, snapshot, static_cast<double> (step) * 0.25, 120.0, true, 512);

            if (result.generatedSourcesChanged)
            {
                ++boundaryFrames;
                const auto frame = runner.generatedSourcesFrame();
                REQUIRE (result.noteHitCount == 1);
                REQUIRE (frame.sources[0][static_cast<size_t> (step % 8)] + 1 == result.noteHits[0].uiSource);
            }

            for (size_t hit = 0; hit < result.noteHitCount; ++hit)
                sourcesByStep.emplace_back (step, result.noteHits[hit].uiSource);
        }

        REQUIRE (boundaryFrames == 16);
        return sourcesByStep;
    };

    const auto first = render();
    REQUIRE (first.size() == 64);
    REQUIRE (first == render());

    std::set<int> sourcesUsed;
    for (const auto& [step, source] : first)
        sourcesUsed.insert (source);

    REQUIRE (sourcesUsed == std::set<int> { 1, 2 });
}

TEST_CASE ("Generated playback wraps independently while each source keeps its own loop", "[engine][transport][generation]")
{
    EngineFixture fixture;
    fixture.clearAll();
    auto& engine = fixture.engine;
    engine.setStepCount (4);
    engine.setSourceStepCount (1, 7);
    engine.setChannelCount (2);
    engine.setGeneratedStepCount (11);
    engine.setRefreshSteps (5);
    for (int step = 0; step < 4; ++step)
        engine.setCell (0, 0, step, Cell { .enabled = true, .velocity = 40 + step });
    for (int step = 0; step < 7; ++step)
        engine.setCell (1, 1, step, Cell { .enabled = true, .velocity = 80 + step });
    engine.setGenerationMode (GENERATE (GenerationMode::stack, GenerationMode::perChannel));
    engine.setChannelLock (0, 0);
    engine.setChannelLock (1, 1);
    auto snapshot = engine.makePlaybackSnapshot();
    CHECK (snapshot.generated[0][10].velocity == 42);
    CHECK (snapshot.generated[1][10].velocity == 83);

    MidiPlaybackRunner runner;
    runner.prepare (48000.0);
    for (int step = 0; step < 23; ++step)
    {
        if (step == 6)
        {
            engine.setStaticSource (1);
            snapshot = engine.makePlaybackSnapshot();
            CHECK (snapshot.stepCount == 7);
            CHECK (snapshot.refreshSteps == 5);
        }
        CAPTURE (step);
        const int outputStep = step % 11;
        const auto result = runPlaybackBlock (runner, snapshot, step * snapshot.beatsPerStep, 120.0, true, 512);
        CHECK (result.currentStepOneBased == outputStep + 1);
        CHECK (result.generatedSourcesChanged == (outputStep % 5 == 0));
        REQUIRE (result.noteHitCount == 2);
        CHECK (result.noteHits[0].uiGeneratedStep == outputStep + 1);
        CHECK (result.noteHits[0].uiSourceStep == (outputStep % 4) + 1);
        CHECK (result.noteHits[1].uiGeneratedStep == outputStep + 1);
        CHECK (result.noteHits[1].uiSourceStep == (outputStep % 7) + 1);
    }
}

TEST_CASE ("engine mirrors audio-thread generated sources only for its current generation", "[engine][generation]")
{
    EngineFixture fixture;
    fixture.clearAll();
    fixture.engine.setStepCount (4);
    fixture.engine.setChannelCount (1);
    fixture.engine.setRefreshSteps (4);
    fixture.engine.setGenerationMode (GenerationMode::stack);
    fixture.engine.setCell (0, 0, 0, true, 40, 100, 1);
    fixture.engine.setCell (3, 0, 0, true, 90, 100, 1);
    fixture.setRandomValues ({ 0.0 });
    fixture.engine.generateWindow (0, 4, false);
    REQUIRE (fixture.engine.generatedCellAt (0, 0).source == 0);

    GeneratedSourcesFrame frame;
    frame.basisVersion = fixture.engine.generationVersion();
    for (auto& step : frame.sources[0])
        step = 3;

    REQUIRE (fixture.engine.adoptGeneratedSources (frame));
    REQUIRE (fixture.engine.generatedCellAt (0, 0).source == 3);
    REQUIRE (fixture.engine.generatedCellAt (0, 0).velocity == 90);
    REQUIRE (fixture.engine.makePlaybackSnapshot().generationVersion == frame.basisVersion);

    fixture.engine.generateWindow (0, 4, false);
    for (auto& step : frame.sources[0])
        step = 0;

    REQUIRE_FALSE (fixture.engine.adoptGeneratedSources (frame));
}

TEST_CASE ("editing one cell keeps the cycle phase of every other cell", "[engine][transport]")
{
    EngineFixture fixture;
    fixture.clearAll();
    fixture.engine.setStepCount (2);
    fixture.engine.setChannelCount (2);
    fixture.engine.setGenerationMode (GenerationMode::staticSource);
    fixture.engine.setRate ("16n");
    fixture.engine.setTempo (120.0);
    fixture.engine.setChannelNote (0, 36);
    fixture.engine.setChannelNote (1, 38);
    fixture.engine.setCell (0, 0, 0, true, 100, 100, 3, 0b001);

    ksh::MidiPlaybackRunner runner;
    runner.prepare (44100.0);
    auto snapshot = fixture.engine.makePlaybackSnapshot();
    std::vector<int> hitSteps;

    for (int step = 0; step <= 8; ++step)
    {
        if (step == 3)
        {
            fixture.engine.setCell (0, 1, 1, true, 80, 100, 1);
            snapshot = fixture.engine.makePlaybackSnapshot();
        }

        const auto result = runPlaybackBlock (runner, snapshot, static_cast<double> (step) * 0.25, 120.0, true, 512);

        if (containsNoteOn (result.midi, 36))
            hitSteps.push_back (step);
    }

    REQUIRE (hitSteps == std::vector<int> { 0, 6 });
}

TEST_CASE ("midi playback advances one step per sixteenth at 120 bpm", "[engine][transport]")
{
    EngineFixture fixture;
    fixture.clearAll();
    fixture.engine.setStepCount (4);
    fixture.engine.setChannelCount (1);
    fixture.engine.setGenerationMode (GenerationMode::staticSource);
    fixture.engine.setRate ("16n");
    fixture.engine.setTempo (120.0);
    fixture.engine.setCell (0, 0, 0, true, 100, 100, 1);
    fixture.engine.setCell (0, 0, 1, true, 100, 100, 1);
    fixture.engine.generateWindow (0, 4, true);

    ksh::MidiPlaybackRunner runner;
    runner.prepare (44100.0);

    const auto snapshot = fixture.engine.makePlaybackSnapshot();
    [[maybe_unused]] const auto step0 = runPlaybackBlock (runner, snapshot, 0.0, 120.0, true, 512);
    const auto step1 = runPlaybackBlock (runner, snapshot, 0.25, 120.0, true, 512);

    REQUIRE (countNoteOns (step1.midi) == 1);
    REQUIRE (step1.currentStepOneBased == 2);
}

TEST_CASE ("midi playback does not emit next boundary at previous block end", "[engine][transport]")
{
    EngineFixture fixture;
    fixture.clearAll();
    fixture.engine.setStepCount (4);
    fixture.engine.setChannelCount (1);
    fixture.engine.setGenerationMode (GenerationMode::staticSource);
    fixture.engine.setRate ("16n");
    fixture.engine.setTempo (120.0);
    fixture.engine.setStaticSource (4);
    fixture.engine.setCell (4, 0, 1, true, 100, 100, 1);
    fixture.engine.setCell (0, 0, 1, true, 100, 100, 1);
    fixture.engine.generateWindow (0, 4, true);

    ksh::MidiPlaybackRunner runner;
    runner.prepare (48000.0);

    const auto snapshot = fixture.engine.makePlaybackSnapshot();
    const auto block0 = runPlaybackBlock (runner, snapshot, 0.0, 120.0, true, 6000);

    REQUIRE (countNoteOns (block0.midi) == 0);

    juce::MidiBuffer midi;
    MidiPatternSelectionBlock selections;
    selections.add (0, 0);
    const auto block1 = runner.processBlock (snapshot, 0.25, 120.0, true, 6000, midi, selections);

    REQUIRE (countNoteOns (midi) == 1);
    REQUIRE (block1.noteHitCount == 1);
    REQUIRE (block1.noteHits[0].uiSource == 1);
    REQUIRE (block1.noteHits[0].uiSourceStep == 2);
}

TEST_CASE ("midi pattern selection suppresses queued old-pattern note-ons", "[engine][transport]")
{
    EngineFixture fixture;
    fixture.clearAll();
    fixture.engine.setStepCount (4);
    fixture.engine.setChannelCount (1);
    fixture.engine.setGenerationMode (GenerationMode::staticSource);
    fixture.engine.setRate ("16n");
    fixture.engine.setTempo (120.0);
    fixture.engine.setStaticSource (4);
    fixture.engine.setCell (4, 0, 0, true, 100, 100, 1, 0, false, 2);
    fixture.engine.setCell (0, 0, 1, true, 100, 100, 1);
    fixture.engine.generateWindow (0, 4, true);

    ksh::MidiPlaybackRunner runner;
    runner.prepare (48000.0);

    const auto snapshot = fixture.engine.makePlaybackSnapshot();
    const auto block0 = runPlaybackBlock (runner, snapshot, 0.0, 120.0, true, 3000);
    REQUIRE (countNoteOns (block0.midi) == 1);
    REQUIRE (block0.noteHitCount == 1);
    REQUIRE (block0.noteHits[0].uiSource == 5);

    juce::MidiBuffer switchMidi;
    MidiPatternSelectionBlock selections;
    selections.add (0, 0);
    const auto switchBlock = runner.processBlock (snapshot, 0.125, 120.0, true, 3000, switchMidi, selections);
    REQUIRE (countNoteOns (switchMidi) == 0);
    REQUIRE (switchBlock.noteHitCount == 0);

    const auto nextBlock = runPlaybackBlock (runner, snapshot, 0.25, 120.0, true, 3000);
    REQUIRE (countNoteOns (nextBlock.midi) == 1);
    REQUIRE (nextBlock.noteHitCount == 1);
    REQUIRE (nextBlock.noteHits[0].uiSource == 1);
    REQUIRE (nextBlock.noteHits[0].uiSourceStep == 2);
}

TEST_CASE ("midi playback applies swing delay within block", "[engine][transport]")
{
    EngineFixture fixture;
    fixture.clearAll();
    fixture.engine.setStepCount (2);
    fixture.engine.setChannelCount (1);
    fixture.engine.setGenerationMode (GenerationMode::staticSource);
    fixture.engine.setRate ("16n");
    fixture.engine.setTempo (120.0);
    fixture.engine.setSwing (100);
    fixture.engine.setSwingSubdivisionIndex (0);
    fixture.engine.setCell (0, 0, 0, true, 100, 100, 1);
    fixture.engine.setCell (0, 0, 1, true, 80, 100, 1);
    fixture.engine.generateWindow (0, 2, true);

    ksh::MidiPlaybackRunner runner;
    runner.prepare (44100.0);

    const auto snapshot = fixture.engine.makePlaybackSnapshot();
    [[maybe_unused]] const auto step0 = runPlaybackBlock (runner, snapshot, 0.0, 120.0, true, 512);
    const auto step1 = runPlaybackBlock (runner, snapshot, 0.25, 120.0, true, 4096);

    int noteOnSample = -1;

    for (const auto metadata : step1.midi)
    {
        if (metadata.getMessage().isNoteOn())
            noteOnSample = metadata.samplePosition;
    }

    REQUIRE (noteOnSample >= 0);
    REQUIRE (noteOnSample > 0);
}

TEST_CASE ("midi playback uses the selected swing subdivision phase", "[engine][transport]")
{
    EngineFixture fixture;
    fixture.clearAll();
    fixture.engine.setStepCount (2);
    fixture.engine.setChannelCount (1);
    fixture.engine.setRate ("16n");
    fixture.engine.setTempo (120.0);
    fixture.engine.setSwing (100);
    fixture.engine.setCell (0, 0, 1, true, 80, 100, 1, 0, false, 4);
    fixture.engine.generateWindow (0, 2, true);

    ksh::MidiPlaybackRunner defaultRunner;
    defaultRunner.prepare (44100.0);
    const auto defaultSnapshot = fixture.engine.makePlaybackSnapshot();
    [[maybe_unused]] const auto defaultStep0 = runPlaybackBlock (defaultRunner,
                                                                  defaultSnapshot,
                                                                  0.0,
                                                                  120.0,
                                                                  true,
                                                                  512);
    const auto defaultStep1 = runPlaybackBlock (defaultRunner,
                                                defaultSnapshot,
                                                0.25,
                                                120.0,
                                                true,
                                                4096);

    REQUIRE (defaultStep1.noteHitCount > 0);
    REQUIRE (defaultStep1.noteHits[0].delayMs == 62.5);

    fixture.engine.setSwingSubdivisionIndex (1);
    ksh::MidiPlaybackRunner coarseRunner;
    coarseRunner.prepare (44100.0);
    const auto coarseSnapshot = fixture.engine.makePlaybackSnapshot();
    [[maybe_unused]] const auto coarseStep0 = runPlaybackBlock (coarseRunner,
                                                               coarseSnapshot,
                                                               0.0,
                                                               120.0,
                                                               true,
                                                               512);
    const auto coarseStep1 = runPlaybackBlock (coarseRunner,
                                             coarseSnapshot,
                                             0.25,
                                             120.0,
                                             true,
                                             4096);

    REQUIRE (coarseStep1.noteHitCount > 0);
    REQUIRE (coarseStep1.noteHits[0].delayMs == 0.0);
}

TEST_CASE ("midi playback does not fire while transport is stopped", "[engine][transport]")
{
    EngineFixture fixture;
    fixture.clearAll();
    fixture.engine.setStepCount (4);
    fixture.engine.setChannelCount (1);
    fixture.engine.setRate ("16n");
    fixture.engine.setCell (0, 0, 0, true, 100, 100, 1);

    ksh::MidiPlaybackRunner runner;
    runner.prepare (44100.0);

    const auto result = runPlaybackBlock (runner, fixture.engine.makePlaybackSnapshot(), 0.25, 120.0, false, 512);

    REQUIRE (countNoteOns (result.midi) == 0);
}

TEST_CASE ("midi playback survives velocity humanize", "[engine][transport]")
{
    EngineFixture fixture;
    fixture.clearAll();
    fixture.engine.setStepCount (16);
    fixture.engine.setChannelCount (1);
    fixture.engine.setGenerationMode (GenerationMode::staticSource);
    fixture.engine.setRate ("16n");
    fixture.engine.setTempo (120.0);
    fixture.engine.setCell (0, 0, 0, true, 100, 100, 1);
    fixture.engine.generateWindow (0, 16, true);
    fixture.engine.setVelocityHumanize (1);

    ksh::MidiPlaybackRunner runner;
    runner.prepare (44100.0);

    const auto result = runPlaybackBlock (runner, fixture.engine.makePlaybackSnapshot(), 0.0, 120.0, true, 512);

    REQUIRE (countNoteOns (result.midi) == 1);
}

TEST_CASE ("midi pattern selection plays selected source on beat one", "[engine][transport]")
{
    auto runSelectionCase = [] (bool setStaticSourceFirst)
    {
        EngineFixture fixture;
        fixture.clearAll();
        fixture.engine.setStepCount (16);
        fixture.engine.setChannelCount (8);
        fixture.engine.setGenerationMode (GenerationMode::staticSource);
        fixture.engine.setRate ("16n");
        fixture.engine.setTempo (120.0);

        if (setStaticSourceFirst)
        {
            fixture.engine.setStaticSource (4);
            fixture.engine.setCell (0, 0, 0, true, 100, 100, 1);
        }
        else
        {
            fixture.engine.setCell (0, 0, 0, true, 100, 100, 1);
            fixture.engine.setStaticSource (4);
        }

        fixture.engine.generateWindow (0, 16, true);

        ksh::MidiPlaybackRunner runner;
        runner.prepare (44100.0);

        juce::MidiBuffer midi;
        MidiPatternSelectionBlock selections;
        selections.add (0, 0);
        const auto result = runner.processBlock (fixture.engine.makePlaybackSnapshot(),
                                                 0.0,
                                                 120.0,
                                                 true,
                                                 512,
                                                 midi,
                                                 selections);

        return containsNoteOn (midi, 36) && result.noteHitCount == 1;
    };

    REQUIRE (runSelectionCase (false));
    REQUIRE (runSelectionCase (true));
}

TEST_CASE ("midi M selection mutes beat one immediately", "[engine][transport]")
{
    EngineFixture fixture;
    fixture.clearAll();
    fixture.engine.setStepCount (16);
    fixture.engine.setChannelCount (1);
    fixture.engine.setGenerationMode (GenerationMode::staticSource);
    fixture.engine.setRate ("16n");
    fixture.engine.setTempo (120.0);
    fixture.engine.setStaticSource (15);
    fixture.engine.setCell (15, 0, 0, true, 100, 100, 1);
    fixture.engine.generateWindow (0, 16, true);

    ksh::MidiPlaybackRunner runner;
    runner.prepare (44100.0);

    juce::MidiBuffer midi;
    MidiPatternSelectionBlock selections;
    selections.add (0, Constants::mutedStaticSource);
    const auto result = runner.processBlock (fixture.engine.makePlaybackSnapshot(),
                                             0.0,
                                             120.0,
                                             true,
                                             512,
                                             midi,
                                             selections);

    REQUIRE (countNoteOns (midi) == 0);
    REQUIRE (result.noteHitCount == 0);
}

TEST_CASE ("plugin processor initializes with blank default pattern", "[processor][transport]")
{
    PluginProcessor processor;
    const auto engine = processor.engineStateSnapshot();

    REQUIRE (engine.deviceActive);
    REQUIRE_FALSE (engine.sources[0][0][0].enabled);
}

TEST_CASE ("midi playback emits after velocity humanize", "[engine][transport]")
{
    PluginProcessor processor;
    processor.prepareToPlay (44100.0, 512);
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 1, 1, 100, 100, 1 }));
    REQUIRE (processor.dispatchUiEngineCommand ("velocity_humanize", { 10 }));
    REQUIRE (processor.engineStateSnapshot().deviceActive);

    ksh::MidiPlaybackRunner runner;
    runner.prepare (44100.0);

    const auto result = runPlaybackBlock (runner, processor.enginePlaybackSnapshot(), 0.0, 120.0, true, 512);

    REQUIRE (countNoteOns (result.midi) >= 1);
}

TEST_CASE ("midi playback stays active with velocity humanize", "[engine][transport]")
{
    EngineFixture fixture;
    fixture.clearAll();
    fixture.engine.setStepCount (32);
    fixture.engine.setChannelCount (1);
    fixture.engine.setGenerationMode (GenerationMode::staticSource);
    fixture.engine.setCell (0, 0, 0, true, 100, 100, 9);
    fixture.engine.generateWindow (0, 32, true);
    fixture.engine.setVelocityHumanize (10);

    REQUIRE (fixture.engine.isDeviceActive());

    ksh::MidiPlaybackRunner runner;
    runner.prepare (44100.0);

    const auto result = runPlaybackBlock (runner, fixture.engine.makePlaybackSnapshot(), 0.0, 120.0, true, 512);

    REQUIRE (countNoteOns (result.midi) >= 1);
}

TEST_CASE ("midi playback emits evenly spaced roll hits across blocks", "[engine][transport]")
{
    EngineFixture fixture;
    fixture.clearAll();
    fixture.engine.setStepCount (1);
    fixture.engine.setChannelCount (1);
    fixture.engine.setGenerationMode (GenerationMode::staticSource);
    fixture.engine.setRate ("16n");
    fixture.engine.setTempo (120.0);
    fixture.engine.setCell (0, 0, 0, true, 100, 100, 1, 0, false, 2);
    fixture.engine.generateWindow (0, 1, true);

    ksh::MidiPlaybackRunner runner;
    runner.prepare (44100.0);

    const auto snapshot = fixture.engine.makePlaybackSnapshot();
    REQUIRE (snapshot.generated[0][0].roll == 2);

    const auto withinBlock = runPlaybackBlock (runner, snapshot, 0.0, 120.0, true, 4096);

    std::vector<int> noteOnSamples;

    for (const auto metadata : withinBlock.midi)
    {
        if (metadata.getMessage().isNoteOn())
            noteOnSamples.push_back (metadata.samplePosition);
    }

    REQUIRE (noteOnSamples.size() == 2);

    const int expectedSecondHit = static_cast<int> (std::llround (0.0625 * 44100.0));
    REQUIRE (noteOnSamples[0] == 0);
    REQUIRE (std::abs (noteOnSamples[1] - expectedSecondHit) <= 1);

    runner.reset();
    const auto block0 = runPlaybackBlock (runner, snapshot, 0.0, 120.0, true, 512);
    REQUIRE (countNoteOns (block0.midi) == 1);

    const double beatsPerBlock = (512.0 / 44100.0) * (120.0 / 60.0);
    double ppq = beatsPerBlock;
    int deferredHits = 0;

    for (int block = 1; block < 8; ++block)
    {
        const auto result = runPlaybackBlock (runner, snapshot, ppq, 120.0, true, 512);
        deferredHits += countNoteOns (result.midi);
        ppq += beatsPerBlock;

        if (deferredHits > 0)
            break;
    }

    REQUIRE (deferredHits == 1);
}

TEST_CASE ("midi playback repeats offset loop hits on loop length cadence", "[engine][transport]")
{
    EngineFixture fixture;
    fixture.clearAll();
    fixture.engine.setStepCount (16);
    fixture.engine.setChannelCount (1);
    fixture.engine.setGenerationMode (GenerationMode::staticSource);
    fixture.engine.setRate ("16n");
    fixture.engine.setTempo (120.0);
    fixture.engine.setChannelLoopLength (0, 10, 2);
    fixture.engine.setCell (0, 0, 2, true, 100, 100, 1);
    fixture.engine.setCell (0, 0, 8, true, 100, 100, 1);
    fixture.engine.setCell (0, 0, 10, true, 100, 100, 1);
    fixture.engine.generateWindow (0, 16, true);

    ksh::MidiPlaybackRunner runner;
    runner.prepare (44100.0);

    const auto snapshot = fixture.engine.makePlaybackSnapshot();
    const double beatsPerStep = snapshot.beatsPerStep;
    std::vector<int> hitSteps;

    for (int step = 0; step < 20; ++step)
    {
        const auto result = runPlaybackBlock (runner, snapshot, static_cast<double> (step) * beatsPerStep, 120.0, true, 512);

        if (countNoteOns (result.midi) > 0)
            hitSteps.push_back (step);
    }

    REQUIRE (hitSteps == std::vector<int> { 0, 6, 8, 10, 16, 18 });
}

TEST_CASE ("midi playback follows each channel playback mode inside its loop range", "[engine][transport]")
{
    struct ModeCase
    {
        PlaybackMode mode;
        int stepCount, loopLength, loopStart;
        std::vector<int> expectedVelocities;
    };
    const auto modeCase = GENERATE (values<ModeCase> ({
        { PlaybackMode::reverse, 4, 4, 0, { 40, 30, 20, 10, 40 } },
        { PlaybackMode::reverse, 8, 3, 2, { 50, 40, 30, 50 } },
        { PlaybackMode::ping_pong, 4, 3, 0, { 10, 20, 30, 30, 20, 10, 10 } },
        { PlaybackMode::reverse_ping_pong, 4, 3, 0, { 30, 20, 10, 10, 20, 30, 30 } },
        { PlaybackMode::normal, 16, 10, 2, { 30, 40, 50, 60, 70, 80, 90, 100, 110, 120, 30, 40 } },
    }));

    EngineFixture fixture;
    fixture.clearAll();
    fixture.engine.setStepCount (modeCase.stepCount);
    fixture.engine.setChannelCount (1);
    fixture.engine.setGenerationMode (GenerationMode::staticSource);
    fixture.engine.setRate ("16n");
    fixture.engine.setTempo (120.0);
    for (int step = 0; step < modeCase.stepCount; ++step)
        fixture.engine.setCell (0, 0, step, true, std::min (127, 10 * (step + 1)), 100, 1);
    fixture.engine.setChannelLoopLength (0, modeCase.loopLength, modeCase.loopStart);
    fixture.engine.setChannelPlaybackMode (0, modeCase.mode);
    fixture.engine.generateWindow (0, modeCase.stepCount, true);

    ksh::MidiPlaybackRunner runner;
    runner.prepare (44100.0);
    const auto snapshot = fixture.engine.makePlaybackSnapshot();
    std::vector<int> velocities;

    for (size_t step = 0; step < modeCase.expectedVelocities.size(); ++step)
    {
        const auto result = runPlaybackBlock (runner, snapshot, static_cast<double> (step) * snapshot.beatsPerStep, 120.0, true, 512);
        for (const auto metadata : result.midi)
            if (metadata.getMessage().isNoteOn())
                velocities.push_back (metadata.getMessage().getVelocity());
    }

    CHECK (velocities == modeCase.expectedVelocities);
}

TEST_CASE ("Timestamped keyboard monitoring keeps phase with a consistent block delay", "[engine][record-timing][realtime]")
{
    const int blockSize = GENERATE (64, 128, 256, 512, 1024);
    const int phase = GENERATE (0, 1, 31, 63);
    EngineFixture fixture;
    fixture.clearAll();
    const auto snapshot = fixture.engine.makePlaybackSnapshot();
    MidiPlaybackRunner runner;
    runner.prepare (48000.0);
    const double eventMs = 1000.0 + phase / 48.0;
    runner.queueAuditionNote ({ 36, 100, 1, 100, 0.0, eventMs });
    juce::MidiBuffer midi;
    runner.processBlock (snapshot, 0.0, 120.0, false, blockSize, midi, {}, {}, 1000.0 + blockSize / 48.0);
    int onset = -1;
    for (const auto event : midi)
        if (event.getMessage().isNoteOn())
            onset = event.samplePosition;
    CHECK (onset == phase);
    // In the synthetic wall clock, output begins at the current callback, exactly
    // one block after the preceding callback. Arrival phase must not alter latency.
    CHECK (blockSize + onset - phase == blockSize);
}

TEST_CASE ("Swing targets follow the displayed multiples of the current grid division", "[engine][transport][swing]")
{
    const int target = GENERATE (0, 1);
    const auto rate = GENERATE ("4n", "8n", "16n", "16nt");
    EngineFixture fixture;
    fixture.clearAll();
    fixture.engine.setGenerationMode (GenerationMode::staticSource);
    fixture.engine.setStepCount (16);
    fixture.engine.setChannelCount (1);
    fixture.engine.setRate (rate);
    fixture.engine.setTempo (120.0);
    fixture.engine.setSwing (100);
    fixture.engine.setSwingSubdivisionIndex (target);
    for (int step = 0; step < 16; ++step)
        fixture.engine.setCell (0, 0, step, true, 100, 100, 1);
    const auto snapshot = fixture.engine.makePlaybackSnapshot();
    const double samplesPerStep = snapshot.beatsPerStep * 24000.0;
    MidiPlaybackRunner runner;
    runner.prepare (48000.0);
    const auto result = runPlaybackBlock (runner, snapshot, 0.0, 120.0, true,
                                          static_cast<int> (samplesPerStep * 16));
    std::vector<int> actual;
    for (const auto event : result.midi)
        if (event.getMessage().isNoteOn())
            actual.push_back (event.samplePosition);
    std::vector<int> expected;
    const int group = 1 << target;
    for (int step = 0; step < 16; ++step)
    {
        const double delay = (step / group) % 2 == 1 ? group * 0.5 : 0.0;
        const int sample = static_cast<int> (std::lround ((step + delay) * samplesPerStep));
        if (sample < static_cast<int> (samplesPerStep * 16))
            expected.push_back (sample);
    }
    std::sort (expected.begin(), expected.end());
    CHECK (actual == expected);
}

TEST_CASE ("Song blocks restart from their own pattern and loop across buffer boundaries", "[engine][song]")
{
    EngineFixture fixture;
    fixture.clearAll();
    auto& engine = fixture.engine;
    engine.setStaticSource (0);
    engine.setRate ("16n");
    engine.setStepCount (16);
    engine.setSourceStepCount (15, 8);
    engine.setCell (0, 0, 0, Cell { .enabled = true, .velocity = 50 });
    engine.setCell (0, 0, 4, Cell { .enabled = true, .velocity = 80 });
    engine.setCell (15, 0, 0, Cell { .enabled = true, .velocity = 90 });
    const auto song = Song::parse ({ { "enabled", true }, { "blocks", { { 0, 1 }, { 15, 8 }, { 0, 2 } } } });
    REQUIRE (song);
    engine.setSong (*song);
    const auto state = engine.makePlaybackSnapshot();
    REQUIRE (state.timeline.ends[2] == 28);
    for (int frames : { 512, 13000 })
    {
        MidiPlaybackRunner runner;
        runner.prepare (48000);
        std::vector<std::pair<int, int>> hits;
        for (int start = 0; start < 29 * 6000; start += frames)
        {
            const auto result = runPlaybackBlock (runner, state, start / 24000.0, 120, true, frames);
            for (const auto event : result.midi)
                if (event.getMessage().isNoteOn()) hits.emplace_back (start + event.samplePosition, event.getMessage().getVelocity());
        }
        const std::vector<std::pair<int, int>> expected { { 0, 50 }, { 24000, 90 }, { 72000, 90 }, { 120000, 50 }, { 144000, 80 }, { 168000, 50 } };
        CHECK (hits == expected);
    }
}

TEST_CASE ("Sound locks change tails on empty steps and restore the base dial", "[engine][sound][locks]")
{
    EngineFixture fixture;
    fixture.clearAll();
    auto& engine = fixture.engine;
    engine.setStaticSource (0);
    engine.setRate ("16n");
    engine.setChannelSound (0, TrackSound::module, 0);
    engine.setCell (0, 0, 0, Cell { .enabled = true });
    Cell silent;
    silent.soundLocks[8] = TrackSound::lanes[8].encode (0);
    engine.setCell (0, 0, 1, silent);
    engine.setCell (0, 0, 2, Cell { .enabled = true });
    const auto state = engine.makePlaybackSnapshot();
    SoundEngine synth;
    synth.prepare (48000);
    MidiPlaybackRunner runner;
    runner.prepare (48000);
    juce::MidiBuffer midi;
    juce::AudioBuffer<float> audio (2, 18000);
    audio.clear();
    SoundEngine::Block block (synth, audio, state, 120);
    runner.processBlock (state, 0, 120, true, 18000, midi, {}, {}, 0, {}, 0, nullptr, {}, &block);
    block.finish();
    CHECK (audio.getMagnitude (0, 0, 6000) > 0.01f);
    // At 120 BPM, a sixteenth begins exactly at sample 6000.
    CHECK (audio.getMagnitude (0, 5936, 64) > 0.00001f);
    CHECK (audio.getMagnitude (0, 6000, 6000) < 0.00001f);
    CHECK (audio.getMagnitude (0, 12000, 6000) > 0.01f);
    CHECK (state.channels[0].sound.level == 80);
    CHECK (midi.isEmpty());
}

TEST_CASE ("Early Sound hits latch the sample from their source step", "[engine][sound][locks]")
{
    EngineFixture fixture;
    fixture.clearAll();
    auto& engine = fixture.engine;
    engine.setStaticSource (0);
    engine.setRate ("16n");
    engine.setChannelSound (0, TrackSound::module, 0);
    SoundEngine synth;
    synth.prepare (48000);
    const auto render = [&] (int base, uint8_t code)
    {
        synth.reset();
        engine.setChannelSound (0, TrackSound::sample, base);
        Cell hit { .enabled = true, .nudge = -50 };
        hit.soundLocks[0] = code;
        engine.setCell (0, 0, 1, hit);
        const auto state = engine.makePlaybackSnapshot();
        MidiPlaybackRunner runner;
        runner.prepare (48000);
        juce::MidiBuffer midi;
        juce::AudioBuffer<float> audio (2, 5500);
        audio.clear();
        SoundEngine::Block block (synth, audio, state, 120);
        runner.processBlock (state, 0, 120, true, 5500, midi, {}, {}, 0, {}, 0, nullptr, {}, &block);
        block.finish();
        return audio;
    };
    auto locked = render (0, TrackSound::lanes[0].encode (3));
    const auto reference = render (3, 0);
    REQUIRE (locked.getMagnitude (0, 3000, 2500) > 0.01f);
    locked.addFrom (0, 0, reference, 0, 0, 5500, -1.0f);
    CHECK (locked.getMagnitude (0, 0, 5500) < 0.00001f);
}

TEST_CASE ("Parameter glides interpolate only the chosen lane and follow playback order", "[engine][locks]")
{
    EngineFixture fixture;
    auto& engine = fixture.engine;
    engine.setStaticSource (0);
    engine.setChannelSound (0, TrackSound::module, 0);
    Cell low, high;
    low.soundLocks[3] = low.soundLocks[5] = 1;
    high.soundLocks[3] = 201;
    high.soundLocks[5] = 101;
    high.soundLocks.setGlide (3, true);
    engine.setCell (0, 0, 0, low);
    engine.setCell (0, 0, 4, high);
    REQUIRE (engine.editMelodicLocks ({ { 0, 0, 9, 1 }, { 0, 4, 9, 201, true }, { 0, 0, 16, 101 }, { 0, 4, 16, 1, true } }));
    auto state = engine.makePlaybackSnapshot();
    const auto ramp = parameterRamp (state, 0, 0, 0, {});
    CHECK (ramp.at (0.5f)[3] == 26);
    CHECK (ramp.start.glides (3));
    CHECK_FALSE (parameterRamp (state, 0, 4, 0, {}).start.glides (3));
    CHECK (parameterRamp (state, 0, 2, 0, {}).at (0)[3] == 101);
    CHECK (parameterRamp (state, 0, 2, 0, {}).at (0)[5] == 0);
    CHECK (parameterRamp (state, 0, 5, 0, {}).at (0)[3] == 0);
    const auto shared = parameterRamp (state, Constants::maxChannels, 3, 0, {}).at (0);
    CHECK (shared[9] == 151);
    CHECK (shared[16] == 26);
    MelodicPatch patch;
    MelodicRack::apply (patch, shared);
    CHECK (patch.values[MelodicPatch::focus] == 25);
    state.sourceSettings[0].playbackModes[0] = PlaybackMode::reverse;
    state.sourceSettings[0].loopRanges[0] = { 0, 8 };
    CHECK (parameterRamp (state, 0, 9, 0, {}).at (0)[3] == 101);
}

TEST_CASE ("Note slides bridge tracks without extending external MIDI gates", "[engine][melodic][glide]")
{
    EngineFixture fixture;
    fixture.clearAll();
    auto& engine = fixture.engine;
    engine.setStaticSource (0);
    engine.setRate ("16n");
    engine.setMelodic ({ true, {} });
    engine.setCell (0, 0, 0, Cell { .enabled = true });
    engine.setCell (0, 1, 2, Cell { .enabled = true, .noteGlide = true, .span = 3 });
    const auto state = engine.makePlaybackSnapshot();
    MidiPlaybackRunner runner;
    runner.prepare (48000);
    SoundEngine synth;
    synth.prepare (48000);
    juce::AudioBuffer<float> audio (2, 18000);
    audio.clear();
    juce::MidiBuffer midi;
    SoundEngine::Block block (synth, audio, state, 120);
    runner.processBlock (state, 0, 120, true, 18000, midi, {}, {}, 0, {}, 0, nullptr, {}, &block);
    const auto notes = block.articulations();
    REQUIRE (notes.size() == 2);
    CHECK_FALSE (notes[0].slide);
    CHECK (notes[0].bridge);
    CHECK (notes[0].holdSamples == 12001);
    CHECK (notes[1].slide);
    CHECK (notes[1].holdSamples == 18001);
    REQUIRE (midi.getNumEvents() == 4);
    auto it = midi.begin();
    CHECK ((*it++).samplePosition == 0);
    CHECK ((*it++).samplePosition == 4800);
    CHECK ((*it++).samplePosition == 12000);
    CHECK ((*it).samplePosition == 16800);
}

TEST_CASE ("Mod lines interpolate within steps, survive projects and respect playback order", "[engine][locks][mod-line]")
{
    EngineFixture fixture;
    auto& engine = fixture.engine;
    engine.setStaticSource (0);
    engine.setChannelSound (0, TrackSound::module, 0);
    const auto nodes = nlohmann::json::array ({ { 0, 1, 0 }, { 2048, 201, 0 }, { 65536, 1, 0 } });
    REQUIRE (engine.editModLine ({ 0, 0, 3, true, nodes }));
    REQUIRE (engine.editModLine ({ 0, Constants::maxChannels, 9, true, { { 0, 1, 500 }, { 65536, 1, 0 } } }));
    auto state = engine.makePlaybackSnapshot();
    CHECK (parameterRamp (state, 0, 0, 0, {}).at (0.25f)[3] == 101);
    CHECK (parameterRamp (state, 0, 0, 0, {}).at (0.5f)[3] == 201);
    CHECK (parameterRamp (state, Constants::maxChannels, 8, 0, {}).at (0)[9] == 101);
    engine.setChannelPlaybackMode (0, PlaybackMode::reverse);
    engine.fillPlaybackSnapshot (state);
    CHECK (parameterRamp (state, 0, 15, 0, {}).at (0.75f)[3] == 101);
    auto saved = engine.serializeForPersistence();
    REQUIRE (engine.editModLine ({ 0, 0, 3, false, nodes }));
    engine.fillPlaybackSnapshot (state);
    CHECK (parameterRamp (state, 0, 15, 0, {}).at (0.75f)[3] == 0);
    REQUIRE (engine.deserializeForPersistence (saved));
    CHECK (engine.serializeForPersistence()["modLines"] == saved["modLines"]);
    saved["modLines"][0][4][1][0] = 0;
    CHECK_FALSE (engine.deserializeForPersistence (saved));
    CHECK_FALSE (engine.editModLine ({ 0, 0, 3, true, { { 0, 1, 0 }, { 65536, 202, 0 } } }));
}
