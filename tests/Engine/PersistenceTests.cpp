#include "EngineTestHelpers.h"

#include <engine/KshJson.h>
#include <engine/KshScale.h>

#include <catch2/catch_test_macros.hpp>

#include <fstream>
#include <string>

using namespace ksh;
using ksh::test::EngineFixture;

TEST_CASE ("Sampler fine pitch and quarter-note triplet delay survive project round trips", "[engine][persistence][sound]")
{
    EngineFixture fixture;
    auto& engine = fixture.engine;
    engine.setChannelSound (0, TrackSound::module, 2);
    engine.setChannelSound (0, TrackSound::tune, -7);
    engine.setChannelSound (0, TrackSound::fineTune, 35);
    engine.setChannelSound (0, TrackSound::division, TrackSound::lastDivision);
    const auto sound = engine.channelAt (0).sound;
    auto payload = engine.serializeForPersistence();
    engine.setChannelSound (0, TrackSound::fineTune, 0);
    REQUIRE (engine.deserializeForPersistence (payload));
    CHECK (engine.channelAt (0).sound == sound);
    CHECK (std::abs (sound.current().pitch() + 6.65) < 1e-8);
    CHECK (std::abs (TrackSound::delaySeconds (120, sound.sync) - 1.0 / 3.0) < 1e-8);
    CHECK (std::abs (TrackSound::delaySeconds (80, sound.sync) - 0.5) < 1e-8);
    CHECK (TrackSound::delaySeconds (120, 5) == 0.5);
    payload["soundRows"][0][42] = 101;
    CHECK_FALSE (engine.deserializeForPersistence (payload));
}

TEST_CASE ("Original eight-track projects gain eight empty tracks on load", "[engine][persistence]")
{
    EngineFixture original, restored;
    original.clearAll();
    original.engine.setChannelCount (8);
    original.engine.setStepCount (32);
    original.engine.setChannelNote (7, 81);
    const Cell hit { .enabled = true, .velocity = 73 };
    original.engine.setCell (0, 7, 4, hit);
    auto payload = original.engine.serializeForPersistence();
    REQUIRE (restored.engine.deserializeForPersistence (payload));
    CHECK (restored.engine.getChannelCount() == 8);

    auto& channels = payload["channels"];
    channels.erase (channels.begin() + 8, channels.end());
    REQUIRE (restored.engine.deserializeForPersistence (payload));
    CHECK (restored.engine.getChannelCount() == Constants::maxChannels);
    CHECK (restored.engine.channelAt (7).note == 81);
    CHECK (restored.engine.sourceCellAt (0, 7, 4) == hit);
    CHECK (restored.engine.channelAt (15).note == Constants::defaultChannelNotes[15]);
    CHECK_FALSE (restored.engine.sourceCellAt (0, 15, 4).enabled);
    CHECK (restored.engine.makePlaybackSnapshot().sourceSettings[0].loopRanges[15].loopLength == 32);
}

TEST_CASE ("CC track settings and zero values round trip without replacing note data", "[engine][persistence][cc]")
{
    EngineFixture fixture;
    fixture.clearAll();
    auto legacy = fixture.engine.serializeForPersistence();
    CHECK_FALSE (legacy.contains ("ccRows"));
    CHECK_FALSE (legacy.contains ("ccValues"));
    CHECK_FALSE (legacy.contains ("ccGlides"));
    CHECK_FALSE (legacy.contains ("splitCcValues"));
    fixture.engine.setChannelNote (0, 51);
    fixture.engine.setChannelController (0, true, 74, 8);
    Cell original { .enabled = true, .velocity = 81, .roll = 3, .span = 2, .ccValue = 37, .ccGlide = 1 };
    original.setSplitVelocity (0, 82);
    original.setSplitControllerValue (0, 0);
    original.setSplitControllerValue (2, 127);
    fixture.engine.setCell (0, 0, 0, original);
    const auto mixed = fixture.engine.serializeForPersistence();
    REQUIRE (mixed["v"] == 1);
    CHECK (nlohmann::json (original).get<Cell>() == original);
    REQUIRE (fixture.engine.deserializeForPersistence (legacy));
    CHECK_FALSE (fixture.engine.channelAt (0).controller);
    REQUIRE (fixture.engine.deserializeForPersistence (mixed));
    const auto& track = fixture.engine.channelAt (0);
    CHECK (track.note == 51);
    CHECK (track.controller);
    CHECK (track.ccNumber == 74);
    CHECK (track.ccChannel == 8);
    CHECK (fixture.engine.sourceCellAt (0, 0, 0) == original);
    fixture.engine.setChannelController (0, false, 74, 8);
    REQUIRE (fixture.engine.deserializeForPersistence (fixture.engine.serializeForPersistence()));
    CHECK_FALSE (fixture.engine.channelAt (0).controller);
    CHECK (fixture.engine.sourceCellAt (0, 0, 0) == original);
    auto oldTrackGlide = mixed;
    oldTrackGlide.erase ("ccGlides");
    oldTrackGlide["ccRows"][0][4] = 1;
    REQUIRE (fixture.engine.deserializeForPersistence (oldTrackGlide));
    CHECK (fixture.engine.sourceCellAt (0, 0, 0).ccGlide == 0);
}

