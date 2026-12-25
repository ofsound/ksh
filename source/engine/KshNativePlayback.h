#pragma once

#include "KshConstants.h"
#include "KshTypes.h"
#include "KshSong.h"
#include "KshMelodic.h"

#include <array>
#include <bitset>
#include <cstdint>
#include <optional>

namespace ksh
{

/** One emitted note and the grid cell it came from, reported from the audio thread for UI flashes. */
struct NativeHit
{
    int pitch = 0;
    int velocity = 0;
    int durationMs = Constants::defaultNoteDurationMs;
    int midiChannel = Constants::defaultMidiChannel;
    double delayMs = 0.0;
    int uiChannel = 0;
    int uiGeneratedStep = 0;
    int uiSource = 0;
    int uiSourceStep = 0;
    int uiCycleStep = 0; ///< One-based cycle gate position for this emitted note.

    [[nodiscard]] bool operator== (const NativeHit&) const = default;
};

/** A source cell reached this cycle position, including turns with its gate switched off. */
struct NativeCycleVisit
{
    int source = 0;
    int channel = 0;
    int step = 0;
    int cycleStep = 0;
    std::array<uint8_t, Constants::maxRoll> splitSteps {};
};

/** Source chosen for each generated cell (-1 = none), as picked by the audio thread. */
using GeneratedSources = std::array<std::array<int8_t, Constants::maxSteps>, Constants::maxChannels>;

struct GeneratedSourcesFrame
{
    GeneratedSources sources {};
    unsigned long basisVersion = 0; ///< Engine generation the audio thread had adopted.
};

struct PerformanceTrackMix
{
    using Mask = std::bitset<Constants::maxChannels>;
    Mask muted, solo;

    bool suppressed (size_t track) const noexcept
    {
        return solo.any() ? !solo[track] : muted[track];
    }

    bool operator== (const PerformanceTrackMix&) const = default;
};

struct PerformanceStepMutes
{
    std::array<std::bitset<Constants::cellsPerPattern>, Constants::sourceCount> patterns {};
    uint64_t documentEpoch = 0;
    std::array<PerformanceTrackMix, Constants::sourceCount> mix {};
};

/** Live controls sampled at the start of a playback callback. */
struct PlaybackMacros
{
    double beatsPerStep = 0.25;
    int swing = 0;
    int velocityHumanize = 0;
    int timingHumanize = 0;
    bool deviceActive = true;
    std::optional<int> patternSource; ///< Empty follows the manual selection and generation mode.
    uint32_t mutedTracks = 0; ///< Host mutes layer over the saved pattern mutes.
    const PerformanceStepMutes* stepMutes = nullptr; ///< Owned by the audio thread's mailbox for this callback.

    [[nodiscard]] bool isStepMuted (int source, int track, int step) const noexcept
    {
        return stepMutes != nullptr && source >= 0 && source < Constants::sourceCount
            && track >= 0 && track < Constants::maxChannels && step >= 0 && step < Constants::maxSteps
            && (stepMutes->mix[static_cast<size_t> (source)].suppressed (static_cast<size_t> (track))
                || stepMutes->patterns[static_cast<size_t> (source)][static_cast<size_t> (track * Constants::maxSteps + step)]);
    }
};

/** Immutable, realtime-safe view of everything the audio thread needs to evaluate steps live.
    Built on the message thread and handed to the audio thread via a lock-free mailbox. */
struct PlaybackSnapshot : PlaybackMacros
{
    Song song;
    SongTimeline timeline;
    MelodicSettings melodic {};
    std::array<std::array<uint32_t, Constants::maxChannels + 1>, Constants::sourceCount> glideLanes {};
    /** Bumped when the message thread deliberately chooses new generated sources;
        the audio thread then adopts {@link generated} instead of its own choices. */
    unsigned long generationVersion = 0;
    GeneratedPattern generated {};
    std::array<SourcePattern, Constants::sourceCount> sources {};
    std::array<SourceSettings, Constants::sourceCount> sourceSettings {};
    std::array<std::array<bool, Constants::maxChannels>, Constants::sourceCount> sourceChannelMutes {};
    std::array<Channel, Constants::maxChannels> channels {};
    GenerationMode generationMode = GenerationMode::staticSource;
    int staticSource = 0;
    uint64_t patternSelectionRevision = 0;
    int stepCount = 16;
    int generatedStepCount = 16;
    int channelCount = Constants::defaultChannelCount;
    bool hasMelodicRow() const
    {
        return melodic.enabled || std::any_of (channels.begin(), channels.begin() + channelCount,
            [] (const auto& track) { return !track.controller && !track.sound.enabled; });
    }

    int refreshSteps = 16;
    double tempo = 120.0;
    double stepIntervalMs = 125.0;
    int swingSubdivisionIndex = Constants::defaultSwingSubdivisionIndex;
    bool hasEarlyCells = false;
    bool hasSpannedCells = false, hasNoteGlides = false;
};

} // namespace ksh
