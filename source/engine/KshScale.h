#pragma once

#include "KshTypes.h"
#include <cmath>
#include <nlohmann/json.hpp>
#include <optional>

namespace ksh
{
    struct RowOutput
    {
        int note;
        bool controller;
        int ccNumber;
        int ccChannel;

        static RowOutput from (const Channel& row) { return { row.note, row.controller, row.ccNumber, row.ccChannel }; }
        bool operator== (const RowOutput&) const = default;
    };

    using ScaleMapping = std::array<RowOutput, Constants::maxChannels>;

    inline ScaleMapping captureScale (const std::array<Channel, Constants::maxChannels>& channels)
    {
        ScaleMapping mapping;
        std::transform (channels.begin(), channels.end(), mapping.begin(), RowOutput::from);
        return mapping;
    }

    using ScalePitches = std::array<int, Constants::maxChannels>;

    inline ScaleMapping applyFactoryScale (ScaleMapping mapping, const ScalePitches& pitches, bool fixed, int channelCount)
    {
        int shift = 0;
        if (!fixed)
        {
            constexpr int octaveSize = 12;
            constexpr int base = Constants::defaultChannelNotes.front();
            int totalDifference = 0, noteRows = 0;
            for (int row = 0; row < channelCount; ++row)
            {
                const auto index = static_cast<size_t> (row);
                if (!mapping[index].controller)
                {
                    totalDifference += mapping[index].note - (base + pitches[index]);
                    ++noteRows;
                }
            }
            // Keep the voicing intact and minimize movement across the project’s note rows.
            const auto [lowest, highest] = std::minmax_element (pitches.begin(), pitches.end());
            const auto nearest = std::lround (static_cast<double> (totalDifference) / (std::max (1, noteRows) * octaveSize));
            shift = base + std::clamp (static_cast<int> (nearest), -(base + *lowest) / octaveSize,
                                        (127 - base - *highest) / octaveSize) * octaveSize;
        }
        for (size_t i = 0; i < mapping.size(); ++i)
            if (!mapping[i].controller && pitches[i] >= 0)
                mapping[i].note = pitches[i] + shift;
        return mapping;
    }

    inline nlohmann::json scaleRowsToJson (const ScaleMapping& mapping)
    {
        auto rows = nlohmann::json::array();
        for (const auto& row : mapping)
            rows.push_back ({ row.note, row.controller, row.ccNumber, row.ccChannel });
        return rows;
    }

    inline std::optional<ScaleMapping> parseScaleRows (const nlohmann::json& rows)
    {
        if (!rows.is_array() || rows.size() != Constants::maxChannels)
            return std::nullopt;

        ScaleMapping mapping;
        const auto inRange = [] (const auto& value, int minimum, int maximum)
        {
            return value.is_number_integer() && value >= minimum && value <= maximum;
        };
        for (size_t index = 0; index < mapping.size(); ++index)
        {
            const auto& row = rows[index];
            if (!row.is_array() || row.size() != 4 || !inRange (row[0], 0, 127) || !row[1].is_boolean()
                || !inRange (row[2], 0, 127) || !inRange (row[3], 1, 16))
                return std::nullopt;
            mapping[index] = { row[0].get<int>(), row[1].get<bool>(), row[2].get<int>(), row[3].get<int>() };
        }
        return mapping;
    }
}
