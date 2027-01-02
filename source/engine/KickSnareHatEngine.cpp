#include "KickSnareHatEngine.h"
#include "KshJson.h"
#include "KshMath.h"
#include "KshPersistence.h"

#include <algorithm>
#include <cmath>
#include <tuple>

namespace ksh
{
namespace
{
int clampSource (int source)
{
    return clampInt (source, 0, Constants::sourceCount - 1);
}

int clampChannel (int channel)
{
    return clampInt (channel, 0, Constants::maxChannels - 1);
}

int clampStep (int step)
{
    return clampInt (step, 0, Constants::maxSteps - 1);
}

void clampChannelLoopRange (Channel& channel, int stepCount)
{
    stepCount = clampInt (stepCount, 1, Constants::maxSteps);
    channel.loopStart = clampInt (channel.loopStart, 0, stepCount - 1);
    channel.loopLength = clampInt (channel.loopLength, 1, stepCount - channel.loopStart);
}

void clampLoopRange (LoopRange& range, int stepCount)
{
    stepCount = clampInt (stepCount, 1, Constants::maxSteps);
    range.loopStart = clampInt (range.loopStart, 0, stepCount - 1);
    range.loopLength = clampInt (range.loopLength, 1, stepCount - range.loopStart);
}

void copyLoopRange (Channel& channel, const LoopRange& range)
{
    channel.loopStart = range.loopStart;
    channel.loopLength = range.loopLength;
}

int normalizeRoll (int roll)
{
    return clampInt (roll, 1, Constants::maxRoll);
}

struct NormalizedCellParams
{
    int probability;
    int cycle;
    int cycleMask;
    int roll;
};

NormalizedCellParams normalizeCellParams (const std::optional<int>& probability,
                                          const std::optional<int>& cycle,
                                          const std::optional<int>& cycleMask,
                                          const std::optional<int>& roll,
                                          const Cell& currentCell)
{
    NormalizedCellParams params;
    params.probability = probability.value_or (currentCell.probability);
    params.cycle = cycle.value_or (currentCell.cycle);
    params.cycleMask = cycleMask.value_or (currentCell.cycleMask);
    params.roll = roll.value_or (currentCell.roll);
    params.cycle = clampInt (params.cycle, 1, 64);

    return {
        clampInt (params.probability, 0, 100),
        params.cycle,
        normalizeCycleMask (params.cycleMask, params.cycle),
        normalizeRoll (params.roll)
    };
}

nlohmann::json cellToJson (const Cell& cell, bool oneBasedSource = false)
{
    nlohmann::json result = cell;
    if (oneBasedSource)
        result["source"] = cell.source + 1;
    return result;
}

GenerationMode generationModeFromJson (const nlohmann::json& state, GenerationMode fallback)
{
    if (! state.contains ("generationMode"))
        return fallback;

    if (state["generationMode"].is_string())
        return normalizeGenerationMode (state["generationMode"].get<std::string>());

    return fallback;
}

nlohmann::json playbackModesToJson (const SourceSettings& settings)
{
    auto modes = nlohmann::json::array();
    const auto last = std::find_if (settings.playbackModes.rbegin(), settings.playbackModes.rend(),
                                   [] (PlaybackMode mode) { return mode != PlaybackMode::normal; });
    for (auto mode = settings.playbackModes.begin(); mode != last.base(); ++mode)
        modes.push_back (playbackModeToString (*mode));
    return modes;
}
} // namespace

namespace
{
double defaultEngineRandom()
{
    static thread_local std::mt19937 generator { std::random_device{}() };
    static thread_local std::uniform_real_distribution<double> distribution (0.0, 1.0);
    return distribution (generator);
}
} // namespace

KickSnareHatEngine::KickSnareHatEngine (EngineCallbacks callbacksIn)
    : callbacks (std::move (callbacksIn))
{
    if (! callbacks.rng)
        callbacks.rng = defaultEngineRandom;

    initChannels();
    // The pattern arrays already contain default cells. Avoid building a
    // second full pattern on the host's stack during startup.
    for (auto& settings : sourceSettings)
        settings = defaultSourceSettings();
    generateWindow (0, generatedBufferLength(), true);
}

EngineStateSnapshot KickSnareHatEngine::stateSnapshot() const
{
    EngineStateSnapshot snapshot;
    snapshot.stepCount = stepCount;
    snapshot.generatedStepCount = generatedStepCount;
    snapshot.channelCount = channelCount;
    snapshot.refreshSteps = refreshSteps;
    snapshot.generationMode = generationMode;
    snapshot.staticSource = staticSource;
    snapshot.rate = rate;
    snapshot.tempo = tempo;
    snapshot.stepIntervalMs = stepIntervalMs;
    snapshot.swing = swing;
    snapshot.swingSubdivisionIndex = swingSubdivisionIndex;
    snapshot.velocityHumanize = velocityHumanize;
    snapshot.timingHumanize = timingHumanize;
    snapshot.song = song;
    snapshot.melodic = melodic;
    snapshot.deviceActive = deviceActive;
    snapshot.currentStep = currentStep;
    snapshot.playingStepOneBased = playingStepOneBased;
    snapshot.channels = channels;
    snapshot.sources = sources;
    snapshot.sourceSettings = sourceSettings;
    snapshot.sourceChannelMutes = sourceChannelMutes;
    snapshot.generated = generated;
    snapshot.activeSourceIndicesCallCount = activeSourceIndicesCallCount;
    snapshot.randomCallCount = randomCallCount;
    return snapshot;
}

const Channel& KickSnareHatEngine::channelAt (int channel) const
{
    return channels[static_cast<size_t> (clampChannel (channel))];
}

const Cell& KickSnareHatEngine::sourceCellAt (int source, int channel, int step) const
{
    return sources[static_cast<size_t> (clampSource (source))][static_cast<size_t> (clampChannel (channel))]
                  [static_cast<size_t> (clampStep (step))];
}

const Cell& KickSnareHatEngine::generatedCellAt (int channel, int step) const
{
    return generated[static_cast<size_t> (clampChannel (channel))][static_cast<size_t> (clampStep (step))];
}

bool KickSnareHatEngine::sourceChannelMutedAt (int source, int channel) const
{
    return isSourceChannelMuted (source, channel);
}

int KickSnareHatEngine::getSourceStepCount (int source) const
{
    return sourceSettings[static_cast<size_t> (clampSource (source))].stepCount;
}

std::string_view KickSnareHatEngine::getSourceRate (int source) const
{
    return sourceSettings[static_cast<size_t> (clampSource (source))].rate;
}

void KickSnareHatEngine::initChannels()
{
    for (int i = 0; i < Constants::maxChannels; ++i)
        channels[static_cast<size_t> (i)] = defaultChannel (i);
}

int KickSnareHatEngine::activeSettingsSource() const
{
    return staticSource >= 0 ? clampSource (staticSource) : 0;
}

int KickSnareHatEngine::generatedBufferLength() const
{
    // In static mode the generated cache can cover both the source grid and the saved generation length.
    return generationMode == GenerationMode::staticSource ? std::max (stepCount, generatedStepCount) : generatedStepCount;
}

void KickSnareHatEngine::applyActiveSourceSettings()
{
    const auto activeSource = activeSettingsSource();
    auto& settings = sourceSettings[static_cast<size_t> (activeSource)];
    stepCount = clampInt (settings.stepCount, 1, Constants::maxSteps);
    rate = Constants::normalizeRate (settings.rate);
    currentStep = mod (currentStep, stepCount);

    for (int channel = 0; channel < Constants::maxChannels; ++channel)
    {
        const auto index = static_cast<size_t> (channel);
        auto& range = settings.loopRanges[index];
        clampLoopRange (range, stepCount);
        copyLoopRange (channels[index], range);
        channels[index].playbackMode = settings.playbackModes[index];
    }

    updateStepIntervalMs();
}

double KickSnareHatEngine::nextRandom() const
{
    ++randomCallCount;

    if (! testRandomValues.empty())
    {
        const auto value = testRandomValues[testRandomIndex % testRandomValues.size()];
        ++testRandomIndex;
        return value;
    }

    return callbacks.rng ? callbacks.rng() : defaultEngineRandom();
}

int KickSnareHatEngine::mod (int value, int divisor)
{
    const auto result = value % divisor;
    return result < 0 ? result + divisor : result;
}

double KickSnareHatEngine::beatsPerStep() const
{
    return Constants::beatsForRate (rate);
}

void KickSnareHatEngine::updateStepIntervalMs()
{
    const double quarterMs = 60000.0 / tempo;
    stepIntervalMs = quarterMs * beatsPerStep();
}

void KickSnareHatEngine::setStepCount (int count)
{
    const int previousStepCount = stepCount;
    stepCount = clampInt (count, 1, Constants::maxSteps);
    const auto activeSource = activeSettingsSource();
    auto& settings = sourceSettings[static_cast<size_t> (activeSource)];
    settings.stepCount = stepCount;
    currentStep = mod (currentStep, stepCount);

    for (int channelIndex = 0; channelIndex < Constants::maxChannels; ++channelIndex)
    {
        auto& range = settings.loopRanges[static_cast<size_t> (channelIndex)];
        if (range.loopStart == 0 && range.loopLength == previousStepCount)
            range.loopLength = stepCount;

        clampLoopRange (range, stepCount);
        copyLoopRange (channels[static_cast<size_t> (channelIndex)], range);
    }

    recomposeGenerated();
    status ([&] { return "steps " + std::to_string (stepCount); });
}

void KickSnareHatEngine::setGeneratedStepCount (int count)
{
    count = clampInt (count, 1, Constants::maxSteps);
    if (generatedStepCount == count)
        return;

    generatedStepCount = count;
    refreshSteps = clampInt (refreshSteps, 1, generatedStepCount);
    ++generationVersion_;
    recomposeGenerated();
    status ([&] { return "generated_steps " + std::to_string (generatedStepCount); });
}

void KickSnareHatEngine::setSourceStepCount (int source, int count)
{
    source = clampSource (source);

    if (source == activeSettingsSource())
    {
        setStepCount (count);
        status ([&] { return "source_steps " + std::to_string (source + 1) + " " + std::to_string (stepCount); });
        return;
    }

    auto& settings = sourceSettings[static_cast<size_t> (source)];
    const int previousStepCount = settings.stepCount;
    settings.stepCount = clampInt (count, 1, Constants::maxSteps);
    for (auto& range : settings.loopRanges)
    {
        if (range.loopStart == 0 && range.loopLength == previousStepCount)
            range.loopLength = settings.stepCount;
        clampLoopRange (range, settings.stepCount);
    }
    recomposeGenerated();
    status ([&] { return "source_steps " + std::to_string (source + 1) + " " + std::to_string (settings.stepCount); });
}

void KickSnareHatEngine::setChannelCount (int count)
{
    channelCount = clampInt (count, 1, Constants::maxChannels);
    recomposeGenerated();
    status ([&] { return "channels " + std::to_string (channelCount); });
}

void KickSnareHatEngine::setRefreshSteps (int count)
{
    refreshSteps = clampInt (count, 1, generatedStepCount);
    ++playbackSnapshotVersion_;
    status ([&] { return "refresh_steps " + std::to_string (refreshSteps); });
}

void KickSnareHatEngine::setGenerationMode (GenerationMode mode)
{
    generationMode = mode;
    recomposeGenerated();
    status ([&] { return "mode " + std::string { generationModeToString (generationMode) }; });
}

void KickSnareHatEngine::setStaticSource (int source)
{
    staticSource = source < 0 ? Constants::mutedStaticSource : clampSource (source);

    if (staticSource >= 0)
        applyActiveSourceSettings();

    ++playbackSnapshotVersion_;

    if (generationMode == GenerationMode::staticSource)
        recomposeGenerated();

    status ([&] { return staticSource < 0 ? std::string { "static_source M" } : "static_source " + std::to_string (staticSource + 1); });
}

void KickSnareHatEngine::setRate (std::string_view rateIn)
{
    rate = Constants::normalizeRate (rateIn);
    sourceSettings[static_cast<size_t> (activeSettingsSource())].rate = rate;
    updateStepIntervalMs();
    ++playbackSnapshotVersion_;
    status ([&] { return "rate " + rate; });
}

void KickSnareHatEngine::setSourceRate (int source, std::string_view rateIn)
{
    source = clampSource (source);
    sourceSettings[static_cast<size_t> (source)].rate = Constants::normalizeRate (rateIn);

    if (source == activeSettingsSource())
    {
        rate = sourceSettings[static_cast<size_t> (source)].rate;
        updateStepIntervalMs();
        ++playbackSnapshotVersion_;
    }

    status ([&] { return "source_rate " + std::to_string (source + 1) + " " + sourceSettings[static_cast<size_t> (source)].rate; });
}

void KickSnareHatEngine::setTempo (double bpm)
{
    if (std::isnan (bpm))
        bpm = 120.0;

    tempo = std::clamp (bpm, 20.0, 300.0);
    updateStepIntervalMs();
    ++playbackSnapshotVersion_;
    status ([&] { return "tempo " + std::to_string (static_cast<int> (tempo)); });
}

void KickSnareHatEngine::setSwing (int amount)
{
    swing = clampInt (amount, 0, 100);
    ++playbackSnapshotVersion_;
    status ([&] { return "swing " + std::to_string (swing); });
}

void KickSnareHatEngine::setSwingSubdivisionIndex (int subdivisionIndex)
{
    swingSubdivisionIndex = clampSwingSubdivisionIndex (subdivisionIndex);
    ++playbackSnapshotVersion_;
    status ([&] { return "swing_subdivision " + std::to_string (swingSubdivisionIndex); });
}

void KickSnareHatEngine::setVelocityHumanize (int amount)
{
    velocityHumanize = clampInt (amount, 0, 100);
    ++playbackSnapshotVersion_;
    status ([&] { return "velocity_humanize " + std::to_string (velocityHumanize); });
}

void KickSnareHatEngine::setTimingHumanize (int amount)
{
    timingHumanize = clampInt (amount, 0, 100);
    ++playbackSnapshotVersion_;
    status ([&] { return "timing_humanize " + std::to_string (timingHumanize); });
}

void KickSnareHatEngine::setSong (const Song& arrangement)
{
    song = arrangement;
    ++playbackSnapshotVersion_;
    status ([] { return std::string { "song" }; });
}

static bool validModLine (const nlohmann::json& entry, bool allowClear)
{
    if (!entry.is_array() || entry.size() != 5 || !entry[0].is_number_integer() || entry[0] < 0 || entry[0] >= Constants::sourceCount
        || !entry[1].is_number_integer() || entry[1] < 0 || entry[1] > Constants::maxChannels
        || !entry[2].is_number_integer() || !entry[3].is_boolean() || !entry[4].is_array()) return false;
    const auto lanes = MelodicRack::lanesFor (entry[1] == Constants::maxChannels);
    const auto& nodes = entry[4];
    if (allowClear && nodes.empty()) return entry[2] >= -1 && entry[2] < static_cast<int> (lanes.size()) && !entry[3].get<bool>();
    if (entry[2] < 0 || entry[2] >= lanes.size() || nodes.size() < 2 || nodes.size() > ModLine::maxNodes) return false;
    const auto lane = lanes[entry[2].get<size_t>()];
    int previous = -1;
    for (const auto& n : nodes)
    {
        if (!n.is_array() || n.size() != 3 || !n[0].is_number_integer() || n[0] <= previous || n[0] > ModLine::extent
            || !n[1].is_number_integer() || n[1] < 1 || n[1] > lane.high - lane.low + 1
            || !n[2].is_number_integer() || n[2] < -1000 || n[2] > 1000) return false;
        previous = n[0].get<int>();
    }
    return nodes.front()[0] == 0 && previous == ModLine::extent;
}

bool KickSnareHatEngine::editModLine (const nlohmann::json& entry)
{
    if (!validModLine (entry, true)) return false;
    auto& lines = sourceSettings[entry[0].get<size_t>()].lines[entry[1].get<size_t>()];
    if (entry[2] == -1) lines.clear();
    else
    {
        const auto lane = entry[2].get<size_t>();
        const auto it = std::ranges::find (lines, lane, &ModLine::lane);
        if (entry[4].empty())
        {
            if (it != lines.end()) lines.erase (it);
        }
        else
        {
            ModLine line { lane, entry[3].get<bool>(), {} };
            for (const auto& n : entry[4]) line.nodes.push_back ({ n[0].get<int>(), n[1].get<int>(), n[2].get<int>() });
            if (it == lines.end()) lines.push_back (std::move (line));
            else *it = std::move (line);
        }
    }
    ++playbackSnapshotVersion_;
    return true;
}

bool KickSnareHatEngine::editMelodicLocks (const nlohmann::json& edits)
{
    if (!edits.is_array() || edits.empty() || edits.size() > Constants::maxSteps * MelodicRack::lanes.size()
        || !std::all_of (edits.begin(), edits.end(), [] (const auto& e) { return MelodicRack::validEdit (e, true); }))
        return false;
    for (const auto& e : edits)
    {
        auto& locks = sourceSettings[e[0].get<size_t>()].melodicLocks[e[1].get<size_t>()];
        const auto lane = e[2].get<size_t>();
        locks.write (lane, e[3].get<uint8_t>());
        if (e.size() == 5) locks.setGlide (lane, e[4].get<bool>());
    }
    ++playbackSnapshotVersion_;
    return true;
}

void KickSnareHatEngine::setMelodic (MelodicSettings settings)
{
    melodic = settings;
    ++playbackSnapshotVersion_;
    status ([] { return std::string { "melodic" }; });
}

void KickSnareHatEngine::setDeviceActive (bool active)
{
    deviceActive = active;
    ++playbackSnapshotVersion_;
    status ([&] { return std::string { "device_active " } + (deviceActive ? "1" : "0"); });
}

void KickSnareHatEngine::setChannelLabel (int channel, std::string_view label)
{
    channel = clampChannel (channel);
    channels[static_cast<size_t> (channel)].label = std::string { label };
    status ([&] { return "channel_label " + std::to_string (channel + 1) + " " + channels[static_cast<size_t> (channel)].label; });
}

void KickSnareHatEngine::setChannelNote (int channel, int note)
{
    channel = clampChannel (channel);
    channels[static_cast<size_t> (channel)].note = clampInt (note, 0, 127);
    ++playbackSnapshotVersion_;
    status ([&] { return "channel_note " + std::to_string (channel + 1) + " " + std::to_string (channels[static_cast<size_t> (channel)].note); });
}

void KickSnareHatEngine::setScaleMapping (const ScaleMapping& mapping, bool replaceSounds)
{
    if (!replaceSounds && getScaleMapping() == mapping)
        return;

    for (size_t index = 0; index < channels.size(); ++index)
    {
        const auto& output = mapping[index];
        auto& channel = channels[index];
        if (replaceSounds)
            channel.sound.enabled = false;
        channel.note = output.note;
        channel.controller = output.controller && !channel.sound.enabled;
        channel.ccNumber = output.ccNumber;
        channel.ccChannel = output.ccChannel;
    }
    ++playbackSnapshotVersion_;
}

void KickSnareHatEngine::setChannelLock (int channel, int lock)
{
    channel = clampChannel (channel);
    channels[static_cast<size_t> (channel)].lock = clampInt (lock, -1, Constants::sourceCount - 1);
    recomposeGenerated();

    const auto& locked = channels[static_cast<size_t> (channel)].lock;
    status ([&] { return "channel_lock " + std::to_string (channel + 1) + " " + (locked < 0 ? "random" : std::to_string (locked + 1)); });
}

void KickSnareHatEngine::setChannelSound (int channel, int control, double value)
{
    auto& track = channels[static_cast<size_t> (clampChannel (channel))];
    if (control == TrackSound::module && track.userSample.audio)
    {
        const bool user = std::abs (value - UserSample::moduleIndex) < 0.5;
        track.userSample.active = user;
        if (user) value = track.userSample.module;
    }
    track.sound.set (control, value);
    if (track.sound.enabled)
        track.controller = false;
    ++playbackSnapshotVersion_;
}

void KickSnareHatEngine::setChannelController (int channel, bool enabled, int number, int midiChannel)
{
    auto& track = channels[static_cast<size_t> (clampChannel (channel))];
    track.sound.enabled = false;
    track.controller = enabled;
    track.ccNumber = clampInt (number, 0, 127);
    track.ccChannel = clampInt (midiChannel, 1, 16);
    ++playbackSnapshotVersion_;
}

void KickSnareHatEngine::setChannelLoopLength (int channel, int loopLength, int loopStart)
{
    channel = clampChannel (channel);
    auto& range = sourceSettings[static_cast<size_t> (activeSettingsSource())]
                    .loopRanges[static_cast<size_t> (channel)];
    range.loopStart = clampInt (loopStart, 0, stepCount - 1);
    range.loopLength = clampInt (loopLength, 1, stepCount - range.loopStart);
    auto& channelState = channels[static_cast<size_t> (channel)];
    copyLoopRange (channelState, range);
    recomposeGenerated();
    status ([&] { return "channel_loop_length " + std::to_string (channel + 1) + " " + std::to_string (channelState.loopLength) + " " + std::to_string (channelState.loopStart + 1); });
}

void KickSnareHatEngine::setChannelPlaybackMode (int channel, PlaybackMode mode)
{
    channel = clampChannel (channel);
    sourceSettings[static_cast<size_t> (activeSettingsSource())].playbackModes[static_cast<size_t> (channel)] = mode;
    channels[static_cast<size_t> (channel)].playbackMode = mode;
    ++playbackSnapshotVersion_;
    status ([&] { return "channel_playback_mode " + std::to_string (channel + 1) + " " + playbackModeToString (mode); });
}

bool KickSnareHatEngine::isSourceChannelMuted (int source, int channel) const
{
    source = clampSource (source);
    channel = clampChannel (channel);
    return sourceChannelMutes[static_cast<size_t> (source)][static_cast<size_t> (channel)];
}

Cell KickSnareHatEngine::generatedCellFromSource (int source, int channel, int step) const
{
    if (source < 0)
    {
        Cell cell = defaultCell();
        cell.source = Constants::mutedStaticSource;
        cell.sourceStep = static_cast<int8_t> (mod (step, stepCount));
        return cell;
    }

    source = clampSource (source);
    channel = clampChannel (channel);

    const int sourceStepCount = clampInt (sourceSettings[static_cast<size_t> (source)].stepCount, 1, Constants::maxSteps);
    auto range = sourceSettings[static_cast<size_t> (source)].loopRanges[static_cast<size_t> (channel)];
    clampLoopRange (range, sourceStepCount);
    const int loopStart = range.loopStart;
    const int loopLength = range.loopLength;
    const int sourceStep = loopStart + mod (step - loopStart, loopLength);

    Cell cell;

    if (isSourceChannelMuted (source, channel))
    {
        cell = defaultCell();
    }
    else
    {
        cell = cloneCell (sources[static_cast<size_t> (source)][static_cast<size_t> (channel)][static_cast<size_t> (sourceStep)]);
    }

    cell.source = static_cast<int8_t> (source);
    cell.sourceStep = static_cast<int8_t> (sourceStep);
    return cell;
}

const Cell* KickSnareHatEngine::generatedCellForSourceEdit (int source, int channel, int step) const
{
    if (channel >= channelCount || step >= generatedBufferLength())
        return nullptr;

    const auto& generatedCell = generated[static_cast<size_t> (channel)][static_cast<size_t> (step)];

    if (generationMode == GenerationMode::staticSource)
        return staticSource == source ? &generatedCell : nullptr;

    if (channels[static_cast<size_t> (channel)].lock >= 0)
        return channels[static_cast<size_t> (channel)].lock == source ? &generatedCell : nullptr;

    return generatedCell.source == source ? &generatedCell : nullptr;
}

void KickSnareHatEngine::refreshGeneratedCellsForSourceEdit (int source, int channel, int sourceStep)
{
    if (channel >= channelCount)
        return;

    source = clampSource (source);
    const int sourceStepCount = clampInt (sourceSettings[static_cast<size_t> (source)].stepCount, 1, Constants::maxSteps);
    auto range = sourceSettings[static_cast<size_t> (source)].loopRanges[static_cast<size_t> (channel)];
    clampLoopRange (range, sourceStepCount);
    const int loopStart = range.loopStart;
    const int loopLength = range.loopLength;

    if (sourceStep < loopStart || sourceStep >= loopStart + loopLength)
        return;

    const int generatedLength = generatedBufferLength();
    for (int generatedStep = 0; generatedStep < generatedLength; ++generatedStep)
    {
        if (loopStart + mod (generatedStep - loopStart, loopLength) != sourceStep)
            continue;

        if (generatedCellForSourceEdit (source, channel, generatedStep) != nullptr)
        {
            generated[static_cast<size_t> (channel)][static_cast<size_t> (generatedStep)] =
                generatedCellFromSource (source, channel, generatedStep);
        }
    }

    // Static-source playback reads sources[] directly, so any source edit must
    // republish even when the active generated window points at another source.
    markPreviewDirty (false);
}

void KickSnareHatEngine::setCell (int source,
                                  int channel,
                                  int step,
                                  bool enabled,
                                  int velocity,
                                  std::optional<int> probability,
                                  std::optional<int> cycle,
                                  std::optional<int> cycleMask,
                                  std::optional<int> roll)
{
    source = clampSource (source);
    channel = clampChannel (channel);
    step = clampStep (step);

    auto& cell = sources[static_cast<size_t> (source)][static_cast<size_t> (channel)][static_cast<size_t> (step)];
    const auto params = normalizeCellParams (probability, cycle, cycleMask, roll, cell);

    cell.enabled = enabled;
    cell.velocity = clampInt (velocity, 1, 127);
    cell.probability = params.probability;
    cell.cycle = params.cycle;
    cell.cycleMask = params.cycleMask;
    cell.roll = params.roll;

    refreshGeneratedCellsForSourceEdit (source, channel, step);
}

void KickSnareHatEngine::setCell (int source,
                                  int channel,
                                  int step,
                                  bool enabled,
                                  int velocity,
                                  std::optional<int> probability,
                                  std::optional<int> cycle,
                                  std::optional<int> legacyOffset,
                                  std::optional<bool> legacyInverted,
                                  std::optional<int> roll)
{
    const auto cycleLength = cycle.value_or (1);
    const auto cycleMask = cycleMaskFromLegacyOffset (legacyOffset.value_or (0),
                                                       cycleLength,
                                                       legacyInverted.value_or (false));
    setCell (source, channel, step, enabled, velocity, probability, cycle, cycleMask, roll);
}

void KickSnareHatEngine::setCell (int source, int channel, int step, const Cell& value)
{
    source = clampSource (source);
    channel = clampChannel (channel);
    step = clampStep (step);
    auto& cell = sources[static_cast<size_t> (source)][static_cast<size_t> (channel)][static_cast<size_t> (step)];
    const auto sourceIndex = cell.source;
    const auto sourceStep = cell.sourceStep;
    cell = cloneCell (value);
    cell.source = sourceIndex;
    cell.sourceStep = static_cast<int8_t> (sourceStep);
    refreshGeneratedCellsForSourceEdit (source, channel, step);
}

void KickSnareHatEngine::setCellEnabled (int source, int channel, int step, bool enabled)
{
    source = clampSource (source);
    channel = clampChannel (channel);
    step = clampStep (step);
    sources[static_cast<size_t> (source)][static_cast<size_t> (channel)][static_cast<size_t> (step)].enabled = enabled;
    refreshGeneratedCellsForSourceEdit (source, channel, step);
}

void KickSnareHatEngine::setCellVelocity (int source, int channel, int step, int velocity)
{
    source = clampSource (source);
    channel = clampChannel (channel);
    step = clampStep (step);
    sources[static_cast<size_t> (source)][static_cast<size_t> (channel)][static_cast<size_t> (step)].velocity =
        clampInt (velocity, 1, 127);
    refreshGeneratedCellsForSourceEdit (source, channel, step);
}

void KickSnareHatEngine::setCellProbability (int source, int channel, int step, int probability)
{
    source = clampSource (source);
    channel = clampChannel (channel);
    step = clampStep (step);
    sources[static_cast<size_t> (source)][static_cast<size_t> (channel)][static_cast<size_t> (step)].probability =
        clampInt (probability, 0, 100);
    refreshGeneratedCellsForSourceEdit (source, channel, step);
}

void KickSnareHatEngine::setCellCycle (int source, int channel, int step, int cycleIn)
{
    source = clampSource (source);
    channel = clampChannel (channel);
    step = clampStep (step);

    auto& cell = sources[static_cast<size_t> (source)][static_cast<size_t> (channel)][static_cast<size_t> (step)];
    cell.cycle = clampInt (cycleIn, 1, 64);
    cell.cycleMask = normalizeCycleMask (cell.cycleMask, cell.cycle);
    refreshGeneratedCellsForSourceEdit (source, channel, step);
}

void KickSnareHatEngine::setCellCycleMask (int source, int channel, int step, int cycleMask)
{
    source = clampSource (source);
    channel = clampChannel (channel);
    step = clampStep (step);

    auto& cell = sources[static_cast<size_t> (source)][static_cast<size_t> (channel)][static_cast<size_t> (step)];
    cell.cycleMask = normalizeCycleMask (cycleMask, cell.cycle);
    refreshGeneratedCellsForSourceEdit (source, channel, step);
}

void KickSnareHatEngine::setCellNudge (int source, int channel, int step, int nudge)
{
    source = clampSource (source);
    channel = clampChannel (channel);
    step = clampStep (step);
    sources[static_cast<size_t> (source)][static_cast<size_t> (channel)][static_cast<size_t> (step)].nudge = clampInt (nudge, -100, 100);
    refreshGeneratedCellsForSourceEdit (source, channel, step);
}

void KickSnareHatEngine::setCellCycleOffset (int source, int channel, int step, int cycleMask)
{
    setCellCycleMask (source, channel, step, cycleMask);
}

void KickSnareHatEngine::setCellRoll (int source, int channel, int step, int roll)
{
    source = clampSource (source);
    channel = clampChannel (channel);
    step = clampStep (step);
    sources[static_cast<size_t> (source)][static_cast<size_t> (channel)][static_cast<size_t> (step)].roll =
        normalizeRoll (roll);
    refreshGeneratedCellsForSourceEdit (source, channel, step);
}

void KickSnareHatEngine::setSourceChannelMute (int source, int channel, bool muted)
{
    source = clampSource (source);
    channel = clampChannel (channel);
    sourceChannelMutes[static_cast<size_t> (source)][static_cast<size_t> (channel)] = muted;
    recomposeGenerated();
    status ([&] { return "source_channel_mute " + std::to_string (source + 1) + " " + std::to_string (channel + 1) + " " + (muted ? "1" : "0"); });
}

void KickSnareHatEngine::resetSourceChannel (int source, int channel)
{
    source = clampSource (source);
    channel = clampChannel (channel);

    sourceSettings[static_cast<size_t> (source)].lines[static_cast<size_t> (channel)].clear();
    sourceChannelMutes[static_cast<size_t> (source)][static_cast<size_t> (channel)] = false;

    for (int step = 0; step < Constants::maxSteps; ++step)
        sources[static_cast<size_t> (source)][static_cast<size_t> (channel)][static_cast<size_t> (step)] = defaultCell();

    auto& range = sourceSettings[static_cast<size_t> (source)].loopRanges[static_cast<size_t> (channel)];
    range.loopStart = 0;
    range.loopLength = sourceSettings[static_cast<size_t> (source)].stepCount;
    clampLoopRange (range, sourceSettings[static_cast<size_t> (source)].stepCount);
    if (source == activeSettingsSource())
        copyLoopRange (channels[static_cast<size_t> (channel)], range);
    recomposeGenerated();
    status ([&] { return "channel_loop_length " + std::to_string (channel + 1) + " " + std::to_string (range.loopLength) + " 1"; });
    status ([&] { return "source_channel_reset " + std::to_string (source + 1) + " " + std::to_string (channel + 1); });
}

void KickSnareHatEngine::copySourcePattern (int source, int destination, int trackMask)
{
    source = clampSource (source);
    destination = clampSource (destination);

    if (source == destination)
        return;

    const auto from = static_cast<size_t> (source);
    const auto to = static_cast<size_t> (destination);
    auto& target = sourceSettings[to];
    const auto& origin = sourceSettings[from];
    if (trackMask == 0)
    {
        sources[to] = sources[from];
        target = origin;
        sourceChannelMutes[to] = sourceChannelMutes[from];
    }
    else
    {
        // Only a pristine slot inherits the clock. Preserve existing timing and shared synth automation.
        if (target == defaultSourceSettings() && std::ranges::none_of (sourceChannelMutes[to], [] (bool muted) { return muted; })
            && std::ranges::all_of (sources[to], [] (const auto& row)
                { return std::ranges::all_of (row, [] (const Cell& cell) { return cell == defaultCell(); }); }))
        {
            target.stepCount = origin.stepCount;
            target.rate = origin.rate;
            for (auto& range : target.loopRanges)
                range.loopLength = target.stepCount;
        }
        for (size_t ch = 0; ch < Constants::maxChannels; ++ch)
        {
            if ((trackMask & (1 << ch)) == 0)
                continue;
            sources[to][ch] = sources[from][ch];
            sourceChannelMutes[to][ch] = sourceChannelMutes[from][ch];
            target.lines[ch] = origin.lines[ch];
            target.playbackModes[ch] = origin.playbackModes[ch];
            target.loopRanges[ch] = origin.loopRanges[ch];
            clampLoopRange (target.loopRanges[ch], target.stepCount);
        }
    }
    if (destination == staticSource)
        applyActiveSourceSettings();

    recomposeGenerated();
    status ([&] { return "source_pattern_copy " + std::to_string (source + 1) + " " + std::to_string (destination + 1); });
}

void KickSnareHatEngine::replaceActivePattern (const SourcePattern& pattern, int steps, double bpm)
{
    const auto source = static_cast<size_t> (activeSettingsSource());
    auto& settings = sourceSettings[source];
    settings.melodicLocks = {};
    settings.lines = {};
    settings.stepCount = clampInt (steps, 1, Constants::maxSteps);
    settings.rate = "16n";
    for (int channel = 0; channel < channelCount; ++channel)
    {
        const auto track = static_cast<size_t> (channel);
        if (channels[track].controller)
        {
            clampLoopRange (settings.loopRanges[track], settings.stepCount);
            continue;
        }
        sources[source][track] = pattern[track];
        settings.loopRanges[track] = { 0, settings.stepCount };
        settings.playbackModes[track] = PlaybackMode::normal;
        sourceChannelMutes[source][track] = false;
    }
    generationMode = GenerationMode::staticSource;
    setTempo (bpm);
    applyActiveSourceSettings();
    recomposeGenerated();
}

bool KickSnareHatEngine::isSourceEmpty (int sourceIndex) const
{
    sourceIndex = clampSource (sourceIndex);

    for (int channel = 0; channel < channelCount; ++channel)
    {
        if (isSourceChannelMuted (sourceIndex, channel))
            continue;

        const int sourceStepCount = clampInt (sourceSettings[static_cast<size_t> (sourceIndex)].stepCount, 1, Constants::maxSteps);
        auto range = sourceSettings[static_cast<size_t> (sourceIndex)].loopRanges[static_cast<size_t> (channel)];
        clampLoopRange (range, sourceStepCount);
        const int loopStart = range.loopStart;
        const int loopLength = range.loopLength;

        for (int step = loopStart; step < loopStart + loopLength; ++step)
        {
            if (sources[static_cast<size_t> (sourceIndex)][static_cast<size_t> (channel)][static_cast<size_t> (step)].enabled)
                return false;
        }
    }

    return true;
}

KickSnareHatEngine::ActiveSourceList KickSnareHatEngine::activeSourceIndices() const
{
    ++activeSourceIndicesCallCount;

    ActiveSourceList indices;

    for (int source = 0; source < Constants::sourceCount; ++source)
    {
        if (! isSourceEmpty (source))
            indices.add (source);
    }

    return indices;
}

int KickSnareHatEngine::pickRandomSource (const ActiveSourceList* active)
{
    ActiveSourceList computedActiveSources;
    const ActiveSourceList& activeSources = active != nullptr ? *active : (computedActiveSources = activeSourceIndices());

    if (activeSources.empty())
        return 0;

    const auto pick = clampInt (static_cast<int> (std::floor (nextRandom() * static_cast<double> (activeSources.size()))),
                              0,
                              static_cast<int> (activeSources.size()) - 1);
    return activeSources[static_cast<size_t> (pick)];
}

void KickSnareHatEngine::generateWindow (int startStep, int length, bool forceEmit)
{
    const int generatedLength = generatedBufferLength();
    startStep = clampInt (startStep, 0, generatedLength - 1);
    length = clampInt (length, 1, generatedLength);

    ActiveSourceList activeSources;
    int stackSource = -1;

    if (generationMode == GenerationMode::perChannel)
        activeSources = activeSourceIndices();
    else if (generationMode == GenerationMode::stack)
    {
        activeSources = activeSourceIndices();
        stackSource = pickRandomSource (&activeSources);
    }

    for (int offset = 0; offset < length; ++offset)
    {
        const int step = mod (startStep + offset, generatedLength);

        for (int channel = 0; channel < channelCount; ++channel)
        {
            int source = 0;

            if (generationMode == GenerationMode::staticSource)
            {
                source = staticSource;
            }
            else if (channels[static_cast<size_t> (channel)].lock >= 0)
            {
                source = channels[static_cast<size_t> (channel)].lock;
            }
            else if (generationMode == GenerationMode::perChannel)
            {
                source = pickRandomSource (&activeSources);
            }
            else
            {
                source = stackSource;
            }

            generated[static_cast<size_t> (channel)][static_cast<size_t> (step)] =
                generatedCellFromSource (source, channel, step);
        }
    }

    ++generationVersion_;
    markPreviewDirty (forceEmit);
}

void KickSnareHatEngine::recomposeGenerated()
{
    const int generatedLength = generatedBufferLength();

    ActiveSourceList activeSources;
    int initialStackSource = -1;
    bool sourcesChanged = false;

    if (generationMode != GenerationMode::staticSource)
        activeSources = activeSourceIndices();

    for (int step = 0; step < generatedLength; ++step)
    {
        for (int channel = 0; channel < channelCount; ++channel)
        {
            int source = 0;

            if (generationMode == GenerationMode::staticSource)
            {
                source = staticSource;
            }
            else if (channels[static_cast<size_t> (channel)].lock >= 0)
            {
                source = channels[static_cast<size_t> (channel)].lock;
            }
            else
            {
                const int existing = generated[static_cast<size_t> (channel)][static_cast<size_t> (step)].source;

                if (existing >= 0 && existing < Constants::sourceCount)
                {
                    source = existing;
                }
                else if (generationMode == GenerationMode::perChannel)
                {
                    source = pickRandomSource (&activeSources);
                }
                else
                {
                    if (initialStackSource < 0)
                        initialStackSource = pickRandomSource (&activeSources);

                    source = initialStackSource;
                }
            }

            auto& cell = generated[static_cast<size_t> (channel)][static_cast<size_t> (step)];
            sourcesChanged = sourcesChanged || cell.source != source;
            cell = generatedCellFromSource (source, channel, step);
        }
    }

    if (sourcesChanged)
        ++generationVersion_;

    markPreviewDirty (true);
}

bool KickSnareHatEngine::adoptGeneratedSources (const GeneratedSourcesFrame& frame)
{
    if (frame.basisVersion != generationVersion_ || generationMode == GenerationMode::staticSource)
        return false;

    bool changed = false;

    for (int channel = 0; channel < channelCount; ++channel)
    {
        for (int step = 0; step < generatedStepCount; ++step)
        {
            const int source = frame.sources[static_cast<size_t> (channel)][static_cast<size_t> (step)];
            auto& cell = generated[static_cast<size_t> (channel)][static_cast<size_t> (step)];

            if (cell.source == source)
                continue;

            cell = generatedCellFromSource (source, channel, step);
            changed = true;
        }
    }

    return changed;
}

void KickSnareHatEngine::markPreviewDirty (bool forceEmit)
{
    previewDirty = true;
    ++playbackSnapshotVersion_;

    if (forceEmit)
        flushPreview();
}

void KickSnareHatEngine::flushPreview()
{
    if (! previewDirty)
        return;

    previewDirty = false;

    if (callbacks.emitPreview)
        callbacks.emitPreview (snapshot());

    if (callbacks.changed)
        callbacks.changed();
}

void KickSnareHatEngine::resetPlayback (bool emitStatus)
{
    currentStep = 0;
    playingStepOneBased = 0;
    generateWindow (0, generatedBufferLength(), true);

    if (emitStatus)
        status ([] { return std::string { "reset" }; });
}

void KickSnareHatEngine::reset()
{
    resetPlayback (true);
}

std::optional<MidiNoteEvent> KickSnareHatEngine::auditionChannel (int channel)
{
    if (! deviceActive)
        return std::nullopt;

    channel = clampInt (channel, 0, channelCount - 1);
    if (channels[static_cast<size_t> (channel)].controller)
        return std::nullopt;

    const MidiNoteEvent note {
        channels[static_cast<size_t> (channel)].note,
        CellDefaults::velocity,
        Constants::defaultMidiChannel,
        Constants::defaultNoteDurationMs,
        0.0,
        0.0,
        channel
    };

    if (callbacks.emitNote)
        callbacks.emitNote (note);

    return note;
}

nlohmann::json KickSnareHatEngine::snapshot() const
{
    nlohmann::json channelsOut = nlohmann::json::array();
    nlohmann::json generatedOut = nlohmann::json::array();
    nlohmann::json sourceSettingsOut = nlohmann::json::array();

    for (int source = 0; source < Constants::sourceCount; ++source)
    {
        const auto& settings = sourceSettings[static_cast<size_t> (source)];
        nlohmann::json loopRanges = nlohmann::json::array();
        for (const auto& range : settings.loopRanges)
            loopRanges.push_back ({ range.loopStart, range.loopLength });

        sourceSettingsOut.push_back ({
            { "stepCount", settings.stepCount },
            { "rate", settings.rate },
            { "loopRanges", loopRanges },
            { "playbackModes", playbackModesToJson (settings) }
        });
    }

    for (int channel = 0; channel < channelCount; ++channel)
    {
        channelsOut.push_back ({
            { "label", channels[static_cast<size_t> (channel)].label },
            { "note", channels[static_cast<size_t> (channel)].note },
            { "lock", channels[static_cast<size_t> (channel)].lock },
            { "loopStart", channels[static_cast<size_t> (channel)].loopStart },
            { "loopLength", channels[static_cast<size_t> (channel)].loopLength },
            { "playbackMode", playbackModeToString (channels[static_cast<size_t> (channel)].playbackMode) }
        });

        nlohmann::json track = nlohmann::json::array();

        const int length = generationMode == GenerationMode::staticSource ? stepCount : generatedStepCount;
        for (int step = 0; step < length; ++step)
            track.push_back (cellToJson (generated[static_cast<size_t> (channel)][static_cast<size_t> (step)], true));

        generatedOut.push_back (track);
    }

    return {
        { "stepCount", stepCount },
        { "generatedStepCount", generatedStepCount },
        { "channelCount", channelCount },
        { "refreshSteps", refreshSteps },
        { "generationMode", std::string { generationModeToString (generationMode) } },
        { "staticSource", staticSource },
        { "rate", rate },
        { "tempo", tempo },
        { "swing", swing },
        { "swingSubdivisionIndex", swingSubdivisionIndex },
        { "velocityHumanize", velocityHumanize },
        { "timingHumanize", timingHumanize },
        { "currentStep", currentStep + 1 },
        { "channels", channelsOut },
        { "sourceSettings", sourceSettingsOut },
        { "sourceChannelMutes", sourceChannelMutes },
        { "generated", generatedOut }
    };
}

DocumentState KickSnareHatEngine::documentState() const
{
    DocumentState document;
    fillDocumentState (document);
    return document;
}

void KickSnareHatEngine::fillDocumentState (DocumentState& document) const
{
    fillDocumentSettings (document.settings);
    document.sources = sources;
}

void KickSnareHatEngine::fillDocumentSettings (DocumentSettings& settings) const
{
    settings.stepCount = stepCount;
    settings.generatedStepCount = generatedStepCount;
    settings.channelCount = channelCount;
    settings.refreshSteps = refreshSteps;
    settings.generationMode = generationMode;
    settings.staticSource = staticSource;
    settings.rate = rate;
    settings.tempo = tempo;
    settings.swing = swing;
    settings.swingSubdivisionIndex = swingSubdivisionIndex;
    settings.velocityHumanize = velocityHumanize;
    settings.timingHumanize = timingHumanize;
    settings.song = song;
    settings.melodic = melodic;
    settings.deviceActive = deviceActive;
    settings.channels = channels;
    settings.sourceSettings = sourceSettings;
    settings.sourceChannelMutes = sourceChannelMutes;
}

nlohmann::json KickSnareHatEngine::serializeForPersistence() const
{
    // Hosts can save or restore state on a thread with a small stack.
    DocumentSettings settings;
    fillDocumentSettings (settings);
    return documentToJson (settings, sources);
}

nlohmann::json KickSnareHatEngine::documentToJson (const DocumentState& document)
{
    return documentToJson (document.settings, document.sources);
}

nlohmann::json KickSnareHatEngine::documentToJson (const DocumentSettings& settingsIn,
                                                const std::array<SourcePattern, Constants::sourceCount>& patterns)
{
    nlohmann::json cells = nlohmann::json::array();
    nlohmann::json nudges = nlohmann::json::array();
    nlohmann::json spans = nlohmann::json::array();
    nlohmann::json splitGates = nlohmann::json::array();
    nlohmann::json ccValues = nlohmann::json::array();
    nlohmann::json noteGlides = nlohmann::json::array();
    nlohmann::json ccGlides = nlohmann::json::array();
    nlohmann::json splitCcValues = nlohmann::json::array();
    bool hasModGlides = false;
    // Earlier v1 readers reject unfamiliar lane indices and longer fine rows.
    // Keep their original arrays readable and add optional data alongside them.
    constexpr size_t v1SoundLanes = 11, v1MelodicLanes = 17;
    auto soundLocks = nlohmann::json::array();
    auto extraSoundLocks = nlohmann::json::array();
    auto resonanceTenths = nlohmann::json::array();
    auto soundTracks = nlohmann::json::array();
    auto soundFine = nlohmann::json::array();
    nlohmann::json ccTracks = nlohmann::json::array();
    nlohmann::json channelsOut = nlohmann::json::array();
    nlohmann::json sourceSettingsOut = nlohmann::json::array();
    nlohmann::json mutes = nlohmann::json::array();

    // Hidden channels and steps beyond the current lengths are part of the document too.
    for (int source = 0; source < Constants::sourceCount; ++source)
    {
        for (int channel = 0; channel < Constants::maxChannels; ++channel)
        {
            for (int step = 0; step < Constants::maxSteps; ++step)
            {
                const auto& cell = patterns[static_cast<size_t> (source)][static_cast<size_t> (channel)][static_cast<size_t> (step)];

                for (size_t i = 0; i < cell.soundLocks.size(); ++i)
                    if (cell.soundLocks[i] != 0)
                    {
                        auto& locks = i < v1SoundLanes ? soundLocks : extraSoundLocks;
                        locks.push_back ({ source, channel, step, i, cell.soundLocks[i] });
                        if (cell.soundLocks.glides (i))
                        {
                            hasModGlides = true;
                            locks.back().push_back (true);
                        }
                    }

                // Keep the existing v1 cell tracks unambiguous with the historical
                // ten-field cycle-offset layout. Nudge is an optional sparse extension.
                if (cell.nudge != 0)
                    nudges.push_back ({ source, channel, step, cell.nudge });
                if (cell.span != CellDefaults::span)
                    spans.push_back ({ source, channel, step, cell.span });
                if (cell.ccValue >= 0)
                    ccValues.push_back ({ source, channel, step, cell.ccValue });
                if (cell.noteGlide) noteGlides.push_back ({ source, channel, step });
                if (cell.ccGlide != 0)
                    ccGlides.push_back ({ source, channel, step, cell.ccGlide });
                for (int split = 0; split < Constants::maxRoll; ++split)
                {
                    const auto part = static_cast<size_t> (split);
                    const auto& gate = cell.splitGates[part];
                    const auto velocity = cell.splitVelocities[part];
                    if (cell.splitCcValues[part] != 0)
                        splitCcValues.push_back ({ source, channel, step, split, cell.splitControllerValue (split) });
                    if (gate != SplitGate {} || velocity != 0)
                        splitGates.push_back ({ source, channel, step, split, gate.probability(), gate.cycle(), gate.cycleMask(), velocity });
                }

                if (! cell.enabled
                    && cell.velocity == 100
                    && cell.probability == 100
                    && cell.cycle == 1
                    && cell.cycleMask == 1
                    && cell.roll == 1)
                {
                    continue;
                }

                cells.push_back (nlohmann::json::array ({
                    source,
                    channel,
                    step,
                    cell.enabled ? 1 : 0,
                    cell.velocity,
                    cell.probability,
                    cell.cycle,
                    cell.cycleMask,
                    cell.roll
                }));
            }
        }
    }

    for (int channel = 0; channel < Constants::maxChannels; ++channel)
    {
        const auto& channelState = settingsIn.channels[static_cast<size_t> (channel)];
        const auto& sound = channelState.sound;
        if (sound != TrackSound {})
        {
            auto entry = nlohmann::json::array ({ channel, sound.enabled ? 1 : 0, sound.selected,
                                                  sound.room, sound.echo, sound.sync, sound.level, sound.balance });
            for (const auto& patch : sound.patches)
            {
                entry.push_back (patch.sampleIndex);
                entry.push_back (patch.tone);
                entry.push_back (patch.saturation);
            }
            const bool tuned = std::ranges::any_of (sound.patches, [] (const auto& patch) { return patch.cents != 0; });
            const bool envelope = tuned || sound.filterTimeIndex != 2 || sound.feedbackMode != 2 || std::any_of (sound.patches.begin(), sound.patches.end(), [] (const auto& patch) { return patch.filterEnvelope != 0; });
            const bool extended = envelope || sound.slope != 0 || sound.resonanceTenths != 0;
            const bool shaped = extended || sound.filterMode != 0 || std::any_of (sound.patches.begin(), sound.patches.end(), [] (const auto& patch)
            {
                return patch.semitones != 0 || patch.decayAmount != 100;
            });
            if (shaped || sound.driveMode != 0 || sound.reverbMode != 0)
            {
                entry.push_back (sound.driveMode);
                entry.push_back (sound.reverbMode);
            }
            if (shaped)
                for (const auto& patch : sound.patches)
                {
                    entry.push_back (patch.semitones);
                    entry.push_back (patch.decayAmount);
                }
            if (extended || sound.filterMode != 0)
            {
                entry.push_back (0); // Reserved legacy delay feedback field.
                entry.push_back (sound.filterMode);
                if (extended)
                {
                    entry.push_back (sound.slope);
                    // Keep the v1 preset index. Exact resonance is stored separately.
                    entry.push_back ((sound.resonanceTenths + 125) / 250);
                    if (envelope)
                        for (const auto& patch : sound.patches) entry.push_back (patch.filterEnvelope);
                }
            }
            if (tuned || sound.filterTimeIndex != 2 || sound.feedbackMode != 2) entry.push_back (sound.feedbackMode);
            if (tuned || sound.filterTimeIndex != 2) entry.push_back (sound.filterTimeIndex);
            if (tuned)
                for (const auto& patch : sound.patches) entry.push_back (patch.cents);
            soundTracks.push_back (std::move (entry));
            if (sound.resonanceTenths % 250 != 0)
                resonanceTenths.push_back ({ channel, sound.resonanceTenths });
            if (sound.fine != TrackSound::Fine {})
                soundFine.push_back ({ channel, sound.fine });
        }
        if (channelState.controller || channelState.ccNumber != 1
            || channelState.ccChannel != Constants::defaultMidiChannel)
            // Keep the retired track Glide field at zero for existing v1 readers.
            ccTracks.push_back ({ channel, channelState.controller ? 1 : 0, channelState.ccNumber, channelState.ccChannel, 0 });
        channelsOut.push_back (nlohmann::json::array ({
            channelState.label,
            channelState.note,
            channelState.lock,
            channelState.loopLength,
            playbackModeToString (channelState.playbackMode),
            channelState.loopStart
        }));
    }

    for (int source = 0; source < Constants::sourceCount; ++source)
    {
        const auto& settings = settingsIn.sourceSettings[static_cast<size_t> (source)];
        nlohmann::json loopRanges = nlohmann::json::array();
        for (const auto& range : settings.loopRanges)
            loopRanges.push_back ({ range.loopStart, range.loopLength });

        sourceSettingsOut.push_back (nlohmann::json::array ({
            settings.stepCount,
            settings.rate,
            loopRanges,
            playbackModesToJson (settings)
        }));
    }

    for (int source = 0; source < Constants::sourceCount; ++source)
    {
        nlohmann::json track = nlohmann::json::array();

        for (int channel = 0; channel < Constants::maxChannels; ++channel)
            track.push_back (settingsIn.sourceChannelMutes[static_cast<size_t> (source)][static_cast<size_t> (channel)] ? 1 : 0);

        mutes.push_back (track);
    }

    nlohmann::json state {
        { "v", 1 },
        { "stepCount", settingsIn.stepCount },
        { "generatedStepCount", settingsIn.generatedStepCount },
        { "channelCount", settingsIn.channelCount },
        { "refreshSteps", settingsIn.refreshSteps },
        { "generationMode", std::string { generationModeToString (settingsIn.generationMode) } },
        { "staticSource", settingsIn.staticSource },
        { "rate", settingsIn.rate },
        { "tempo", settingsIn.tempo },
        { "swing", settingsIn.swing },
        { "swingSubdivisionIndex", settingsIn.swingSubdivisionIndex },
        { "velocityHumanize", settingsIn.velocityHumanize },
        { "timingHumanize", settingsIn.timingHumanize },
        { "deviceActive", settingsIn.deviceActive ? 1 : 0 },
        { "channels", channelsOut },
        { "sourceSettings", sourceSettingsOut },
        { "sourceChannelMutes", mutes },
        { "cells", cells },
        { "cellNudges", nudges }
    };
    if (! spans.empty())
        state["cellSpans"] = std::move (spans);
    if (! splitGates.empty())
        state["splitGates"] = std::move (splitGates);
    if (settingsIn.song.count > 0)
        state["song"] = settingsIn.song.json();
    auto motion = nlohmann::json::array();
    auto extraMotion = nlohmann::json::array();
    for (size_t src = 0; src < settingsIn.sourceSettings.size(); ++src)
    {
        const auto& lists = settingsIn.sourceSettings[src].lines;
        for (size_t ch = 0; ch < lists.size(); ++ch)
            for (const auto& line : lists[ch])
            {
                auto nodes = nlohmann::json::array();
                for (const auto& n : line.nodes) nodes.push_back ({ n.x, n.code, n.bend });
                state["modLines"].push_back ({ src, ch, line.lane, line.active, std::move (nodes) });
            }
        const auto& steps = settingsIn.sourceSettings[src].melodicLocks;
        for (size_t step = 0; step < steps.size(); ++step)
            for (size_t lane = 0; lane < steps[step].size(); ++lane)
                if (steps[step][lane])
                {
                    auto& entries = lane < v1MelodicLanes ? motion : extraMotion;
                    entries.push_back ({ src, step, lane, steps[step][lane] });
                    if (steps[step].glides (lane))
                    {
                        hasModGlides = true;
                        entries.back().push_back (true);
                    }
                }
    }
    if (hasModGlides) state["modGlideInto"] = true;
    if (!motion.empty()) state["melodicLocks"] = std::move (motion);
    if (!extraMotion.empty()) state["extraMelodicLocks"] = std::move (extraMotion);
    if (!resonanceTenths.empty()) state["resonanceTenths"] = std::move (resonanceTenths);
    if (settingsIn.melodic != MelodicSettings {})
        state["melodic"] = settingsIn.melodic.json();
    for (size_t i = 0; i < settingsIn.channels.size(); ++i)
    {
        const auto& sample = settingsIn.channels[i].userSample;
        if (sample.audio)
        {
            // Keep the six-field v:1 audio record readable by earlier builds.
            state["userSamples"].push_back ({ i, sample.module, sample.slot, sample.name,
                                             static_cast<int> (sample.audio->sampleRate), sample.audio->pcm });
            if (sample.active.has_value()) state["userSampleModes"][i] = *sample.active;
        }
    }
    if (!soundFine.empty()) state["soundFine"] = std::move (soundFine);
    if (!soundTracks.empty())
        state["soundRows"] = std::move (soundTracks);
    if (! ccTracks.empty())
        state["ccRows"] = std::move (ccTracks);
    if (!soundLocks.empty()) state["soundLocks"] = std::move (soundLocks);
    if (!extraSoundLocks.empty()) state["extraSoundLocks"] = std::move (extraSoundLocks);
    if (! ccValues.empty())
        state["ccValues"] = std::move (ccValues);
    if (!noteGlides.empty()) state["noteGlides"] = std::move (noteGlides);
    if (! ccGlides.empty())
        state["ccGlides"] = std::move (ccGlides);
    if (! splitCcValues.empty())
        state["splitCcValues"] = std::move (splitCcValues);
    return state;
}

bool KickSnareHatEngine::isValidPersistenceState (const nlohmann::json& state)
{
    if (! persistenceJsonLooksValid (state) || (state.contains ("song") && !Song::parse (state["song"]))
        || (state.contains ("melodic") && !MelodicSettings::parse (state["melodic"])))
        return false;

    if (const auto it = state.find ("userSamples"); it != state.end())
    {
        if (!it->is_array() || it->size() > Constants::maxChannels) return false;
        std::array<bool, Constants::maxChannels> seen {};
        for (const auto& item : *it)
        {
            if (!item.is_array() || item.size() != 6
                || !item[0].is_number_integer() || item[0] < 0 || item[0] >= Constants::maxChannels
                || !item[1].is_number_integer() || item[1] < 0 || item[1] >= 4
                || !item[2].is_number_integer() || item[2] < 0 || item[2] >= TrackSound::sampleCount (item[1].get<int>())
                || !item[3].is_string() || item[3].get_ref<const std::string&>().size() > 512
                || !item[4].is_number_integer() || item[4] < 8000 || item[4] > 192000
                || !item[5].is_string() || item[5].get_ref<const std::string&>().size() > UserSample::maxFrames * 8 / 3
                || std::exchange (seen[item[0].get<size_t>()], true)) return false;
        }
    }

    if (const auto modes = state.find ("userSampleModes"); modes != state.end())
    {
        if (!modes->is_array() || modes->size() > Constants::maxChannels) return false;
        for (const auto& mode : *modes)
            if (!mode.is_null() && !mode.is_boolean()) return false;
    }

    const auto keyIs = [&state] (const char* key, bool (nlohmann::json::*predicate)() const noexcept)
    {
        const auto it = state.find (key);
        return it != state.end() && ((*it).*predicate)();
    };
    const auto optionalKeyIs = [&state] (const char* key, bool (nlohmann::json::*predicate)() const noexcept)
    {
        const auto it = state.find (key);
        return it == state.end() || ((*it).*predicate)();
    };
    const auto allNumbers = [] (const nlohmann::json& values)
    {
        return values.is_array()
               && std::all_of (values.begin(), values.end(), [] (const nlohmann::json& value) { return value.is_number(); });
    };

    for (const auto* key : { "stepCount", "channelCount", "refreshSteps", "staticSource", "swing", "velocityHumanize", "timingHumanize" })
    {
        if (! keyIs (key, &nlohmann::json::is_number))
            return false;
    }

    if (! keyIs ("rate", &nlohmann::json::is_string)
        || ! keyIs ("channels", &nlohmann::json::is_array)
        || ! keyIs ("sourceChannelMutes", &nlohmann::json::is_array)
        || ! keyIs ("cells", &nlohmann::json::is_array)
        || ! optionalKeyIs ("tempo", &nlohmann::json::is_number)
        || ! optionalKeyIs ("generatedStepCount", &nlohmann::json::is_number_integer)
        || ! optionalKeyIs ("swingSubdivisionIndex", &nlohmann::json::is_number)
        || ! optionalKeyIs ("sourceSettings", &nlohmann::json::is_array))
        return false;

    if (! keyIs ("deviceActive", &nlohmann::json::is_boolean) && ! keyIs ("deviceActive", &nlohmann::json::is_number))
        return false;

    for (const auto& track : state.at ("channels"))
    {
        if (! track.is_array() || track.size() < 4
            || ! track[0].is_string() || ! track[1].is_number() || ! track[2].is_number() || ! track[3].is_number()
            || (track.size() > 4 && ! track[4].is_string())
            || (track.size() > 5 && ! track[5].is_number()))
            return false;
    }

    for (const auto& track : state.at ("sourceChannelMutes"))
    {
        if (! allNumbers (track))
            return false;
    }

    for (const auto& entry : state.at ("cells"))
    {
        if (entry.is_array() && entry.size() >= 7 && ! allNumbers (entry))
            return false;
    }

    for (const auto& [key, fields] : { std::pair { "cellNudges", 4u }, { "cellSpans", 4u }, { "ccValues", 4u }, { "ccGlides", 4u }, { "ccRows", 5u }, { "soundRows", 20u }, { "splitCcValues", 5u } })
    {
        const auto entries = state.find (key);
        if (entries == state.end())
            continue;
        if (! entries->is_array())
            return false;
        for (const auto& entry : *entries)
            if (! entry.is_array() || (entry.size() != fields && !(std::string_view (key) == "soundRows" && (entry.size() == 22 || entry.size() == 30 || entry.size() == 31 || entry.size() == 32 || entry.size() == 34 || entry.size() == 38 || entry.size() == 39 || entry.size() == 40 || entry.size() == 44)))
                || (entry.size() == 44 && std::any_of (entry.begin() + 40, entry.end(), [] (const auto& v) { return v < -100 || v > 100; }))
                || (entry.size() >= 40 && (entry[39] < 0 || entry[39] > 4))
                || (entry.size() >= 39 && (entry[38] < 0 || entry[38] > 3))
                || (entry.size() >= 38 && std::any_of (entry.begin() + 34, entry.begin() + 38, [] (const auto& v) { return v < -100 || v > 100; }))
                || (entry.size() >= 34 && (entry[32] < 0 || entry[32] > 3 || entry[33] < 0 || entry[33] > 4))
                || (entry.size() >= 32 && (entry[31] < 0 || entry[31] > TrackSound::lastFilter))
                || ! std::all_of (entry.begin(), entry.end(), [] (const auto& value) { return value.is_number_integer(); }))
                return false;
    }

    if (const auto slides = state.find ("noteGlides"); slides != state.end())
    {
        if (!slides->is_array() || slides->size() > Constants::sourceCount * Constants::maxChannels * Constants::maxSteps) return false;
        for (const auto& e : *slides)
            if (!e.is_array() || e.size() != 3 || !std::ranges::all_of (e, [] (const auto& v) { return v.is_number_integer() && v >= 0; })
                || e[0] >= Constants::sourceCount || e[1] >= Constants::maxChannels || e[2] >= Constants::maxSteps) return false;
    }

    if (const auto exact = state.find ("resonanceTenths"); exact != state.end())
    {
        if (!exact->is_array() || exact->size() > Constants::maxChannels) return false;
        for (const auto& row : *exact)
            if (!row.is_array() || row.size() != 2 || !row[0].is_number_integer() || row[0] < 0 || row[0] >= Constants::maxChannels
                || !row[1].is_number_integer() || row[1] < 0 || row[1] > 1000) return false;
    }

    if (const auto fine = state.find ("soundFine"); fine != state.end())
    {
        if (!fine->is_array() || fine->size() > Constants::maxChannels) return false;
        for (const auto& row : *fine)
            if (!row.is_array() || (row.size() != 2 && row.size() != 3) || !row[0].is_number_integer() || row[0] < 0 || row[0] >= Constants::maxChannels
                || (row.size() == 3 && (!row[2].is_number_integer() || row[2] < 0 || row[2] > 1000))
                || !row[1].is_array() || row[1].size() != TrackSound::Fine {}.size()
                || !std::ranges::all_of (row[1], [] (const auto& v) { return v.is_number_integer() && v >= -5 && v <= 5; })) return false;
    }

    if (const auto entries = state.find ("modLines"); entries != state.end())
    {
        constexpr size_t lanes = SoundLocks {}.size();
        std::array<bool, Constants::sourceCount * (Constants::maxChannels + 1) * lanes> seen {};
        if (!entries->is_array() || entries->size() > seen.size()) return false;
        for (const auto& entry : *entries)
        {
            if (!validModLine (entry, false)) return false;
            const auto key = (entry[0].get<size_t>() * (Constants::maxChannels + 1) + entry[1].get<size_t>()) * lanes + entry[2].get<size_t>();
            if (std::exchange (seen[key], true)) return false;
        }
    }
    if (state.contains ("modGlideInto") && !state["modGlideInto"].is_boolean()) return false;
    for (const auto* key : { "melodicLocks", "extraMelodicLocks" })
        if (const auto entries = state.find (key); entries != state.end())
        {
            const bool old = state.contains ("melodic") && !MelodicPatch::modern (state["melodic"]["patch"].size());
            if (!entries->is_array() || !std::all_of (entries->begin(), entries->end(),
                    [old] (const auto& e) { return MelodicRack::validEdit (e, false, old); }))
                return false;
        }
    for (const auto* key : { "soundLocks", "extraSoundLocks" })
        if (const auto entries = state.find (key); entries != state.end())
        {
            if (!entries->is_array()) return false;
            for (const auto& e : *entries)
            {
                if (!e.is_array() || (e.size() != 5 && e.size() != 6) || (e.size() == 6 && !e[5].is_boolean())
                    || !std::all_of (e.begin(), e.begin() + 5, [] (const auto& v) { return v.is_number_integer(); })
                    || e[0] < 0 || e[0] >= Constants::sourceCount || e[1] < 0 || e[1] >= Constants::maxChannels
                    || e[2] < 0 || e[2] >= Constants::maxSteps || e[3] < 0 || e[3] >= TrackSound::lanes.size())
                    return false;
                const auto& lane = TrackSound::lanes[e[3].get<size_t>()];
                if (e[4] < 1 || e[4] > lane.high - lane.low + 1) return false;
            }
        }

    if (const auto entries = state.find ("splitGates"); entries != state.end())
    {
        if (!entries->is_array())
            return false;
        for (const auto& entry : *entries)
            if (!entry.is_array() || (entry.size() != 7 && entry.size() != 8)
                || !std::all_of (entry.begin(), entry.end(), [] (const auto& value) { return value.is_number_integer(); }))
                return false;
    }

    if (state.contains ("sourceSettings"))
    {
        const auto validRanges = [&allNumbers] (const nlohmann::json& ranges)
        {
            return ranges.is_array()
                   && std::all_of (ranges.begin(), ranges.end(), [&allNumbers] (const nlohmann::json& range)
                                   { return ! range.is_array() || allNumbers (range); });
        };
        const auto validModes = [] (const nlohmann::json& modes)
        {
            return modes.is_array() && modes.size() <= Constants::maxChannels
                && std::all_of (modes.begin(), modes.end(), [] (const auto& mode) { return mode.is_string(); });
        };

        for (const auto& track : state.at ("sourceSettings"))
        {
            if (track.is_array())
            {
                if ((! track.empty() && ! track[0].is_number())
                    || (track.size() > 1 && ! track[1].is_string())
                    || (track.size() > 2 && track[2].is_array() && ! validRanges (track[2]))
                    || (track.size() > 3 && ! validModes (track[3])))
                    return false;
            }
            else if (track.is_object())
            {
                if ((track.contains ("stepCount") && ! track.at ("stepCount").is_number())
                    || (track.contains ("rate") && ! track.at ("rate").is_string())
                    || (track.contains ("loopRanges") && track.at ("loopRanges").is_array() && ! validRanges (track.at ("loopRanges")))
                    || (track.contains ("playbackModes") && ! validModes (track.at ("playbackModes"))))
                    return false;
            }
        }
    }

    return true;
}

bool KickSnareHatEngine::deserializeForPersistence (const nlohmann::json& state, bool keepGeneratedSources)
{
    if (! isValidPersistenceState (state))
        return false;

    std::array<UserSample, Constants::maxChannels> restoredSamples;
    if (const auto entries = state.find ("userSamples"); entries != state.end())
        for (const auto& entry : *entries)
        {
            const auto i = entry[0].get<size_t>();
            const auto& previous = channels[i].userSample.audio;
            const auto& pcm = entry[5].get_ref<const std::string&>();
            const int rateIn = entry[4].get<int>();
            auto audio = previous && static_cast<int> (previous->sampleRate) == rateIn && previous->pcm == pcm
                ? previous : UserSample::decode (rateIn, pcm);
            if (!audio) return false;
            std::optional<bool> active;
            if (const auto modes = state.find ("userSampleModes"); modes != state.end() && i < modes->size() && (*modes)[i].is_boolean())
                active = (*modes)[i].get<bool>();
            restoredSamples[i] = { entry[1].get<int>(), entry[2].get<int>(), entry[3].get<std::string>(), std::move (audio), active };
        }

    stepCount = clampInt (state["stepCount"].get<int>(), 1, Constants::maxSteps);
    const auto& channelsIn = state["channels"];
    constexpr int originalTrackCapacity = 8;
    const int savedTrackCount = state["channelCount"].get<int>();
    const bool expandOriginalTracks = savedTrackCount == originalTrackCapacity && channelsIn.size() == originalTrackCapacity;
    channelCount = expandOriginalTracks ? Constants::maxChannels : clampInt (savedTrackCount, 1, Constants::maxChannels);
    const int previousGeneratedStepCount = generatedStepCount;
    generatedStepCount = clampInt (state.value ("generatedStepCount", stepCount), 1, Constants::maxSteps);
    refreshSteps = clampInt (state["refreshSteps"].get<int>(), 1, generatedStepCount);
    generationMode = generationModeFromJson (state, GenerationMode::stack);
    staticSource = clampInt (state["staticSource"].get<int>(), Constants::mutedStaticSource, Constants::sourceCount - 1);
    rate = Constants::normalizeRate (state["rate"].get<std::string>());
    tempo = std::clamp (state.value ("tempo", tempo), 20.0, 300.0);
    swing = clampInt (state["swing"].get<int>(), 0, 100);
    // Older projects without a stored target used 2x.
    swingSubdivisionIndex = clampSwingSubdivisionIndex (state.value ("swingSubdivisionIndex", Constants::defaultSwingSubdivisionIndex));
    velocityHumanize = clampInt (state["velocityHumanize"].get<int>(), 0, 100);
    timingHumanize = clampInt (state["timingHumanize"].get<int>(), 0, 100);

    song = state.contains ("song") ? *Song::parse (state["song"]) : Song {};
    melodic = state.contains ("melodic") ? *MelodicSettings::parse (state["melodic"]) : MelodicSettings {};
    if (state["deviceActive"].is_boolean())
        deviceActive = state["deviceActive"].get<bool>();
    else
        deviceActive = state["deviceActive"].get<int>() != 0;

    updateStepIntervalMs();

    for (auto& settings : sourceSettings)
    {
        settings = defaultSourceSettings();
        settings.stepCount = stepCount;
        settings.rate = rate;
    }

    std::array<bool, Constants::sourceCount> hasSourceModes {};
    if (state.contains ("sourceSettings") && state["sourceSettings"].is_array())
    {
        const auto& settingsIn = state["sourceSettings"];

        for (int source = 0; source < Constants::sourceCount; ++source)
        {
            if (source >= static_cast<int> (settingsIn.size()))
                continue;

            const auto& track = settingsIn[static_cast<size_t> (source)];
            auto& settings = sourceSettings[static_cast<size_t> (source)];
            const auto* modes = track.is_array() && track.size() > 3 ? &track[3]
                : track.is_object() && track.contains ("playbackModes") ? &track["playbackModes"] : nullptr;
            if (modes != nullptr)
            {
                hasSourceModes[static_cast<size_t> (source)] = true;
                for (size_t ch = 0; ch < modes->size(); ++ch)
                    settings.playbackModes[ch] = normalizePlaybackMode ((*modes)[ch].get<std::string>());
            }

            if (track.is_array())
            {
                if (! track.empty())
                    settings.stepCount = clampInt (track[0].get<int>(), 1, Constants::maxSteps);

                if (track.size() > 1)
                    settings.rate = Constants::normalizeRate (track[1].get<std::string>());

                if (track.size() > 2 && track[2].is_array())
                {
                    const auto& rangesIn = track[2];
                    for (int channel = 0; channel < Constants::maxChannels; ++channel)
                    {
                        if (channel >= static_cast<int> (rangesIn.size()) || ! rangesIn[static_cast<size_t> (channel)].is_array())
                            continue;

                        const auto& rangeIn = rangesIn[static_cast<size_t> (channel)];
                        auto& range = settings.loopRanges[static_cast<size_t> (channel)];
                        if (! rangeIn.empty())
                            range.loopStart = rangeIn[0].get<int>();
                        if (rangeIn.size() > 1)
                            range.loopLength = rangeIn[1].get<int>();
                        clampLoopRange (range, settings.stepCount);
                    }
                }
            }
            else if (track.is_object())
            {
                settings.stepCount = clampInt (track.value ("stepCount", settings.stepCount), 1, Constants::maxSteps);
                settings.rate = Constants::normalizeRate (track.value ("rate", settings.rate));

                if (track.contains ("loopRanges") && track["loopRanges"].is_array())
                {
                    const auto& rangesIn = track["loopRanges"];
                    for (int channel = 0; channel < Constants::maxChannels; ++channel)
                    {
                        if (channel >= static_cast<int> (rangesIn.size()) || ! rangesIn[static_cast<size_t> (channel)].is_array())
                            continue;

                        const auto& rangeIn = rangesIn[static_cast<size_t> (channel)];
                        auto& range = settings.loopRanges[static_cast<size_t> (channel)];
                        if (! rangeIn.empty())
                            range.loopStart = rangeIn[0].get<int>();
                        if (rangeIn.size() > 1)
                            range.loopLength = rangeIn[1].get<int>();
                        clampLoopRange (range, settings.stepCount);
                    }
                }
            }
        }
    }

    for (auto& source : sources)
        for (auto& track : source)
            track.fill (defaultCell());

    initChannels();

    for (int channel = 0; channel < Constants::maxChannels; ++channel)
    {
        if (channel < static_cast<int> (channelsIn.size()))
        {
            const auto& track = channelsIn[static_cast<size_t> (channel)];
            channels[static_cast<size_t> (channel)].label = track[0].get<std::string>();
            channels[static_cast<size_t> (channel)].note = clampInt (track[1].get<int>(), 0, 127);
            channels[static_cast<size_t> (channel)].lock = clampInt (track[2].get<int>(), -1, Constants::sourceCount - 1);
            channels[static_cast<size_t> (channel)].loopLength = clampInt (track[3].get<int>(), 1, stepCount);

            if (track.size() > 4)
                channels[static_cast<size_t> (channel)].playbackMode = normalizePlaybackMode (track[4].get<std::string>());

            if (track.size() > 5)
                channels[static_cast<size_t> (channel)].loopStart = clampInt (track[5].get<int>(), 0, stepCount - 1);
        }

        clampChannelLoopRange (channels[static_cast<size_t> (channel)], stepCount);
    }

    for (size_t i = 0; i < channels.size(); ++i)
        channels[i].userSample = std::move (restoredSamples[i]);

    if (const auto tracks = state.find ("soundRows"); tracks != state.end())
        for (const auto& entry : *tracks)
        {
            const int index = entry[0].get<int>();
            if (index < 0 || index >= Constants::maxChannels)
                continue;
            auto& sound = channels[static_cast<size_t> (index)].sound;
            for (size_t i = 0; i < sound.patches.size(); ++i)
            {
                sound.set (TrackSound::module, static_cast<int> (i));
                sound.set (TrackSound::sample, entry[8 + 3 * i].get<int>());
                sound.set (TrackSound::filter, entry[9 + 3 * i].get<int>());
                sound.set (TrackSound::drive, entry[10 + 3 * i].get<int>());
                sound.set (TrackSound::fineTune, entry.size() == 44 ? entry[40 + i].get<int>() : 0);
                sound.set (TrackSound::filterEnv, entry.size() >= 38 ? entry[34 + i].get<int>() : 0);
                // A 31st field in earlier builds stored the retired delay feedback preset.
                if (entry.size() >= 30)
                {
                    sound.set (TrackSound::tune, entry[22 + 2 * i].get<int>());
                    sound.set (TrackSound::decay, entry[23 + 2 * i].get<int>());
                }
            }
            if (entry.size() >= 40) sound.set (TrackSound::filterTime, entry[39].get<int>());
            if (entry.size() >= 39) sound.set (TrackSound::delayFeedback, entry[38].get<int>());
            sound.set (TrackSound::module, entry[2].get<int>());
            sound.set (TrackSound::filterType, entry.size() >= 32 ? entry[31].get<int>() : 0);
            if (entry.size() >= 34)
            {
                sound.set (TrackSound::decaySlope, entry[32].get<int>());
                sound.set (TrackSound::resonance, entry[33].get<int>() * 25);
            }
            sound.set (TrackSound::driveType, entry.size() >= 22 ? entry[20].get<int>() : 0);
            sound.set (TrackSound::reverbType, entry.size() >= 22 ? entry[21].get<int>() : 0);
            sound.enabled = entry[1].get<int>() != 0;
            for (int control = TrackSound::reverb; control <= TrackSound::pan; ++control)
                sound.set (control, entry[static_cast<size_t> (control - 1)].get<int>());
        }

    if (const auto exact = state.find ("resonanceTenths"); exact != state.end())
        for (const auto& row : *exact)
            channels[row[0].get<size_t>()].sound.resonanceTenths = row[1].get<int>();

    if (const auto fine = state.find ("soundFine"); fine != state.end())
        for (const auto& row : *fine)
        {
            auto& sound = channels[row[0].get<size_t>()].sound;
            sound.fine = row[1].get<TrackSound::Fine>();
            if (row.size() == 3) sound.resonanceTenths = row[2].get<int>();
        }

    if (const auto tracks = state.find ("ccRows"); tracks != state.end())
        for (const auto& track : *tracks)
        {
            const int index = track[0].get<int>();
            if (index < 0 || index >= Constants::maxChannels)
                continue;
            auto& channel = channels[static_cast<size_t> (index)];
            channel.controller = !channel.sound.enabled && track[1].get<int>() != 0;
            channel.ccNumber = clampInt (track[2].get<int>(), 0, 127);
            channel.ccChannel = clampInt (track[3].get<int>(), 1, 16);
        }

    for (int source = 0; source < Constants::sourceCount; ++source)
    {
        auto& settings = sourceSettings[static_cast<size_t> (source)];
        for (int channel = 0; channel < Constants::maxChannels; ++channel)
        {
            auto& range = settings.loopRanges[static_cast<size_t> (channel)];
            if (expandOriginalTracks && channel >= originalTrackCapacity)
            {
                range = { 0, settings.stepCount };
                continue;
            }

            // Older v1 payloads stored one shared range on each channel. Keep
            // those projects working by using that range for every pattern.
            const bool hasSourceRanges = state.contains ("sourceSettings")
                                       && state["sourceSettings"].is_array()
                                       && source < static_cast<int> (state["sourceSettings"].size())
                                       && ((state["sourceSettings"][static_cast<size_t> (source)].is_array()
                                            && state["sourceSettings"][static_cast<size_t> (source)].size() > 2)
                                           || (state["sourceSettings"][static_cast<size_t> (source)].is_object()
                                               && state["sourceSettings"][static_cast<size_t> (source)].contains ("loopRanges")));
            if (! hasSourceRanges)
            {
                range.loopStart = channels[static_cast<size_t> (channel)].loopStart;
                range.loopLength = channels[static_cast<size_t> (channel)].loopLength;
            }
            clampLoopRange (range, settings.stepCount);
        }
    }

    for (auto& mutes : sourceChannelMutes)
        for (auto& muted : mutes)
            muted = false;

    const auto& mutesIn = state["sourceChannelMutes"];

    for (int source = 0; source < Constants::sourceCount; ++source)
    {
        if (source >= static_cast<int> (mutesIn.size()))
            continue;

        const auto& muteTrack = mutesIn[static_cast<size_t> (source)];

        for (int channel = 0; channel < Constants::maxChannels; ++channel)
        {
            if (channel >= static_cast<int> (muteTrack.size()))
                continue;

            sourceChannelMutes[static_cast<size_t> (source)][static_cast<size_t> (channel)] =
                muteTrack[static_cast<size_t> (channel)].get<int>() != 0;
        }
    }

    std::array<bool, Constants::sourceCount> hasActiveCells {};
    for (const auto& entry : state["cells"])
    {
        if (! entry.is_array() || entry.size() < 7)
            continue;

        const int source = entry[0].get<int>();
        const int channel = entry[1].get<int>();
        const int step = entry[2].get<int>();

        if (source < 0 || source >= Constants::sourceCount || channel < 0 || channel >= Constants::maxChannels)
            continue;

        if (step < 0 || step >= Constants::maxSteps)
            continue;

        const auto cycle = entry[6].get<int>();
        const bool legacyLayout = entry.size() >= 10;
        const auto cycleMask = legacyLayout
                                 ? cycleMaskFromLegacyOffset (entry[7].get<int>(), cycle, entry[8].get<int>() != 0)
                                 : entry.size() > 7 ? entry[7].get<int>() : 1;
        const auto roll = legacyLayout
                              ? entry[9].get<int>()
                              : entry.size() > 8 ? entry[8].get<int>() : 1;

        const bool enabled = entry[3].get<int>() != 0;
        hasActiveCells[static_cast<size_t> (source)] |= enabled;
        sources[static_cast<size_t> (source)][static_cast<size_t> (channel)][static_cast<size_t> (step)] =
            cloneCell ({
                .enabled = enabled,
                .velocity = entry[4].get<int>(),
                .probability = entry[5].get<int>(),
                .cycle = cycle,
                .cycleMask = cycleMask,
                .roll = roll
            });
    }

    // Legacy v1 projects stored direction globally. Keep it on existing patterns
    // and let unused slots start with normal playback.
    for (size_t source = 0; source < sourceSettings.size(); ++source)
    {
        const bool used = source == static_cast<size_t> (activeSettingsSource()) || hasActiveCells[source];
        if (!used && (!state.contains ("sourceSettings") || source >= state["sourceSettings"].size()))
            sourceSettings[source] = defaultSourceSettings();
        else if (used && !hasSourceModes[source])
            for (size_t ch = 0; ch < channels.size(); ++ch)
                sourceSettings[source].playbackModes[ch] = channels[ch].playbackMode;
    }

    if (staticSource >= 0)
        applyActiveSourceSettings();

    for (const auto& [key, field, minimum, maximum] : {
             std::tuple { "cellNudges", &Cell::nudge, -100, 100 },
             std::tuple { "cellSpans", &Cell::span, 1, Constants::maxSteps },
             std::tuple { "ccValues", &Cell::ccValue, 0, 127 },
             std::tuple { "ccGlides", &Cell::ccGlide, 0, 1 } })
    {
        const auto entries = state.find (key);
        if (entries == state.end())
            continue;
        for (const auto& entry : *entries)
        {
            const int source = entry[0].get<int>();
            const int channel = entry[1].get<int>();
            const int step = entry[2].get<int>();
            if (source >= 0 && source < Constants::sourceCount && channel >= 0 && channel < Constants::maxChannels
                && step >= 0 && step < Constants::maxSteps)
                sources[static_cast<size_t> (source)][static_cast<size_t> (channel)][static_cast<size_t> (step)].*field = clampInt (entry[3].get<int>(), minimum, maximum);
        }
    }

    if (const auto slides = state.find ("noteGlides"); slides != state.end())
        for (const auto& e : *slides)
            sources[e[0].get<size_t>()][e[1].get<size_t>()][e[2].get<size_t>()].noteGlide = true;
    bool hasModGlides = false;
    for (auto& settings : sourceSettings)
    {
        settings.melodicLocks = {};
        settings.lines = {};
    }
    if (const auto entries = state.find ("modLines"); entries != state.end())
        for (const auto& entry : *entries) editModLine (entry);
    for (const auto* key : { "melodicLocks", "extraMelodicLocks" })
        if (const auto entries = state.find (key); entries != state.end())
            for (const auto& e : *entries)
            {
                auto& locks = sourceSettings[e[0].get<size_t>()].melodicLocks[e[1].get<size_t>()];
                const bool old = state.contains ("melodic") && !MelodicPatch::modern (state["melodic"]["patch"].size());
                const auto lane = MelodicRack::storedLane (e[2].get<size_t>(), old);
                locks.write (lane, e[3].get<uint8_t>());
                if (e.size() == 5) locks.setGlide (lane, e[4].get<bool>());
                hasModGlides |= locks.glides (lane);
            }
    for (const auto* key : { "soundLocks", "extraSoundLocks" })
        if (const auto entries = state.find (key); entries != state.end())
            for (const auto& e : *entries)
            {
                auto& locks = sources[e[0].get<size_t>()][e[1].get<size_t>()][e[2].get<size_t>()].soundLocks;
                const auto lane = e[3].get<size_t>();
                locks.write (lane, e[4].get<uint8_t>());
                locks.setGlide (lane, e.size() == 6 && e[5].get<bool>());
                hasModGlides |= locks.glides (lane);
            }

    if (hasModGlides && !state.value ("modGlideInto", false))
    {
        // Older v1 projects marked the start of each ramp. Rotate flags between
        // populated points in playback order, keeping hidden steps untouched.
        const auto migrate = [] (LoopRange range, bool reverse, auto locksAt)
        {
            const auto at = [&] (int i) -> auto&
            {
                return locksAt (static_cast<size_t> (range.loopStart + (reverse ? range.loopLength - 1 - i : i)));
            };
            uint32_t mask = 0;
            for (int i = 0; i < range.loopLength; ++i)
                mask |= at (i).glideMask();
            for (size_t lane = 0; mask; ++lane, mask >>= 1)
            {
                if (!(mask & 1)) continue;
                int first = -1;
                bool previous = false;
                for (int i = 0; i < range.loopLength; ++i)
                {
                    auto& locks = at (i);
                    if (!locks[lane]) continue;
                    const bool outgoing = locks.glides (lane);
                    if (first < 0) first = i;
                    else locks.setGlide (lane, previous);
                    previous = outgoing;
                }
                if (first >= 0) at (first).setGlide (lane, previous);
            }
        };
        for (size_t src = 0; src < sourceSettings.size(); ++src)
        {
            auto& settings = sourceSettings[src];
            migrate ({ 0, settings.stepCount }, false, [&] (size_t step) -> auto& { return settings.melodicLocks[step]; });
            for (size_t ch = 0; ch < settings.loopRanges.size(); ++ch)
            {
                const auto mode = settings.playbackModes[ch];
                migrate (settings.loopRanges[ch], mode == PlaybackMode::reverse || mode == PlaybackMode::reverse_ping_pong,
                         [&] (size_t step) -> auto& { return sources[src][ch][step].soundLocks; });
            }
        }
    }

    if (const auto entries = state.find ("splitGates"); entries != state.end())
        for (const auto& entry : *entries)
        {
            const int source = entry[0].get<int>();
            const int channel = entry[1].get<int>();
            const int step = entry[2].get<int>();
            const int split = entry[3].get<int>();
            if (source >= 0 && source < Constants::sourceCount && channel >= 0 && channel < Constants::maxChannels
                && step >= 0 && step < Constants::maxSteps && split >= 0 && split < Constants::maxRoll)
            {
                auto& cell = sources[static_cast<size_t> (source)][static_cast<size_t> (channel)][static_cast<size_t> (step)];
                auto& gate = cell.splitGates[static_cast<size_t> (split)];
                gate.setProbability (entry[4].get<int>());
                gate.setCycle (entry[5].get<int>(), entry[6].get<int>());
                cell.setSplitVelocity (split, entry.size() == 8 ? entry[7].get<int>() : 0);
            }
        }

    if (const auto entries = state.find ("splitCcValues"); entries != state.end())
        for (const auto& entry : *entries)
        {
            const int source = entry[0].get<int>();
            const int channel = entry[1].get<int>();
            const int step = entry[2].get<int>();
            const int split = entry[3].get<int>();
            if (source >= 0 && source < Constants::sourceCount && channel >= 0 && channel < Constants::maxChannels
                && step >= 0 && step < Constants::maxSteps && split >= 0 && split < Constants::maxRoll)
                sources[static_cast<size_t> (source)][static_cast<size_t> (channel)][static_cast<size_t> (step)]
                    .setSplitControllerValue (split, clampInt (entry[4].get<int>(), 0, 127));
        }

    if (keepGeneratedSources)
    {
        if (generatedStepCount != previousGeneratedStepCount)
            ++generationVersion_;
        recomposeGenerated();
    }
    else
        resetPlayback (false);

    return true;
}

} // namespace ksh