TEST_CASE ("Roll spans round trip as sparse v1 data", "[engine][persistence][triplets]")
{
    EngineFixture original, restored;
    original.clearAll();
    original.engine.setStepCount (64);
    original.engine.setGeneratedStepCount (64);
    original.engine.setRefreshSteps (64);
    original.engine.setCell (0, 0, 2, Cell { .enabled = true, .roll = 3, .span = 4 });
    original.engine.setCell (0, 7, 63, Cell { .enabled = true, .velocity = 93, .nudge = -21 });
    original.engine.setCell (15, 7, 63, Cell { .span = 8 });
    auto payload = original.engine.serializeForPersistence();
    CHECK (payload["v"] == 1);
    CHECK (payload["cells"][0].size() == 9);
    CHECK (payload["cellSpans"].size() == 2);
    REQUIRE (restored.engine.deserializeForPersistence (payload));
    CHECK (restored.engine.getStepCount() == 64);
    CHECK (restored.engine.getRefreshSteps() == 64);
    CHECK (restored.engine.sourceCellAt (0, 0, 2) == original.engine.sourceCellAt (0, 0, 2));
    CHECK (restored.engine.sourceCellAt (0, 7, 63) == original.engine.sourceCellAt (0, 7, 63));
    CHECK (restored.engine.sourceCellAt (15, 7, 63).span == 8);
    restored.engine.copySourcePattern (0, 1);
    CHECK (restored.engine.sourceCellAt (1, 0, 2).span == 4);
    const nlohmann::json cellJson = original.engine.sourceCellAt (0, 0, 2);
    CHECK (cellJson.get<Cell>().span == 4);
    payload.erase ("cellSpans");
    REQUIRE (restored.engine.deserializeForPersistence (payload));
    CHECK (restored.engine.sourceCellAt (0, 0, 2).span == 1);
    CHECK (restored.engine.sourceCellAt (0, 0, 2).roll == 3);
    CHECK_FALSE (restored.engine.serializeForPersistence().contains ("cellSpans"));
    payload["cellSpans"] = { { 0, 0, 2, 2.5 } };
    CHECK_FALSE (restored.engine.deserializeForPersistence (payload));
}

TEST_CASE ("Split edits round trip and copy with their step in existing project files", "[engine][persistence][split-edits]")
{
    EngineFixture fixture;
    fixture.clearAll();
    Cell cell { .enabled = true, .velocity = 86, .probability = 61, .roll = 8 };
    cell.splitGates[2].setProbability (28);
    cell.splitGates[7].setCycle (8, 0b10000001);
    cell.setSplitVelocity (0, 48);
    fixture.engine.setCell (0, 0, 2, cell);
    auto saved = fixture.engine.serializeForPersistence();
    CHECK (saved["v"] == 1);
    CHECK (saved["splitGates"].size() == 3);
    REQUIRE (fixture.engine.deserializeForPersistence (saved));
    CHECK (fixture.engine.sourceCellAt (0, 0, 2) == cell);
    fixture.engine.copySourcePattern (0, 1);
    CHECK (fixture.engine.sourceCellAt (1, 0, 2) == cell);
    const nlohmann::json json = cell;
    CHECK (json.get<Cell>() == cell);
    saved.erase ("splitGates");
    REQUIRE (fixture.engine.deserializeForPersistence (saved));
    const auto legacy = fixture.engine.sourceCellAt (0, 0, 2);
    CHECK (legacy.probability == 61);
    CHECK (legacy.roll == 8);
    CHECK (legacy.splitGates == Cell {}.splitGates);
    CHECK (legacy.splitVelocity (0) == 86);
    CHECK_FALSE (fixture.engine.serializeForPersistence().contains ("splitGates"));
    saved["splitGates"] = { { 0, 0, 2, 0, 50, 2.5, 1, 48 } };
    CHECK_FALSE (fixture.engine.deserializeForPersistence (saved));
}

