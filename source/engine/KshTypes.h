#pragma once

#include "KshConstants.h"

#include <array>
#include <bit>
#include <algorithm>
#include <cstdint>
#include <cmath>
#include <string>
#include <memory>
#include <optional>
#include <vector>

namespace ksh
{

enum class GenerationMode
{
    stack,
    perChannel,
    staticSource
};

[[nodiscard]] inline GenerationMode normalizeGenerationMode (std::string_view mode)
{
    const std::string lower (mode);

    if (lower == "perchannel" || lower == "per_channel" || lower == "per-channel")
        return GenerationMode::perChannel;

    if (lower == "static")
        return GenerationMode::staticSource;

    return GenerationMode::stack;
}

[[nodiscard]] inline std::string_view generationModeToString (GenerationMode mode)
{
    switch (mode)
    {
        case GenerationMode::perChannel: return "per_channel";
        case GenerationMode::staticSource: return "static";
        case GenerationMode::stack: return "stack";
    }

    return "stack";
}

enum class PlaybackMode
{
    normal,
    reverse,
    ping_pong,
    reverse_ping_pong
};

[[nodiscard]] inline PlaybackMode normalizePlaybackMode (std::string_view mode)
{
    const auto normalized = Constants::normalizeChannelPlaybackMode (mode);

    if (normalized == "reverse")
        return PlaybackMode::reverse;

    if (normalized == "ping_pong")
        return PlaybackMode::ping_pong;

    if (normalized == "reverse_ping_pong")
        return PlaybackMode::reverse_ping_pong;

    return PlaybackMode::normal;
}

[[nodiscard]] inline std::string playbackModeToString (PlaybackMode mode)
{
    switch (mode)
    {
        case PlaybackMode::reverse: return "reverse";
        case PlaybackMode::ping_pong: return "ping_pong";
        case PlaybackMode::reverse_ping_pong: return "reverse_ping_pong";
        case PlaybackMode::normal: return "normal";
    }

    return "normal";
}

[[nodiscard]] inline bool playbackModeIsPingPong (PlaybackMode mode)
{
    return mode == PlaybackMode::ping_pong || mode == PlaybackMode::reverse_ping_pong;
}

[[nodiscard]] inline bool normalizeToggle (std::string_view value)
{
    const std::string lower (value);

    return ! (lower == "0" || lower == "false" || lower == "off");
}

class SplitGate
{
public:
    static constexpr int maxCycle = 8;

    [[nodiscard]] int probability() const { return settings & 0x7f; }
    [[nodiscard]] int cycle() const { return std::bit_width (static_cast<unsigned int> (cycleDefinition())) - 1; }
    [[nodiscard]] int cycleMask() const { return cycleDefinition() ^ (1 << cycle()); }
    [[nodiscard]] uint16_t cycleDefinition() const { return settings >> 7; }

    void setProbability (int value)
    {
        settings = static_cast<uint16_t> ((settings & ~0x7f) | clampInt (value, 0, 100));
    }
    void setCycle (int length, int mask)
    {
        const int lengthBit = 1 << clampInt (length, 1, maxCycle);
        settings = static_cast<uint16_t> (((lengthBit | (std::max (0, mask) & (lengthBit - 1))) << 7) | probability());
    }

