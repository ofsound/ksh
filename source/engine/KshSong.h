#pragma once

#include "KshTypes.h"
#include <nlohmann/json.hpp>
#include <optional>

namespace ksh
{
struct Song
{
    struct Block
    {
        int source = 0;
        int quarters = 4;
        bool operator== (const Block&) const = default;
        int steps (int length) const { return std::max (1, (length * quarters + 2) / 4); }
    };
    static constexpr int capacity = 512;
    std::array<Block, capacity> blocks {};
    int count = 0;
    bool enabled = false;
    bool operator== (const Song&) const = default;

    nlohmann::json json() const
    {
        auto list = nlohmann::json::array();
        for (int i = 0; i < count; ++i)
        {
            const auto& block = blocks[static_cast<size_t> (i)];
            list.push_back ({ block.source, block.quarters });
        }
        return { { "enabled", enabled }, { "blocks", std::move (list) } };
    }

    static std::optional<Song> parse (const nlohmann::json& data)
    {
        if (!data.contains ("enabled") || !data["enabled"].is_boolean() || !data.contains ("blocks")
            || !data["blocks"].is_array() || data["blocks"].size() > capacity)
            return {};
        Song song;
        for (const auto& item : data["blocks"])
        {
            if (!item.is_array() || item.size() != 2 || !item[0].is_number_integer() || !item[1].is_number_integer()
                || item[0] < 0 || item[0] >= Constants::sourceCount || item[1] < 1 || item[1] > 64)
                return {};
            song.blocks[static_cast<size_t> (song.count++)] = { item[0].get<int>(), item[1].get<int>() };
        }
        song.enabled = song.count > 0 && data["enabled"].get<bool>();
        return song;
    }
};

// Derived only when publishing the playback snapshot.
struct SongTimeline
{
    std::array<int, Song::capacity> ends {};
    struct Position { int block, source, step, remaining; };

    void build (const Song& song, const std::array<SourceSettings, Constants::sourceCount>& settings)
    {
        int total = 0;
        for (int i = 0; i < song.count; ++i)
        {
            const auto& b = song.blocks[static_cast<size_t> (i)];
            total += b.steps (settings[static_cast<size_t> (b.source)].stepCount);
            ends[static_cast<size_t> (i)] = total;
        }
    }

    Position at (const Song& song, int step) const
    {
        if (song.count == 0) return { -1, -1, 0, 0 };
        const int total = ends[static_cast<size_t> (song.count - 1)];
        if (total <= 0) return { -1, -1, 0, 0 };
        const int offset = (step % total + total) % total;
        const auto it = std::upper_bound (ends.begin(), ends.begin() + song.count, offset);
        const auto i = static_cast<size_t> (it - ends.begin());
        return { static_cast<int> (i), song.blocks[i].source, offset - (i ? ends[i - 1] : 0), *it - offset };
    }
};
}
