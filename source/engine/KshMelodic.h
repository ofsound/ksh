#pragma once

#include <array>
#include <cmath>
#include <optional>
#include <nlohmann/json.hpp>

namespace ksh
{
struct MelodicPatch
{
    enum Control : size_t { tilt, focus, resonance, harmonics, attack, decay, sustain, release, width, drive, level, octaveShift, semitones, filter, reverb, delay, filterType, count };
    // Normalised integer controls keep project equality and undo exact.
    std::array<int, count> values { 40, 62, 85, 56, 4, 43, 36, 41, 65, 14, 72 };
    bool operator== (const MelodicPatch&) const = default;
    double spectrumDb (double octave) const
    {
        return (values[tilt] - 50) * 0.12 * octave
            + (values[focus] - 50) * 0.36 * std::exp (-0.32 * octave * octave);
    }
    static std::optional<MelodicPatch> parse (const nlohmann::json& data)
    {
        if (!data.is_array() || (data.size() != count && data.size() != filterType && data.size() != octaveShift))
            return {};
        MelodicPatch patch;
        for (size_t i = 0; i < data.size(); ++i)
        {
            const int limit = i == octaveShift ? 3 : i == semitones ? 12 : i == filterType ? 2 : 100;
            const int minimum = i == octaveShift || i == semitones || i == filter ? -limit : 0;
            if (!data[i].is_number_integer() || data[i] < minimum || data[i] > limit)
                return {};
            patch.values[i] = data[i].get<int>();
        }
        return patch;
    }
};

struct MelodicSettings
{
    bool enabled = false;
    MelodicPatch patch;
    bool operator== (const MelodicSettings&) const = default;

    nlohmann::json json() const { return { { "enabled", enabled }, { "patch", patch.values } }; }
    static std::optional<MelodicSettings> parse (const nlohmann::json& data)
    {
        if (!data.is_object() || !data.contains ("enabled") || !data["enabled"].is_boolean() || !data.contains ("patch"))
            return {};
        if (const auto patch = MelodicPatch::parse (data["patch"]))
            return MelodicSettings { data["enabled"].get<bool>(), *patch };
        return {};
    }
};
}
