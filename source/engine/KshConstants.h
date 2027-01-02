#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace ksh
{

inline int clampInt (int value, int min, int max)
{
    return std::clamp (value, min, max);
}

struct Constants
{
    static constexpr bool debug = false;

    static constexpr int maxSteps = 64;
    static constexpr int maxChannels = 16;
    static constexpr int cellsPerPattern = maxChannels * maxSteps;
    static constexpr int defaultChannelCount = maxChannels;
    static constexpr int mutedStaticSource = -1;
    static constexpr int sourceCount = 16;
    static constexpr int maxRoll = 8;

    static constexpr int defaultSwingSubdivisionIndex = 0;

    static constexpr int defaultMidiChannel = 1;
    static constexpr int defaultNoteDurationMs = 100;

    static constexpr int phaseEarlyMsMin = -80;
    static constexpr int phaseEarlyMsMax = 80;

    static constexpr std::array<std::string_view, maxChannels> defaultChannelLabels {
        "1", "2", "3", "4", "5", "6", "7", "8",
        "9", "10", "11", "12", "13", "14", "15", "16"
    };

    static constexpr std::array<int, maxChannels> defaultChannelNotes {
        36, 37, 38, 39, 40, 41, 42, 43,
        44, 45, 46, 47, 48, 49, 50, 51
    };

    static constexpr std::array<std::string_view, 8> rates {
        "4n", "4nt", "8n", "8nt", "16n", "16nt", "32n", "32nt"
    };

    static constexpr std::array swingSubdivisionValues { 1.0, 2.0 };
    static constexpr int swingSubdivisionCount = static_cast<int> (swingSubdivisionValues.size());

    static constexpr std::string_view defaultRate = "16n";
    static constexpr std::string_view defaultGenerationMode = "static";
    static constexpr std::string_view defaultChannelPlaybackMode = "normal";

    // Whole-note fractions. Bound the duration to keep scheduling work and
    // sample offsets finite, including when reading untrusted project files.
    [[nodiscard]] static double fractionBeats (std::string_view rate) noexcept
    {
        const auto slash = rate.find ('/');
        if (slash == rate.npos) return 0.0;
        const auto number = [] (std::string_view digits)
        {
            if (digits.size() > 6) return 0;
            int value = 0;
            for (const char ch : digits)
            {
                if (ch < '0' || ch > '9') return 0;
                value = value * 10 + (ch - '0');
            }
            return value;
        };
        const int numerator = number (rate.substr (0, slash));
        const int denominator = number (rate.substr (slash + 1));
        if (denominator == 0) return 0.0;
        const double beats = 4.0 * numerator / denominator;
        return beats >= 1.0 / 256.0 && beats <= 16.0 ? beats : 0.0;
    }

    [[nodiscard]] static double beatsForRate (std::string_view rate)
    {
        static constexpr std::array<double, 8> beats { 1.0, 2.0 / 3.0, 0.5, 1.0 / 3.0, 0.25, 1.0 / 6.0, 0.125, 1.0 / 12.0 };
        for (size_t i = 0; i < rates.size(); ++i)
            if (rates[i] == rate)
                return beats[i];
        const double custom = fractionBeats (rate);
        return custom > 0.0 ? custom : 0.25;
    }

    [[nodiscard]] static std::string normalizeRate (std::string_view rate)
    {
        for (const auto candidate : rates)
        {
            if (candidate == rate)
                return std::string { candidate };
        }

        if (fractionBeats (rate) > 0.0)
            return std::string { rate };
        return std::string { defaultRate };
    }

    [[nodiscard]] static std::string normalizeChannelPlaybackMode (std::string_view mode)
    {
        const std::string lower (mode);

        if (lower == "r" || lower == "rev" || lower == "reverse")
            return "reverse";

        if (lower == "rp" || lower == "reverse_ping_pong" || lower == "reverse-ping-pong"
            || lower == "reverse_ping-pong" || lower == "rev_ping_pong" || lower == "rev-ping-pong")
            return "reverse_ping_pong";

        if (lower == "p" || lower == "ping" || lower == "ping-pong" || lower == "ping_pong"
            || lower == "b" || lower == "boom" || lower == "boomerang")
            return "ping_pong";

        return std::string { defaultChannelPlaybackMode };
    }
};

} // namespace ksh
