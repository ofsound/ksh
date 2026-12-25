#include "KickSnareHatEngine.h"

namespace ksh
{
PlaybackSnapshot KickSnareHatEngine::makePlaybackSnapshot() const
{
    PlaybackSnapshot snapshot;
    fillPlaybackSnapshot (snapshot);
    return snapshot;
}

void KickSnareHatEngine::fillPlaybackSnapshot (PlaybackSnapshot& snapshot) const
{
    snapshot.generationVersion = generationVersion_;
    snapshot.generated = generated;
    snapshot.sources = sources;
    snapshot.sourceSettings = sourceSettings;
    for (size_t src = 0; src < sources.size(); ++src)
    {
        auto& lanes = snapshot.glideLanes[src];
        lanes.fill (0);
        for (size_t ch = 0; ch < sources[src].size(); ++ch)
            for (const auto& cell : sources[src][ch])
                lanes[ch] |= cell.soundLocks.glideMask();
        for (const auto& locks : sourceSettings[src].melodicLocks)
            lanes.back() |= locks.glideMask();
    }
    snapshot.sourceChannelMutes = sourceChannelMutes;
    snapshot.channels = channels;
    snapshot.generationMode = generationMode;
    snapshot.staticSource = staticSource;
    snapshot.stepCount = stepCount;
    snapshot.generatedStepCount = generatedStepCount;
    snapshot.channelCount = channelCount;
    snapshot.refreshSteps = refreshSteps;
    snapshot.beatsPerStep = beatsPerStep();
    snapshot.tempo = tempo;
    snapshot.stepIntervalMs = stepIntervalMs;
    snapshot.swing = swing;
    snapshot.swingSubdivisionIndex = swingSubdivisionIndex;
    snapshot.velocityHumanize = velocityHumanize;
    snapshot.timingHumanize = timingHumanize;
    snapshot.song = song;
    snapshot.timeline.build (song, sourceSettings);
    snapshot.melodic = melodic;
    snapshot.deviceActive = deviceActive;
    snapshot.hasEarlyCells = false;
    snapshot.hasSpannedCells = snapshot.hasNoteGlides = false;
    for (const auto& pattern : sources)
        for (const auto& channel : pattern)
            for (const auto& cell : channel)
            {
                snapshot.hasNoteGlides = snapshot.hasNoteGlides || (cell.enabled && cell.noteGlide);
                snapshot.hasEarlyCells = snapshot.hasEarlyCells || (cell.enabled && cell.nudge < 0);
                snapshot.hasSpannedCells = snapshot.hasSpannedCells || (cell.enabled && cell.span > 1);
            }
}

} // namespace ksh
