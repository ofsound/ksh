#pragma once

#include "KshTypes.h"
#include <array>
#include <span>
#include <cmath>
#include <optional>
#include <nlohmann/json.hpp>

namespace ksh
{
struct MelodicPatch
{
    enum Control : size_t { tilt, focus, resonance, harmonics, attack, decay, sustain, release, width, drive, level, octaveShift, semitones, filter, reverb, delay, filterType, attackSlope, decaySlope, releaseSlope, driveType, reverbType, filterResonance, division, strike, stretch, bloom, filterEnv, delayFeedback, count };
    // Normalised integer controls keep project equality and undo exact.
    std::array<int, count> values { 40, 62, 85, 56, 4, 43, 36, 41, 65, 14, 72, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 3, 0, 0, 0, 0, 2 };
    bool operator== (const MelodicPatch&) const = default;
    float seconds (Control stage) const
    {
        const float x = static_cast<float> (values[stage]) * 0.01f;
        const float maximum = stage == attack ? 3 : stage == decay ? 4 : 6;
        return (stage == attack ? 0.0005f : 0.002f) + maximum * x * x * x;
    }

    // Positive slopes lift the curve above its straight line. The same
    // bounded rational curve drives the display and each voice.
    static float curve (float x, int slope)
    {
        const float bend = static_cast<float> (slope) * 0.008f;
        return x * (1 + bend) / (1 + bend * (2 * x - 1));
    }

    double spectrumDb (double octave) const
    {
        return (values[tilt] - 50) * 0.12 * octave
            + (values[focus] - 50) * 0.36 * std::exp (-0.32 * octave * octave);
    }
    static std::optional<MelodicPatch> parse (const nlohmann::json& data)
    {
        if (!data.is_array() || (data.size() != count && data.size() != delayFeedback && data.size() != strike && data.size() != driveType && data.size() != attackSlope && data.size() != filterType && data.size() != octaveShift))
            return {};
        MelodicPatch patch;
        for (size_t i = 0; i < data.size(); ++i)
        {
            const int limit = i == octaveShift || i == delayFeedback ? 3 : i == semitones ? 12 : i == division ? 5
                            : i == filterResonance && data.size() == strike ? 4 : i == filterType ? TrackSound::lastFilter
                            : i == driveType || i == reverbType ? 2 : 100;
            const int minimum = i == octaveShift || i == semitones || i == filter || i == bloom || i == filterEnv || (i >= attackSlope && i <= releaseSlope) ? -limit : 0;
            if (!data[i].is_number_integer() || data[i] < minimum || data[i] > limit)
                return {};
            patch.values[i] = data[i].get<int>();
        }
        // The previous full patch stored five filter resonance presets.
        if (data.size() == strike)
            patch.values[filterResonance] *= 25;
        return patch;
    }
};

struct MelodicRack
{
    using P = MelodicPatch;
    using T = TrackSound;
    static constexpr std::array<T::Lane, SoundLocks {}.size()> lanes {{
        { T::noiseResonance, "Resonance", 0, 100 }, { T::harmonics, "Harmonics", 0, 100 },
        { T::release, "Release", 0, 100 }, T::lanes[3], T::lanes[4], T::lanes[5], T::lanes[6],
        { T::width, "Width", 0, 100 }, { T::volume, "Level", 0, 100 }, T::lanes[9], T::lanes[10]
    }};
    static constexpr std::array controls { P::resonance, P::harmonics, P::release, P::filter, P::drive,
                                           P::reverb, P::delay, P::width, P::level, P::filterEnv, P::division };
    static void apply (MelodicPatch& patch, const SoundLocks& locks)
    {
        for (size_t i = 0; i < lanes.size(); ++i)
            if (locks[i]) patch.values[controls[i]] = lanes[i].decode (locks[i]);
    }
    static bool validEdit (const nlohmann::json& e, bool allowErase)
    {
        if (!e.is_array() || (e.size() != 4 && e.size() != 5) || (e.size() == 5 && !e[4].is_boolean())
            || !std::all_of (e.begin(), e.begin() + 4, [] (const auto& v) { return v.is_number_integer(); })
            || e[0] < 0 || e[0] >= Constants::sourceCount || e[1] < 0 || e[1] >= Constants::maxSteps
            || e[2] < 0 || e[2] >= lanes.size()) return false;
        const auto& lane = lanes[e[2].get<size_t>()];
        return e[3] >= (allowErase ? 0 : 1) && e[3] <= lane.high - lane.low + 1;
    }
};

struct MelodicLockEvent
{
    int offset;
    SoundLocks locks;
};

struct MelodicSettings
{
    bool enabled = false;
    MelodicPatch patch;
    bool muted = false;
    bool operator== (const MelodicSettings&) const = default;

    nlohmann::json json() const
    {
        nlohmann::json result { { "enabled", enabled }, { "patch", patch.values } };
        if (muted) result["muted"] = true;
        return result;
    }
    static std::optional<MelodicSettings> parse (const nlohmann::json& data)
    {
        if (!data.is_object() || !data.contains ("enabled") || !data["enabled"].is_boolean() || !data.contains ("patch"))
            return {};
        if (data.contains ("muted") && !data["muted"].is_boolean()) return {};
        if (const auto patch = MelodicPatch::parse (data["patch"]))
            return MelodicSettings { data["enabled"].get<bool>(), *patch, data.value ("muted", false) };
        return {};
    }
};
}
