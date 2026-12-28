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
    enum Control : size_t { tilt, focus, impact, material, attack, decay, sustain, release, width, drive, level, octaveShift, semitones, filter, reverb, delay, filterType, attackSlope, decaySlope, releaseSlope, driveType, reverbType, filterResonance, division, motion, filterEnv, delayFeedback, glide, voiceMode, portamento, count };
    enum VoiceMode { poly, mono, legato };
    enum Portamento { steps, overlap, always };
    // Keep the first 0.5.0 v1 shape on disk. Also read the 30-value
    // arrays already saved by the first Glide builds.
    static constexpr size_t v1Size = 27;
    static_assert (glide == v1Size && count == 30);
    static bool modern (size_t size) { return size == v1Size || size == count; }
    static double glideMs (double value) { return value * value * (0.014 + 0.00036 * value); }
    // Normalised integer controls keep project equality and undo exact.
    std::array<int, count> values { 50, 50, 70, 32, 12, 32, 16, 24, 0, 0, 60, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 3, 0, 0, 2 };
    int filterTimeIndex = 2;
    std::array<int8_t, count> fine {};
    double precise (Control key) const { return values[key] + fine[key] * 0.1; }
    void set (Control key, double input)
    {
        const int tenths = static_cast<int> (std::round (input * 10));
        values[key] = static_cast<int> (std::round (tenths * 0.1));
        fine[key] = static_cast<int8_t> (tenths - 10 * values[key]);
    }
    void writeFine (nlohmann::json& doc) const
    {
        if (fine != decltype (fine) {}) doc["fine"] = fine;
    }
    bool operator== (const MelodicPatch&) const = default;

    float seconds (Control stage) const
    {
        const float x = static_cast<float> (precise (stage)) * 0.01f;
        const float maximum = stage == attack ? 3 : stage == decay ? 4 : 6;
        return (stage == attack ? 0.0005f * std::min (1.0f, x * 10) : 0.002f) + maximum * x * x * x;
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
    static std::optional<MelodicPatch> fromDocument (const nlohmann::json& document)
    {
        auto patch = parse (document.at ("patch"));
        if (patch && document.contains ("filterTime"))
        {
            const auto& time = document["filterTime"];
            if (!time.is_number_integer() || time < 0 || time > 4) return {};
            patch->filterTimeIndex = time.get<int>();
        }
        if (patch && document.contains ("fine"))
        {
            const auto& offsets = document["fine"];
            if (!offsets.is_array() || offsets.size() != document.at ("patch").size() || !modern (offsets.size())) return {};
            for (size_t i = 0; i < offsets.size(); ++i)
            {
                if (!offsets[i].is_number_integer() || offsets[i] < -5 || offsets[i] > 5) return {};
                if (offsets[i] == 0) continue;
                if (!((i >= impact && i <= level) || i == filter || i == reverb || i == delay || i == filterResonance || i == motion || i == filterEnv || i == glide)) return {};
                patch->fine[i] = offsets[i].get<int8_t>();
                const auto value = patch->precise (static_cast<Control> (i));
                if (value > 100 || value < (i == filter || i == motion || i == filterEnv ? -100 : 0)) return {};
            }
        }
        if (patch)
        {
            const auto read = [&] (const char* key, Control control, int maximum)
            {
                const auto it = document.find (key);
                if (it == document.end()) return true;
                if (document.at ("patch").size() != v1Size || !it->is_number_integer() || *it < 0 || *it > maximum)
                    return false;
                patch->set (control, it->get<int>() / (control == glide ? 10.0 : 1.0));
                return true;
            };
            if (!read ("glideTenths", glide, 1000) || !read ("voiceMode", voiceMode, legato) || !read ("portamento", portamento, always))
                return {};
        }
        return patch;
    }

    static std::optional<MelodicPatch> parse (const nlohmann::json& data)
    {
        // Earlier arrays had two more timbre fields. Discard them on import
        // so no saved value can defeat the three macros, even on session restore.
        const auto size = data.size();
        const bool old = size == 28 || size == 29;
        if (!data.is_array() || (!old && !modern (size) && size != motion && size != driveType && size != attackSlope && size != filterType && size != octaveShift))
            return {};
        MelodicPatch patch;
        for (size_t index = 0; index < size; ++index)
        {
            const auto& value = data[index];
            if (!value.is_number_integer()) return {};
            if (!modern (size) && (index == 2 || index == 25))
            {
                if (value < 0 || value > 100) return {};
                continue;
            }
            const size_t i = !old || index < 24 ? index : index == 24 ? impact : index - 2;
            const int limit = i == voiceMode || i == portamento ? 2 : i == octaveShift || i == delayFeedback ? 3 : i == semitones ? 12 : i == division ? TrackSound::lastDivision
                            : i == filterResonance && size == motion ? 4 : i == filterType ? TrackSound::lastFilter
                            : i == driveType ? TrackSound::bitcrusher : i == reverbType ? 2 : 100;
            const int minimum = i == octaveShift || i == semitones || i == filter || i == motion || i == filterEnv || (i >= attackSlope && i <= releaseSlope) ? -limit : 0;
            if (value < minimum || value > limit) return {};
            patch.values[i] = value.get<int>();
        }
        if (size == motion) patch.values[filterResonance] *= 25;
        return patch;
    }
};