    [[nodiscard]] bool operator== (const SplitGate&) const = default;

private:
    // Seven bits of probability, then the active beats with a length bit above them.
    uint16_t settings = 100 | (3 << 7);
};

// Zero is unlocked. The remaining codes store offsets from the dial minimum.
template <size_t N>
struct ParameterLocks : std::array<uint8_t, N>
{
    static_assert (N <= 32);
    std::array<uint8_t, (N + 7) / 8> glideBits {};
    constexpr ParameterLocks() = default;
    // Playback ramps can hold either kind of lock. Only widen at that boundary.
    template <size_t M> requires (M < N)
    constexpr ParameterLocks (const ParameterLocks<M>& other) : std::array<uint8_t, N> {}
    {
        std::copy (other.begin(), other.end(), this->begin());
        std::copy (other.glideBits.begin(), other.glideBits.end(), glideBits.begin());
    }
    bool operator== (const ParameterLocks&) const = default;
    uint32_t glideMask() const
    {
        uint32_t mask = 0;
        for (size_t i = 0; i < glideBits.size(); ++i)
            mask |= static_cast<uint32_t> (glideBits[i]) << (8 * i);
        return mask;
    }
    bool glides (size_t lane) const { return (*this)[lane] && (glideBits[lane / 8] & (1 << (lane % 8))); }
    void setGlide (size_t lane, bool on)
    {
        const int bit = 1 << (lane % 8);
        auto& byte = glideBits[lane / 8];
        byte = static_cast<uint8_t> (on && (*this)[lane] ? byte | bit : byte & ~bit);
    }
    void write (size_t lane, uint8_t value)
    {
        (*this)[lane] = value;
        if (!value) setGlide (lane, false);
    }
};

// Drum locks live in every cell. The wider set is shared once per pattern step.
using DrumLocks = ParameterLocks<12>;
using SoundLocks = ParameterLocks<19>;

struct Cell
{
    // Pack the generated-source coordinates beside the locks to keep snapshots compact.
    static_assert (Constants::sourceCount <= 128 && Constants::maxSteps <= 128);
    bool enabled = false;
    DrumLocks soundLocks {};
    int8_t source = -1;
    int8_t sourceStep = 0;
    bool noteGlide = false;
    int velocity = 100;
    int probability = 100;
    int cycle = 1;
    int cycleMask = 1;
    int roll = 1;
    int nudge = 0; // Signed percent of one step; negative plays early.
    int span = 1; // Grid steps occupied by this roll.
    std::array<SplitGate, Constants::maxRoll> splitGates {};
    std::array<uint8_t, Constants::maxRoll> splitVelocities {}; // Zero inherits the step velocity.
    int ccValue = -1; // An unset value inherits velocity when a Note track is switched to CC.
    std::array<uint8_t, Constants::maxRoll> splitCcValues {}; // Zero inherits the step CC value. Otherwise stores value + 1.
    int ccGlide = 0; // 0 holds, 1 glides.

    [[nodiscard]] int controllerValue() const { return ccValue < 0 ? velocity : ccValue; }
    [[nodiscard]] int splitControllerValue (int part) const
    {
        const int value = splitCcValues[static_cast<size_t> (part)];
        return value == 0 ? controllerValue() : value - 1;
    }
    void setSplitControllerValue (int part, int value)
    {
        splitCcValues[static_cast<size_t> (part)] = static_cast<uint8_t> (clampInt (value, -1, 127) + 1);
    }
    [[nodiscard]] bool unconditional() const;
    [[nodiscard]] bool controllerPointUnconditional (int part) const
    {
        if (!unconditional())
            return false;
        if (roll == 1)
            return true;
        const auto& gate = splitGates[static_cast<size_t> (part)];
        return gate.probability() == 100 && gate.cycleMask() == (1 << gate.cycle()) - 1;
    }

    [[nodiscard]] int splitVelocity (int part) const
    {
        const auto value = splitVelocities[static_cast<size_t> (part)];
        return value == 0 ? velocity : value;
    }
    void setSplitVelocity (int part, int value)
    {
        splitVelocities[static_cast<size_t> (part)] = static_cast<uint8_t> (clampInt (value, 0, 127));
    }