TEST_CASE ("Generated pattern length persists separately from the active grid", "[engine][persistence][generation]")
{
    EngineFixture original, restored;
    original.engine.setStepCount (12);
    original.engine.setGeneratedStepCount (36);
    original.engine.setRefreshSteps (24);
    auto payload = original.engine.serializeForPersistence();
    REQUIRE (restored.engine.deserializeForPersistence (payload));
    CHECK (restored.engine.getStepCount() == 12);
    CHECK (restored.engine.getGeneratedStepCount() == 36);
    CHECK (restored.engine.getRefreshSteps() == 24);

    payload.erase ("generatedStepCount");
    payload["refreshSteps"] = 8;
    REQUIRE (restored.engine.deserializeForPersistence (payload));
    CHECK (restored.engine.getGeneratedStepCount() == 12);
    CHECK (restored.engine.getRefreshSteps() == 8);
}

TEST_CASE ("cell nudges round trip in v1 without confusing legacy cycle tracks", "[engine][persistence][nudge]")
{
    EngineFixture original, restored;
    original.clearAll();
    original.engine.setCell (0, 0, 2, true, 77, 63, 4, 5, 3);
    original.engine.setCellNudge (0, 0, 2, -37);
    original.engine.setCellNudge (15, 7, 31, 82);
    auto payload = original.engine.serializeForPersistence();
    CHECK (payload["v"] == 1);
    REQUIRE (restored.engine.deserializeForPersistence (payload));
    CHECK (restored.engine.sourceCellAt (0, 0, 2) == original.engine.sourceCellAt (0, 0, 2));
    CHECK (restored.engine.sourceCellAt (15, 7, 31).nudge == 82);
    CHECK_FALSE (restored.engine.sourceCellAt (15, 7, 31).enabled);
    const nlohmann::json cellJson = original.engine.sourceCellAt (0, 0, 2);
    CHECK (cellJson.get<Cell>().nudge == -37);
    payload.erase ("cellNudges");
    REQUIRE (restored.engine.deserializeForPersistence (payload));
    CHECK (restored.engine.sourceCellAt (0, 0, 2).nudge == 0);
    CHECK (restored.engine.sourceCellAt (15, 7, 31).nudge == 0);
    payload["cells"] = { { 0, 0, 2, 1, 77, 63, 4, 2, 0, 3 } };
    REQUIRE (restored.engine.deserializeForPersistence (payload));
    CHECK (restored.engine.sourceCellAt (0, 0, 2).cycleMask == 4);
    CHECK (restored.engine.sourceCellAt (0, 0, 2).roll == 3);
    CHECK (restored.engine.sourceCellAt (0, 0, 2).nudge == 0);
    payload["cellNudges"] = { { 0, 0, 2, "bad" } };
    CHECK_FALSE (restored.engine.deserializeForPersistence (payload));
    original.engine.setCellNudge (0, 0, 2, -500);
    CHECK (original.engine.sourceCellAt (0, 0, 2).nudge == -100);
}

TEST_CASE ("persistence payload restores source data", "[engine][persistence]")
{
    EngineFixture original;
    EngineFixture restored;

    original.clearAll();
    restored.clearAll();
    original.engine.setGenerationMode (GenerationMode::staticSource);
    original.engine.setStaticSource (2);
    original.engine.setStepCount (7);
    original.engine.setChannelCount (4);
    original.engine.setChannelLabel (0, "Sub");
    original.engine.setChannelNote (0, 35);
    original.engine.setChannelLock (0, 1);
    original.engine.setChannelLoopLength (0, 5, 2);
    original.engine.setDeviceActive (false);
    original.engine.setVelocityHumanize (12);
    original.engine.setTimingHumanize (8);
    original.engine.setCell (1, 0, 2, true, 77, 25, 1);
    original.engine.setSourceChannelMute (1, 0, true);

    const auto state = original.engine.serializeForPersistence();
    REQUIRE (restored.engine.deserializeForPersistence (state));

    REQUIRE (restored.engine.getStepCount() == 7);
    REQUIRE (restored.engine.getChannelCount() == 4);
    REQUIRE (restored.engine.channelAt (0).label == "Sub");
    REQUIRE (restored.engine.channelAt (0).note == 35);
    REQUIRE (restored.engine.channelAt (0).lock == 1);
    REQUIRE (restored.engine.channelAt (0).loopStart == 2);
    REQUIRE (restored.engine.channelAt (0).loopLength == 5);
    REQUIRE_FALSE (restored.engine.isDeviceActive());
    REQUIRE (restored.engine.getVelocityHumanize() == 12);
    REQUIRE (restored.engine.getTimingHumanize() == 8);
    REQUIRE (restored.engine.getGenerationMode() == GenerationMode::staticSource);
    REQUIRE (restored.engine.getStaticSource() == 2);
    REQUIRE (restored.engine.sourceCellAt (1, 0, 2).enabled);
    REQUIRE (restored.engine.sourceCellAt (1, 0, 2).velocity == 77);
    REQUIRE (restored.engine.sourceCellAt (1, 0, 2).probability == 25);
    REQUIRE (restored.engine.sourceCellAt (1, 0, 2).cycle == 1);
    REQUIRE (restored.engine.sourceChannelMutedAt (1, 0));
}