struct MelodicRack
{
    using P = MelodicPatch;
    using T = TrackSound;
    static constexpr std::array<T::Lane, SoundLocks {}.size()> lanes {{
        { T::impact, "Tone", 0, 100 }, { T::material, "Material", 0, 100 },
        { T::release, "Release", 0, 100 }, T::lanes[3], T::lanes[4], T::lanes[5], T::lanes[6],
        { T::width, "Width", 0, 100 }, { T::volume, "Level", 0, 100 }, T::lanes[9], T::lanes[10],
        { T::motion, "Motion", -100, 100 },
        // Append new lanes so v1 projects retain their original lane IDs.
        { T::attack, "Attack", 0, 100 }, { T::decay, "Decay", 0, 100 }, { T::sustain, "Sustain", 0, 100 },
        { T::spectrumX, "X (Tilt)", 0, 100 }, { T::spectrumY, "Y (Focus)", 0, 100 }, T::lanes[11],
        { T::glideTime, "Glide", 0, 100 }
    }};
    static constexpr std::array controls { P::impact, P::material, P::release, P::filter, P::drive,
                                           P::reverb, P::delay, P::width, P::level, P::filterEnv, P::division,
                                           P::motion, P::attack, P::decay, P::sustain, P::tilt, P::focus, P::filterResonance, P::glide };
    static_assert (controls.size() == lanes.size());
    static constexpr std::array<size_t, 7> rackDials { 0, 11, 2, 3, 4, 5, 6 };
    static constexpr std::span<const T::Lane> lanesFor (bool synth)
    {
        if (synth) return lanes;
        return T::lanes;
    }
    static void apply (MelodicPatch& patch, const SoundLocks& locks)
    {
        for (size_t i = 0; i < lanes.size(); ++i)
            if (locks[i]) patch.set (controls[i], lanes[i].decode (locks[i]));
    }
    static size_t storedLane (size_t lane, bool old)
    {
        return old && lane == 11 ? 0 : old && lane == 12 ? 11 : lane;
    }
    static bool validEdit (const nlohmann::json& e, bool allowErase, bool old = false)
    {
        if (!e.is_array() || (e.size() != 4 && e.size() != 5) || (e.size() == 5 && !e[4].is_boolean())
            || !std::all_of (e.begin(), e.begin() + 4, [] (const auto& v) { return v.is_number_integer(); })
            || e[0] < 0 || e[0] >= Constants::sourceCount || e[1] < 0 || e[1] >= Constants::maxSteps
            || e[2] < 0 || e[2] >= (old ? 13u : lanes.size())) return false;
        const auto& lane = lanes[storedLane (e[2].get<size_t>(), old)];
        return e[3] >= (allowErase ? 0 : 1) && e[3] <= lane.high - lane.low + 1;
    }
};

// Parallel to generated note-ons, never exported as MIDI.
struct MelodicArticulation
{
    int holdSamples = 0;
    bool slide = false;
    bool bridge = false;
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
        using P = MelodicPatch;
        nlohmann::json result { { "enabled", enabled }, { "patch", std::span (patch.values).first<P::v1Size>() } };
        const auto fine = std::span (patch.fine).first<P::v1Size>();
        if (std::ranges::any_of (fine, [] (auto v) { return v != 0; })) result["fine"] = fine;
        if (patch.values[P::glide] || patch.fine[P::glide])
            result["glideTenths"] = patch.values[P::glide] * 10 + patch.fine[P::glide];
        if (patch.values[P::voiceMode]) result["voiceMode"] = patch.values[P::voiceMode];
        if (patch.values[P::portamento]) result["portamento"] = patch.values[P::portamento];
        if (patch.filterTimeIndex != 2) result["filterTime"] = patch.filterTimeIndex;
        if (muted) result["muted"] = true;
        return result;
    }
    static std::optional<MelodicSettings> parse (const nlohmann::json& data)
    {
        if (!data.is_object() || !data.contains ("enabled") || !data["enabled"].is_boolean() || !data.contains ("patch"))
            return {};
        if (data.contains ("muted") && !data["muted"].is_boolean()) return {};
        if (const auto patch = MelodicPatch::fromDocument (data))
            return MelodicSettings { data["enabled"].get<bool>(), *patch, data.value ("muted", false) };
        return {};
    }
};
}