    [[nodiscard]] bool operator== (const Cell&) const = default;
};

struct CellDefaults
{
    static constexpr bool enabled = false;
    static constexpr int velocity = 100;
    static constexpr int probability = 100;
    static constexpr int cycle = 1;
    static constexpr int cycleMask = 1;
    static constexpr int roll = 1;
    static constexpr int nudge = 0;
    static constexpr int source = -1;
    static constexpr int span = 1;
};

[[nodiscard]] inline Cell defaultCell()
{
    return {};
}

inline constexpr int maxCycleMaskBits = 30;

[[nodiscard]] inline int cycleMaskForLength (int cycle)
{
    const auto bitCount = clampInt (cycle, 1, maxCycleMaskBits);
    return (1 << bitCount) - 1;
}

[[nodiscard]] inline int clampCycleMask (int mask, int cycle)
{
    return std::max (0, mask) & cycleMaskForLength (cycle);
}

[[nodiscard]] inline int cycleMaskFromLegacyOffset (int offset, int cycle, bool inverted)
{
    const auto length = clampInt (cycle, 1, 64);
    const auto phase = clampInt (offset, 0, length - 1);
    const auto oneHot = 1 << clampInt (phase, 0, maxCycleMaskBits - 1);
    return inverted ? cycleMaskForLength (length) & ~oneHot : oneHot;
}

[[nodiscard]] inline int normalizeCycleMask (int mask, int cycle)
{
    const auto normalized = clampCycleMask (mask, cycle);
    return normalized == 0 ? 1 : normalized;
}

[[nodiscard]] inline bool cycleGateMatches (int count, int cycle, int mask)
{
    const auto length = clampInt (cycle, 1, 64);
    const auto pattern = normalizeCycleMask (mask, length);
    const auto phase = ((count % length) + length) % length;
    return (pattern & (1 << clampInt (phase, 0, maxCycleMaskBits - 1))) != 0;
}

inline bool Cell::unconditional() const
{
    return probability == 100 && normalizeCycleMask (cycleMask, cycle) == cycleMaskForLength (cycle);
}

[[nodiscard]] inline Cell cloneCell (const Cell& cell)
{
    Cell out;
    out.soundLocks = cell.soundLocks;
    out.enabled = cell.enabled;
    out.velocity = clampInt (cell.velocity, 1, 127);

    const int probability = cell.probability;
    const int cycle = clampInt (cell.cycle, 1, 64);
    const int cycleMask = cell.cycleMask;
    const int roll = cell.roll;

    out.probability = clampInt (probability, 0, 100);
    out.cycle = cycle;
    out.cycleMask = normalizeCycleMask (cycleMask, cycle);
    out.roll = clampInt (roll, 1, Constants::maxRoll);
    out.nudge = clampInt (cell.nudge, -100, 100);
    out.source = cell.source;
    out.sourceStep = cell.sourceStep;
    out.span = clampInt (cell.span, 1, Constants::maxSteps);
    out.ccValue = clampInt (cell.ccValue, -1, 127);
    out.splitCcValues = cell.splitCcValues;
    out.noteGlide = cell.noteGlide;
    out.ccGlide = clampInt (cell.ccGlide, 0, 1);
    out.splitGates = cell.splitGates;
    for (int i = 0; i < Constants::maxRoll; ++i)
        out.setSplitVelocity (i, cell.splitVelocities[static_cast<size_t> (i)]);
    return out;
}

struct TrackSound
{
    enum Control { module, sample, filter, drive, reverb, delay, division, volume, pan, driveType, reverbType, tune, decay, filterType, decaySlope, resonance, filterEnv, impact, material, release, width, delayFeedback, motion, attack, sustain, spectrumX, spectrumY, filterTime, fineTune, glideTime };
    struct Lane
    {
        Control control;
        const char* label;
        int low, high;
        int decode (uint8_t code) const { return low + code - 1; }
        uint8_t encode (int value) const { return static_cast<uint8_t> (std::clamp (value, low, high) - low + 1); }
    };
    static constexpr std::array divisions { "1/32", "1/16", "1/8 T", "1/8", "1/8 D", "1/4", "1/4 T" };
    static constexpr int lastDivision = static_cast<int> (divisions.size()) - 1;
    static constexpr int kitCount = 4;
    static constexpr int kitSize = 8;
    static constexpr int fxModule = 3;
    static constexpr int fxPerKit = kitSize - fxModule;
    static constexpr int sampleCount (int type) { return type == fxModule ? kitCount * fxPerKit : kitCount; }
    static constexpr int kitSample (int kit, int slot) { return slot < fxModule ? kit : kit * fxPerKit + slot - fxModule; }
    static constexpr std::array<Lane, DrumLocks {}.size()> lanes {{
        { sample, "Sample", 0, kitCount * fxPerKit - 1 }, { tune, "Tune", -24, 24 }, { decay, "Decay", 0, 100 },
        { filter, "Filter", -100, 100 }, { drive, "Drive", 0, 100 }, { reverb, "Reverb", 0, 100 },
        { delay, "Delay", 0, 100 }, { pan, "Pan", -100, 100 }, { volume, "Volume", 0, 100 },
        { filterEnv, "Env", -100, 100 }, { division, "Sync", 0, lastDivision }, { resonance, "Res", 0, 100 }
    }};
    void applyLocks (const auto& locks)
    {
        for (size_t i = 0; i < lanes.size(); ++i)
            if (locks[i] != 0)
                set (lanes[i].control, lanes[i].decode (locks[i]));
    }