TEST_CASE ("persistence serializes cells beyond the active pattern step count", "[engine][persistence]")
{
    EngineFixture original;
    EngineFixture restored;

    original.engine.setStepCount (8);
    original.engine.setStaticSource (0);
    original.engine.setSourceStepCount (1, 16);
    original.engine.setCell (0, 0, 3, true, 80, 100, 1);
    original.engine.setCell (1, 1, 12, true, 90, 100, 1);

    const auto payload = original.engine.serializeForPersistence();
    REQUIRE (payload["stepCount"] == 8);
    REQUIRE (payload["cells"].size() >= 2);

    bool foundLongPatternCell = false;
    for (const auto& entry : payload["cells"])
    {
        if (entry.is_array() && entry.size() >= 4
            && entry[0].get<int>() == 1
            && entry[1].get<int>() == 1
            && entry[2].get<int>() == 12
            && entry[3].get<int>() == 1)
        {
            foundLongPatternCell = true;
            break;
        }
    }
    REQUIRE (foundLongPatternCell);

    REQUIRE (restored.engine.deserializeForPersistence (payload));
    REQUIRE (restored.engine.sourceCellAt (0, 0, 3).enabled);
    REQUIRE (restored.engine.sourceCellAt (1, 1, 12).enabled);
    REQUIRE (restored.engine.sourceCellAt (1, 1, 12).velocity == 90);
}

TEST_CASE ("persistence payload restores per-source resolution", "[engine][persistence]")
{
    EngineFixture original;
    EngineFixture restored;

    original.engine.setStepCount (16);
    original.engine.setRate ("16n");
    original.engine.setSourceStepCount (2, 11);
    original.engine.setSourceRate (2, "8n");
    original.engine.setStaticSource (2);

    const auto state = original.engine.serializeForPersistence();
    REQUIRE (restored.engine.deserializeForPersistence (state));

    REQUIRE (restored.engine.getStaticSource() == 2);
    REQUIRE (restored.engine.getSourceStepCount (0) == 16);
    REQUIRE (restored.engine.getSourceStepCount (2) == 11);
    REQUIRE (std::string { restored.engine.getSourceRate (0) } == "16n");
    REQUIRE (std::string { restored.engine.getSourceRate (2) } == "8n");
    REQUIRE (restored.engine.getStepCount() == 11);
    REQUIRE (std::string { restored.engine.getRate() } == "8n");
}

TEST_CASE ("persistence restores each pattern's loop and direction with defaults for unused slots", "[engine][persistence]")
{
    EngineFixture original;
    original.engine.setStepCount (16);
    original.engine.setStaticSource (0);
    original.engine.setChannelLoopLength (0, 3, 2);
    original.engine.setChannelPlaybackMode (0, PlaybackMode::reverse);
    original.engine.setSourceStepCount (1, 12);
    original.engine.setStaticSource (1);
    original.engine.setChannelLoopLength (0, 5, 4);
    original.engine.setChannelPlaybackMode (0, PlaybackMode::ping_pong);

    auto payload = original.engine.serializeForPersistence();
    EngineFixture restored;
    REQUIRE (restored.engine.deserializeForPersistence (payload));

    restored.engine.setStaticSource (0);
    REQUIRE (restored.engine.channelAt (0).loopStart == 2);
    REQUIRE (restored.engine.channelAt (0).loopLength == 3);
    REQUIRE (restored.engine.channelAt (0).playbackMode == PlaybackMode::reverse);

    restored.engine.setStaticSource (1);
    REQUIRE (restored.engine.channelAt (0).loopStart == 4);
    REQUIRE (restored.engine.channelAt (0).loopLength == 5);
    REQUIRE (restored.engine.channelAt (0).playbackMode == PlaybackMode::ping_pong);

    restored.engine.setStaticSource (2);
    REQUIRE (restored.engine.getStepCount() == 16);
    REQUIRE (restored.engine.channelAt (0).loopStart == 0);
    REQUIRE (restored.engine.channelAt (0).loopLength == 16);
    REQUIRE (restored.engine.channelAt (0).playbackMode == PlaybackMode::normal);

    restored.engine.copySourcePattern (0, 2);
    REQUIRE (restored.engine.channelAt (0).loopLength == 3);
    REQUIRE (restored.engine.channelAt (0).playbackMode == PlaybackMode::reverse);

    for (auto& settings : payload["sourceSettings"])
        settings.erase (3);
    REQUIRE (restored.engine.deserializeForPersistence (payload));
    REQUIRE (restored.engine.channelAt (0).playbackMode == PlaybackMode::ping_pong);
    restored.engine.setStaticSource (2);
    REQUIRE (restored.engine.channelAt (0).playbackMode == PlaybackMode::normal);

    payload.erase ("sourceSettings");
    REQUIRE (restored.engine.deserializeForPersistence (payload));
    restored.engine.setStaticSource (2);
    CHECK (restored.engine.getStepCount() == 16);
    CHECK (restored.engine.channelAt (0).loopLength == 16);
    CHECK (restored.engine.channelAt (0).playbackMode == PlaybackMode::normal);
}

