#pragma once

#include "KshTypes.h"
#include <optional>
#include <vector>

namespace ksh
{
struct JamHit
{
    double timestampMs = 0.0;
    int track = 0;
    int velocity = 100;
    int pitch = -1; // MIDI input supplies a pitch. Pads and drum keys supply a track.
};

struct JamTrack
{
    int pitch = -1;
    int hitsInOtherPatterns = 0;
    bool controller = false;
};

using JamTracks = std::array<JamTrack, Constants::maxChannels>;

struct JamTake
{
    struct Swing
    {
        int amount = 0;
        int subdivision = Constants::defaultSwingSubdivisionIndex;
    };

    static constexpr size_t maxHits = Constants::maxSteps * Constants::maxChannels * Constants::maxRoll;
    static constexpr double maxDurationMs = 48000.0;
    double bpm = 120.0;
    int steps = 16;
    SourcePattern pattern {};
    std::array<int, Constants::maxChannels> pitches = []
    {
        std::array<int, Constants::maxChannels> notes;
        notes.fill (-1);
        return notes;
    }();
    int droppedHits = 0;
    int droppedPitches = 0;
    std::optional<Swing> swing;
    [[nodiscard]] int requiredTracks() const;
};

/** Hits use one monotonic clock. The finish press marks the next downbeat. */
[[nodiscard]] std::optional<JamTake> transcribeJam (std::vector<JamHit> hits, double endMs, double previousTempo,
                                                    int swing, int swingSubdivision, int quantizeStrength = 0, const JamTracks& = {});
}