    static constexpr std::array filterTimeScale { 0.6, 0.8, 1.0, 1.2, 1.4 };
    static constexpr std::array slopeNames { "Natural", "Linear", "Fast", "Extra fast" };
    static constexpr int firstBandpass = 3;
    static constexpr std::array filterNames { "Classic", "Ladder 12 dB", "Ladder 24 dB",
                                              "Bandpass Wide", "Bandpass Medium", "Bandpass Narrow" };
    static constexpr int lastFilter = static_cast<int> (filterNames.size()) - 1;
    static constexpr std::array driveNames { "Soft clip", "Hard clip", "Foldback", "Bitcrusher" };
    static constexpr int bitcrusher = 3;
    static constexpr std::array reverbNames { "Room", "Hall", "Early reflections" };
    static constexpr std::array names { "Kick", "Snare", "Hat", "FX" };
    static constexpr std::array feedbackNames { "Single", "Short", "Medium", "Long" };
    static constexpr std::array beats { 0.125, 0.25, 1.0 / 3.0, 0.5, 0.75, 1.0, 2.0 / 3.0 };
    static_assert (beats.size() == divisions.size());

    static double delaySeconds (double bpm, int index)
    {
        return beats[static_cast<size_t> (index)] * 60.0 / std::clamp (bpm, 20.0, 300.0);
    }

    struct Patch
    {
        int sampleIndex = 0, tone = 0, saturation = 0;
        int semitones = 0, decayAmount = 100, filterEnvelope = 0, cents = 0;
        double pitch() const { return semitones + cents * 0.01; }
        // Full leaves the original recording untouched. Each ten steps doubles fade time.
        static double decaySeconds (double amount) { return 0.008 * std::exp2 (amount / 10.0); }
        bool operator== (const Patch&) const = default;
    };
    bool enabled = false;
    int selected = 0;
    std::array<Patch, 4> patches {};
    int room = 0, echo = 0, sync = 3, feedbackMode = 2, filterTimeIndex = 2, level = 80, balance = 0;
    int driveMode = 0, reverbMode = 0, filterMode = 0, slope = 0, resonanceTenths = 0;
    double resonancePercent() const { return resonanceTenths * 0.1; }
    bool operator== (const TrackSound&) const = default;
    size_t factorySampleIndex() const
    {
        const int number = current().sampleIndex;
        const int kit = selected == fxModule ? number / fxPerKit : number;
        const int slot = selected == fxModule ? fxModule + number % fxPerKit : selected;
        return static_cast<size_t> (kit * kitSize + slot);
    }

    Lane laneFor (size_t index) const
    {
        auto lane = lanes[index];
        if (lane.control == sample) lane.high = sampleCount (selected) - 1;
        return lane;
    }

    const Patch& current() const { return patches[static_cast<size_t> (selected)]; }
    const char* shortName() const
    {
        constexpr std::array labels { "K", "S", "H", "FX" };
        return labels[static_cast<size_t> (selected)];
    }
    const char* name() const { return names[static_cast<size_t> (selected)]; }

    // Signed tenths relative to the v1 integer controls. Sends, level and pan
    // belong to the strip, while each module remembers its own patch settings.
    static constexpr std::array stripControls { reverb, delay, volume, pan };
    static constexpr std::array patchControls { tune, decay, filter, filterEnv, drive };
    using Fine = std::array<int8_t, stripControls.size() + 4 * patchControls.size()>;
    Fine fine {};
    size_t fineIndex (int control) const
    {
        for (size_t i = 0; i < stripControls.size(); ++i)
            if (stripControls[i] == control) return i;
        for (size_t i = 0; i < patchControls.size(); ++i)
            if (patchControls[i] == control) return stripControls.size() + static_cast<size_t> (selected) * patchControls.size() + i;
        return fine.size();
    }