TEST_CASE ("serializeForPersistence roundtrips sparse pattern", "[engine][persistence]")
{
    EngineFixture original;
    original.engine.setStepCount (8);
    original.engine.setChannelCount (2);
    original.engine.setSwing (25);
    original.engine.setSwingSubdivisionIndex (1);
    original.engine.setCell (0, 0, 0, true, 64, 30, 1, 0, false, 3);
    original.engine.setChannelLabel (0, "Sub");
    original.engine.setChannelNote (1, 50);

    const auto payload = original.engine.serializeForPersistence();
    REQUIRE (payload["v"] == 1);
    REQUIRE (payload["stepCount"] == 8);
    REQUIRE (payload["channelCount"] == 2);
    REQUIRE (payload["swing"] == 25);
    REQUIRE (payload["swingSubdivisionIndex"] == 1);
    REQUIRE (payload["sourceSettings"].size() == Constants::sourceCount);
    REQUIRE_FALSE (payload.contains ("nativeTiming"));
    REQUIRE (payload["cells"].size() >= 1);

    const auto json = payload.dump();
    REQUIRE (json.size() < 5000);

    EngineFixture restored;
    REQUIRE (restored.engine.deserializeForPersistence (nlohmann::json::parse (json)));

    REQUIRE (restored.engine.getStepCount() == 8);
    REQUIRE (restored.engine.getChannelCount() == 2);
    REQUIRE (restored.engine.getSwing() == 25);
    REQUIRE (restored.engine.getSwingSubdivisionIndex() == 1);
    REQUIRE (restored.engine.sourceCellAt (0, 0, 0).enabled);
    REQUIRE (restored.engine.sourceCellAt (0, 0, 0).velocity == 64);
    REQUIRE (restored.engine.sourceCellAt (0, 0, 0).roll == 3);
    REQUIRE (restored.engine.channelAt (0).label == "Sub");
    REQUIRE (restored.engine.channelAt (1).note == 50);
}

TEST_CASE ("typed document state round-trips through persistence", "[engine][persistence]")
{
    EngineFixture original;
    original.engine.setStepCount (12);
    original.engine.setSwing (25);
    original.engine.setTempo (133.5);
    original.engine.setCell (3, 1, 7, true, 64, 30, 2, 0, false, 3);
    original.engine.setChannelLabel (0, "Sub");
    original.engine.setChannelNote (1, 50);

    // Keep the two complete 16-pattern documents off the thread stack.
    const auto saved = std::make_unique<DocumentState>();
    const auto actual = std::make_unique<DocumentState>();
    original.engine.fillDocumentState (*saved);
    const auto& document = *saved;
    REQUIRE (KickSnareHatEngine::documentToJson (document) == original.engine.serializeForPersistence());

    EngineFixture restored;
    REQUIRE (restored.engine.deserializeForPersistence (KickSnareHatEngine::documentToJson (document)));
    restored.engine.fillDocumentState (*actual);
    CHECK (*actual == document);
    restored.engine.setCellVelocity (3, 1, 7, 65);
    restored.engine.fillDocumentState (*actual);
    CHECK_FALSE (*actual == document);
}

TEST_CASE ("engine change notifications do not need status messages", "[engine][persistence]")
{
    int changes = 0;
    EngineCallbacks callbacks;
    callbacks.changed = [&] { ++changes; };
    KickSnareHatEngine engine { callbacks };
    engine.setSwing (40);
    CHECK (changes > 0);
    const auto afterSwing = changes;
    engine.setCell (0, 0, 0, true, 100, 100, 1, 0, false, 1);
    REQUIRE (engine.isPreviewDirty());
    engine.flushPreview();
    CHECK (changes > afterSwing);
}

TEST_CASE ("Missing swing targets default to 1x and former 4x targets clamp to 2x", "[engine][persistence]")
{
    EngineFixture fixture;
    auto payload = fixture.engine.serializeForPersistence();
    REQUIRE (fixture.engine.getSwingSubdivisionIndex() == 0);
    payload["swing"] = 37;
    int expected = 0;
    SECTION ("Missing target") { payload.erase ("swingSubdivisionIndex"); }
    SECTION ("Former 4x target")
    {
        payload["swingSubdivisionIndex"] = 2;
        expected = 1;
    }

    REQUIRE (fixture.engine.deserializeForPersistence (payload));
    REQUIRE (fixture.engine.getSwingSubdivisionIndex() == expected);
    CHECK (fixture.engine.getSwing() == 37);
    CHECK (fixture.engine.serializeForPersistence()["swingSubdivisionIndex"] == expected);
}

