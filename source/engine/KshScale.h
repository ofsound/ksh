#pragma once

#include "KshTypes.h"
#include <cmath>
#include <nlohmann/json.hpp>
#include <optional>

namespace ksh
{
    struct TrackOutput
    {
        int note;
        bool controller;
        int ccNumber;
        int ccChannel;

        static TrackOutput from (const Channel& track) { return { track.note, track.controller, track.ccNumber, track.ccChannel }; }
        bool operator== (const TrackOutput&) const = default;
    };

    using ScaleMapping = std::array<TrackOutput, Constants::maxChannels>;

    inline ScaleMapping captureScale (const std::array<Channel, Constants::maxChannels>& channels)
    {
        ScaleMapping mapping;
        std::transform (channels.begin(), channels.end(), mapping.begin(), TrackOutput::from);
        return mapping;
    }

    using ScalePitches = std::array<int, Constants::maxChannels>;

    struct FactoryScale
    {
        const char* label;
        ScalePitches pitches;
        bool fixed = false;
    };
    inline constexpr std::array factoryScales {
        FactoryScale { "Chromatic", { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15 } },
        FactoryScale { "Ruismaker", { 49, 51, 54, 56, 58, 61, 63, 66, -1, -1, -1, -1, -1, -1, -1, -1 }, true },
        FactoryScale { "Major", { 0, 2, 4, 5, 7, 9, 11, 12, 14, 16, 17, 19, 21, 23, 24, 26 } },
        FactoryScale { "Natural minor", { 0, 2, 3, 5, 7, 8, 10, 12, 14, 15, 17, 19, 20, 22, 24, 26 } },
        FactoryScale { "Dorian", { 0, 2, 3, 5, 7, 9, 10, 12, 14, 15, 17, 19, 21, 22, 24, 26 } },
        FactoryScale { "Mixolydian", { 0, 2, 4, 5, 7, 9, 10, 12, 14, 16, 17, 19, 21, 22, 24, 26 } },
        FactoryScale { "Major pentatonic", { 0, 2, 4, 7, 9, 12, 14, 16, 19, 21, 24, 26, 28, 31, 33, 36 } },
        FactoryScale { "Minor pentatonic", { 0, 3, 5, 7, 10, 12, 15, 17, 19, 22, 24, 27, 29, 31, 34, 36 } },
        FactoryScale { "Whole tone", { 0, 2, 4, 6, 8, 10, 12, 14, 16, 18, 20, 22, 24, 26, 28, 30 } },
    };

    inline int snapTune (float semitones, const ScalePitches& pitches)
    {
        const int octave = static_cast<int> (std::floor (semitones / 12.0f)) * 12;
        int nearest = octave;
        for (int pitch : pitches)
        {
            if (pitch > 12) break;
            if (std::abs (semitones - static_cast<float> (octave + pitch)) <= std::abs (semitones - static_cast<float> (nearest)))
                nearest = octave + pitch;
        }
        return nearest;
    }


    inline ScaleMapping applyFactoryScale (ScaleMapping mapping, const ScalePitches& pitches, bool fixed, int channelCount)
    {
        int shift = 0;
        if (!fixed)
        {
            constexpr int octaveSize = 12;
            constexpr int base = Constants::defaultChannelNotes.front();
            int totalDifference = 0, noteTracks = 0;
            for (int track = 0; track < channelCount; ++track)
            {
                const auto index = static_cast<size_t> (track);
                if (!mapping[index].controller)
                {
                    totalDifference += mapping[index].note - (base + pitches[index]);
                    ++noteTracks;
                }
            }
            // Keep the voicing intact and minimize movement across the project’s note tracks.
            const auto [lowest, highest] = std::minmax_element (pitches.begin(), pitches.end());
            const auto nearest = std::lround (static_cast<double> (totalDifference) / (std::max (1, noteTracks) * octaveSize));
            shift = base + std::clamp (static_cast<int> (nearest), -(base + *lowest) / octaveSize,
                                        (127 - base - *highest) / octaveSize) * octaveSize;
        }
        for (size_t i = 0; i < mapping.size(); ++i)
            if (!mapping[i].controller && pitches[i] >= 0)
                mapping[i].note = pitches[i] + shift;
        return mapping;
    }

    inline nlohmann::json scaleTracksToJson (const ScaleMapping& mapping)
    {
        auto tracks = nlohmann::json::array();
        for (const auto& track : mapping)
            tracks.push_back ({ track.note, track.controller, track.ccNumber, track.ccChannel });
        return tracks;
    }

    inline std::optional<ScaleMapping> parseScaleTracks (const nlohmann::json& tracks)
    {
        if (!tracks.is_array() || tracks.size() != Constants::maxChannels)
            return std::nullopt;

        ScaleMapping mapping;
        const auto inRange = [] (const auto& value, int minimum, int maximum)
        {
            return value.is_number_integer() && value >= minimum && value <= maximum;
        };
        for (size_t index = 0; index < mapping.size(); ++index)
        {
            const auto& track = tracks[index];
            if (!track.is_array() || track.size() != 4 || !inRange (track[0], 0, 127) || !track[1].is_boolean()
                || !inRange (track[2], 0, 127) || !inRange (track[3], 1, 16))
                return std::nullopt;
            mapping[index] = { track[0].get<int>(), track[1].get<bool>(), track[2].get<int>(), track[3].get<int>() };
        }
        return mapping;
    }
}