    double precise (int control, int whole) const
    {
        const auto index = fineIndex (control);
        return whole + (index < fine.size() ? fine[index] * 0.1 : 0.0);
    }

    void set (int control, double input)
    {
        const int tenths = static_cast<int> (std::round (std::clamp (input, -100.0, 100.0) * 10));
        const int value = static_cast<int> (std::round (tenths * 0.1));
        const auto index = fineIndex (control);
        if (index < fine.size())
        {
            const int low = control == tune ? -240 : control == pan || control == filter || control == filterEnv ? -1000 : 0;
            fine[index] = static_cast<int8_t> (tenths < low || (control == tune && tenths > 240) ? 0 : tenths - value * 10);
        }
        auto& patch = patches[static_cast<size_t> (selected)];
        switch (control)
        {
            case module: selected = std::clamp (value, 0, 3); enabled = true; break;
            case sample: patch.sampleIndex = std::clamp (value, 0, sampleCount (selected) - 1); break;
            case fineTune: patch.cents = std::clamp (value, -100, 100); break;
            case tune: patch.semitones = std::clamp (value, -24, 24); break;
            case decay: patch.decayAmount = std::clamp (value, 0, 100); break;
            case filter: patch.tone = std::clamp (value, -100, 100); break;
            case filterEnv: patch.filterEnvelope = std::clamp (value, -100, 100); break;
            case drive: patch.saturation = std::clamp (value, 0, 100); break;
            case reverb: room = std::clamp (value, 0, 100); break;
            case delay: echo = std::clamp (value, 0, 100); break;
            case filterTime: filterTimeIndex = std::clamp (value, 0, 4); break;
            case delayFeedback: feedbackMode = std::clamp (value, 0, 3); break;
            case division: sync = std::clamp (value, 0, lastDivision); break;
            case volume: level = std::clamp (value, 0, 100); break;
            case decaySlope: slope = std::clamp (value, 0, 3); break;
            case resonance: resonanceTenths = std::max (0, tenths); break;
            case filterType: filterMode = std::clamp (value, 0, lastFilter); break;
            case driveType: driveMode = std::clamp (value, 0, bitcrusher); break;
            case reverbType: reverbMode = std::clamp (value, 0, 2); break;
            case pan: balance = std::clamp (value, -100, 100); break;
        }
    }
};

struct SampleWaveform
{
    std::vector<float> samples;
    double sampleRate = 0;
};

// One portable replacement per track. Sample locks can still select the other factory hits.
struct UserSample
{
    static constexpr size_t maxFrames = 192000;
    struct Audio : SampleWaveform
    {
        std::string pcm;
        uint64_t identity = 0;
    };
    int module = 0, slot = 0;
    std::string name;
    std::shared_ptr<const Audio> audio;

    // Older projects associated the file with one factory slot, including Sample Mod.
    std::optional<bool> active = true;
    static constexpr int moduleIndex = static_cast<int> (TrackSound::names.size());

    bool matches (const TrackSound& patch) const
    {
        return audio && active.value_or (module == patch.selected && slot == patch.current().sampleIndex);
    }
    bool operator== (const UserSample& other) const
    {
        return active == other.active && module == other.module && slot == other.slot && name == other.name
            && (audio == other.audio || (audio && other.audio && static_cast<int> (audio->sampleRate) == static_cast<int> (other.audio->sampleRate) && audio->pcm == other.audio->pcm));
    }
    static std::shared_ptr<const Audio> decode (int rate, const std::string& pcm);
};

struct Channel
{
    std::string label;
    int note = 36;
    int lock = -1;
    int loopStart = 0;
    int loopLength = Constants::maxSteps;
    PlaybackMode playbackMode = PlaybackMode::normal;
    bool controller = false;
    TrackSound sound {};
    UserSample userSample;
    const char* soundName() const { return userSample.matches (sound) ? "User" : sound.name(); }
    const char* shortSoundName() const { return userSample.matches (sound) ? "U" : sound.shortName(); }
    int ccNumber = 1;
    int ccChannel = Constants::defaultMidiChannel;