TEST_CASE ("serializeForPersistence includes channel settings", "[engine][persistence]")
{
    EngineFixture original;
    original.engine.setStepCount (16);
    original.engine.setChannelCount (8);
    original.engine.setChannelNote (0, 36);
    original.engine.setChannelNote (1, 38);
    original.engine.setChannelLoopLength (0, 16);
    original.engine.setChannelLock (1, 2);
    original.engine.setChannelPlaybackMode (1, PlaybackMode::ping_pong);
    original.engine.setGenerationMode (GenerationMode::staticSource);
    original.engine.setCell (0, 0, 0, true, 100, 100, 1);
    original.engine.setCell (1, 1, 4, true, 80, 50, 4, 3, true, 6);

    const auto payload = original.engine.serializeForPersistence();

    EngineFixture restored;
    REQUIRE (restored.engine.deserializeForPersistence (payload));

    REQUIRE (restored.engine.channelAt (0).note == 36);
    REQUIRE (restored.engine.channelAt (1).note == 38);
    REQUIRE (restored.engine.channelAt (0).loopLength == 16);
    REQUIRE (restored.engine.channelAt (1).lock == 2);
    REQUIRE (restored.engine.channelAt (1).playbackMode == PlaybackMode::ping_pong);
    REQUIRE (restored.engine.getGenerationMode() == GenerationMode::staticSource);
    REQUIRE (restored.engine.sourceCellAt (0, 0, 0).enabled);
    REQUIRE (restored.engine.sourceCellAt (1, 1, 4).enabled);
    REQUIRE (restored.engine.sourceCellAt (1, 1, 4).velocity == 80);
    REQUIRE (restored.engine.sourceCellAt (1, 1, 4).probability == 50);
    REQUIRE (restored.engine.sourceCellAt (1, 1, 4).cycle == 4);
    REQUIRE (restored.engine.sourceCellAt (1, 1, 4).cycleMask == 7);
    REQUIRE (restored.engine.sourceCellAt (1, 1, 4).roll == 6);
}

TEST_CASE ("channel audition emits configured note", "[engine][persistence]")
{
    EngineFixture fixture;
    fixture.clearAll();
    fixture.engine.setChannelCount (3);
    fixture.engine.setChannelNote (1, 42);

    const auto note = fixture.engine.auditionChannel (1);

    REQUIRE (note.has_value());
    REQUIRE (note->pitch == 42);
    REQUIRE (note->velocity == 100);
    REQUIRE (note->channel == Constants::defaultMidiChannel);
    REQUIRE (note->durationMs == Constants::defaultNoteDurationMs);
    REQUIRE (note->delayMs == 0.0);
}

TEST_CASE ("Songs and independent sound locks round trip in v1 projects", "[engine][song][locks]")
{
    EngineFixture fixture;
    auto& engine = fixture.engine;
    auto state = engine.serializeForPersistence();
    CHECK_FALSE (state.contains ("song"));
    CHECK_FALSE (state.contains ("soundLocks"));
    state["melodicLocks"] = { { 0, 1, 0, 81 }, { 0, 1, 1, 76 }, { 0, 1, 2, 68, true }, { 0, 1, 11, 201, true },
                              { 0, 1, 12, 11 }, { 0, 1, 13, 21 }, { 0, 1, 14, 31 }, { 0, 1, 15, 41 }, { 0, 1, 16, 51, true } };
    state["song"] = { { "enabled", true }, { "blocks", { { 15, 1 }, { 2, 8 } } } };
    Cell cell;
    for (size_t i = 0; i < TrackSound::lanes.size(); ++i)
    {
        const auto& lane = TrackSound::lanes[i];
        cell.soundLocks[i] = lane.encode (i % 2 ? lane.low : lane.high);
        state["soundLocks"].push_back ({ 15, 3, 63, i, cell.soundLocks[i] });
    }
    state["soundLocks"][9].push_back (true);
    cell.soundLocks.setGlide (9, true);
    REQUIRE (engine.deserializeForPersistence (state));
    CHECK (engine.sourceCellAt (15, 3, 63).soundLocks == cell.soundLocks);
    CHECK_FALSE (engine.sourceCellAt (15, 3, 63).enabled);
    const auto saved = engine.serializeForPersistence();
    REQUIRE (saved["soundLocks"].size() == 11);
    CHECK (saved["extraSoundLocks"][0] == state["soundLocks"][11]);
    auto combined = saved["soundLocks"];
    combined.push_back (saved["extraSoundLocks"][0]);
    CHECK (combined == state["soundLocks"]);
    REQUIRE (engine.deserializeForPersistence (saved));
    CHECK (engine.sourceCellAt (15, 3, 63).soundLocks == cell.soundLocks);
    CHECK (saved["melodicLocks"] == state["melodicLocks"]);
    CHECK (saved["song"] == state["song"]);
    state["song"]["blocks"][0][1] = 0;
    CHECK_FALSE (engine.deserializeForPersistence (state));
    state["song"] = saved["song"];
    state["soundLocks"][0][3] = TrackSound::lanes.size();
    CHECK_FALSE (engine.deserializeForPersistence (state));
}

TEST_CASE ("Legacy outgoing Mod glides migrate once to their destinations", "[engine][locks]")
{
    EngineFixture fixture;
    auto& engine = fixture.engine;
    auto state = engine.serializeForPersistence();
    state["soundLocks"] = { { 0, 0, 1, 3, 1, true }, { 0, 0, 4, 3, 201 }, { 0, 0, 7, 3, 50 } };
    state["melodicLocks"] = { { 0, 0, 9, 1 }, { 0, 4, 9, 201, true } };
    REQUIRE (engine.deserializeForPersistence (state));
    const auto saved = engine.serializeForPersistence();
    CHECK (saved["modGlideInto"] == true);
    CHECK (saved["soundLocks"][0].size() == 5);
    CHECK (saved["soundLocks"][1].at (5) == true);
    CHECK (saved["melodicLocks"][0].at (4) == true);
    CHECK (saved["melodicLocks"][1].size() == 4);
    REQUIRE (engine.deserializeForPersistence (saved));
    CHECK (engine.serializeForPersistence() == saved);
    state["modGlideInto"] = 1;
    CHECK_FALSE (engine.deserializeForPersistence (state));
}

TEST_CASE ("Fine dial values survive persistence and give way to Mod", "[engine][sound][fine]")
{
    EngineFixture fixture;
    auto& engine = fixture.engine;
    engine.setChannelSound (0, TrackSound::module, 1);
    engine.setChannelSound (0, TrackSound::filter, -12.3);
    engine.setChannelSound (0, TrackSound::volume, 79.8);
    engine.setChannelSound (0, TrackSound::resonance, 63.7);
    auto data = engine.serializeForPersistence();
    REQUIRE (engine.deserializeForPersistence (data));
    auto sound = engine.channelAt (0).sound;
    CHECK (std::abs (sound.precise (TrackSound::filter, sound.current().tone) + 12.3) < 1e-6);
    CHECK (std::abs (sound.precise (TrackSound::volume, sound.level) - 79.8) < 1e-6);
    SoundLocks locks {};
    CHECK (sound.resonanceTenths == 637);
    locks[11] = TrackSound::lanes[11].encode (34);
    locks[3] = TrackSound::lanes[3].encode (0);
    sound.applyLocks (locks);
    CHECK (std::abs (sound.precise (TrackSound::filter, sound.current().tone)) < 1e-6);
    CHECK (sound.resonanceTenths == 340);
    REQUIRE (data["soundFine"][0].size() == 2);
    REQUIRE (data["resonanceTenths"][0][1] == 637);
    data["resonanceTenths"][0][1] = 1001;
    CHECK_FALSE (engine.deserializeForPersistence (data));
    data.erase ("resonanceTenths");
    data["soundFine"][0][2] = 637;
    REQUIRE (engine.deserializeForPersistence (data));
    CHECK (engine.channelAt (0).sound.resonanceTenths == 637);
    data["soundFine"][0][2] = 1001;
    CHECK_FALSE (engine.deserializeForPersistence (data));
    data["soundFine"][0].erase (2);
    REQUIRE (engine.deserializeForPersistence (data));
    CHECK (engine.channelAt (0).sound.resonanceTenths == 750);
    data["soundFine"][0][1][0] = 12;
    CHECK_FALSE (engine.deserializeForPersistence (data));
    MelodicSettings synth;
    synth.patch.set (MelodicPatch::attack, 0.4);
    CHECK (synth.patch.seconds (MelodicPatch::attack) > 0);
    CHECK (MelodicSettings::parse (synth.json()) == synth);
}

TEST_CASE ("Tune scale snapping repeats on both sides of C", "[engine][mod]")
{
    const auto& minor = factoryScales[7].pitches;
    CHECK (snapTune (2.1f, minor) == 3);
    CHECK (snapTune (-2.1f, minor) == -2);
    CHECK (snapTune (-11.8f, minor) == -12);
    CHECK (snapTune (23.8f, minor) == 24);
}