    [[nodiscard]] bool operator== (const Channel&) const = default;
};

// Only live keyboard input is reserved. Internal Note tracks may still use these pitches.
struct LiveDrums
{
    static constexpr int base = Constants::defaultChannelNotes.front();
    static constexpr int count = 8;
    unsigned mask = 0;

    int trackFor (int pitch) const
    {
        const int index = pitch - base;
        return index >= 0 && index < count && (mask & (1u << index)) ? index : -1;
    }
};

struct LoopRange
{
    int loopStart = 0;
    int loopLength = Constants::maxSteps;

    [[nodiscard]] bool operator== (const LoopRange&) const = default;
};

// A span owns empty steps on its right. If a loop edit or another hit takes
// those steps, retain the saved span and use an ordinary roll until it fits.
[[nodiscard]] inline bool rollSpanFits (const std::array<Cell, Constants::maxSteps>& track,
                                       LoopRange loop, int step, int span)
{
    if (step < loop.loopStart || step + span > loop.loopStart + loop.loopLength)
        return false;
    for (int next = step + 1; next < step + span; ++next)
        if (track[static_cast<size_t> (next)].enabled)
            return false;
    return true;
}

[[nodiscard]] inline Channel defaultChannel (int index)
{
    Channel channel;
    channel.label = std::string { Constants::defaultChannelLabels[static_cast<size_t> (index)] };
    channel.note = Constants::defaultChannelNotes[static_cast<size_t> (index)];
    channel.lock = -1;
    channel.loopStart = 0;
    channel.loopLength = 16;
    channel.playbackMode = PlaybackMode::normal;
    return channel;
}

// Positions span one track loop, independent of the current grid resolution.
// The bend belongs to the segment starting at this node.
struct ModLine
{
    static constexpr int extent = 65536, maxNodes = 128;
    struct Node
    {
        int x, code, bend = 0;
        bool operator== (const Node&) const = default;
    };
    size_t lane = 0;
    bool active = true;
    std::vector<Node> nodes;
    bool operator== (const ModLine&) const = default;

    float sample (float x, int maximum) const
    {
        if (nodes.empty()) return 0;
        auto next = std::upper_bound (nodes.begin(), nodes.end(), x,
                                      [] (float pos, const Node& n) { return pos < static_cast<float> (n.x); });
        if (next == nodes.begin()) return static_cast<float> (nodes.front().code);
        if (next == nodes.end()) return static_cast<float> (nodes.back().code);
        const auto& a = *std::prev (next);
        const float t = (x - static_cast<float> (a.x)) / static_cast<float> (next->x - a.x);
        const float value = std::lerp (static_cast<float> (a.code), static_cast<float> (next->code), t);
        const float curve = static_cast<float> (a.bend * (maximum - 1)) * 0.004f * t * (1 - t);
        return std::clamp (value + curve, 1.0f, static_cast<float> (maximum));
    }
};

struct SourceSettings
{
    std::array<std::vector<ModLine>, Constants::maxChannels + 1> lines;
    const ModLine* line (size_t channel, size_t lane) const
    {
        const auto& list = lines[channel];
        const auto it = std::ranges::find (list, lane, &ModLine::lane);
        return it == list.end() ? nullptr : &*it;
    }
    // One shared instrument follows the pattern clock, independently of individual note loops.
    std::array<SoundLocks, Constants::maxSteps> melodicLocks {};
    int stepCount = 16;
    std::string rate = std::string { Constants::defaultRate };
    std::array<LoopRange, Constants::maxChannels> loopRanges {};
    std::array<PlaybackMode, Constants::maxChannels> playbackModes {};

    [[nodiscard]] bool operator== (const SourceSettings&) const = default;
};

[[nodiscard]] inline SourceSettings defaultSourceSettings()
{
    SourceSettings settings;
    for (auto& range : settings.loopRanges)
        range.loopLength = 16;
    return settings;
}

using SourcePattern = std::array<std::array<Cell, Constants::maxSteps>, Constants::maxChannels>;
using GeneratedPattern = SourcePattern;

[[nodiscard]] inline SourcePattern makeEmptySourcePattern()
{
    SourcePattern pattern {};

    for (auto& channel : pattern)
    {
        for (auto& cell : channel)
            cell = defaultCell();
    }

    return pattern;
}

} // namespace ksh