TEST_CASE ("A project saved by the pre-Glide 0.5.0 engine remains readable", "[engine][persistence][session]")
{
    // Actual output from 2da603d. Do not regenerate with the current writer.
    const std::string path = __FILE__;
    std::ifstream file (path.substr (0, path.find_last_of ("/\\") + 1) + "fixtures/v1-2da603d.kshproject");
    REQUIRE (file.good());
    const auto data = nlohmann::json::parse (file);
    EngineFixture fixture;
    REQUIRE (fixture.engine.deserializeForPersistence (data));
    const auto snapshot = fixture.engine.makePlaybackSnapshot();
    CHECK (snapshot.melodic.enabled);
    CHECK (snapshot.melodic.patch.values[MelodicPatch::impact] == 42);
    CHECK (snapshot.melodic.patch.fine[MelodicPatch::impact] == 4);
    CHECK (snapshot.sources[0][1][3].enabled);
    CHECK (snapshot.sources[0][1][3].velocity == 87);
    CHECK (fixture.engine.serializeForPersistence() == data);
}

TEST_CASE ("Note slides and Glide Mod survive saves and legacy patches", "[engine][melodic][glide]")
{
    EngineFixture fixture;
    auto& engine = fixture.engine;
    using P = MelodicPatch;
    MelodicSettings settings { true, {} };
    settings.patch.set (P::glide, 21.3);
    settings.patch.set (P::voiceMode, P::legato);
    settings.patch.set (P::portamento, P::always);
    settings.patch.set (P::impact, 82.4);
    settings.patch.set (P::filterEnv, -40);
    engine.setMelodic (settings);
    engine.setCell (0, 1, 3, Cell { .enabled = true, .noteGlide = true });
    REQUIRE (engine.editMelodicLocks ({ { 0, 3, 18, 81, true }, { 0, 2, 11, 101 } }));
    auto saved = engine.serializeForPersistence();
    REQUIRE (engine.deserializeForPersistence (saved));
    const auto snapshot = engine.makePlaybackSnapshot();
    CHECK (snapshot.melodic == settings);
    CHECK (snapshot.sources[0][1][3].noteGlide);
    CHECK (snapshot.sources[0][1][3].ccGlide == 0);
    auto mod = settings.patch;
    MelodicRack::apply (mod, snapshot.sourceSettings[0].melodicLocks[3]);
    CHECK (mod.values[P::glide] == 80);
    auto bad = saved;
    bad["noteGlides"][0][1] = -1;
    CHECK_FALSE (engine.deserializeForPersistence (bad));
    bad = saved;
    REQUIRE (saved["melodic"]["patch"].size() == 27);
    REQUIRE (saved["melodic"]["fine"].size() == 27);
    CHECK (saved["melodicLocks"].size() == 1);
    CHECK (saved["extraMelodicLocks"][0][2] == 18);
    bad["melodic"]["voiceMode"] = 3;
    CHECK_FALSE (engine.deserializeForPersistence (bad));
    bad = saved;
    bad["melodic"]["glideTenths"] = 1001;
    CHECK_FALSE (engine.deserializeForPersistence (bad));
    bad = saved;
    bad["extraMelodicLocks"][0][2] = 19;
    CHECK_FALSE (engine.deserializeForPersistence (bad));

    for (auto key : { "glideTenths", "voiceMode", "portamento" })
        saved["melodic"].erase (key);
    auto interim = saved;
    interim["melodic"]["patch"] = settings.patch.values;
    interim["melodic"]["fine"] = settings.patch.fine;
    interim["melodicLocks"].push_back (interim["extraMelodicLocks"][0]);
    interim.erase ("extraMelodicLocks");
    REQUIRE (engine.deserializeForPersistence (interim));
    auto restored = std::make_unique<PlaybackSnapshot>();
    engine.fillPlaybackSnapshot (*restored);
    CHECK (restored->melodic == settings);
    CHECK (restored->sourceSettings[0].melodicLocks[3][18] == 81);
    interim["melodic"]["patch"][P::voiceMode] = 3;
    CHECK_FALSE (engine.deserializeForPersistence (interim));
    saved.erase ("extraMelodicLocks");
    saved.erase ("noteGlides");
    REQUIRE (engine.deserializeForPersistence (saved));
    engine.fillPlaybackSnapshot (*restored);
    const auto& legacy = *restored;
    CHECK_FALSE (legacy.sources[0][1][3].noteGlide);
    CHECK (legacy.melodic.patch.values[P::voiceMode] == P::poly);
    CHECK (legacy.melodic.patch.values[P::glide] == 0);
    CHECK (std::abs (legacy.melodic.patch.precise (P::impact) - 82.4) < 0.001);
    CHECK (legacy.melodic.patch.values[P::filterEnv] == -40);
    CHECK (legacy.sourceSettings[0].melodicLocks[2][11] == 101);
}
