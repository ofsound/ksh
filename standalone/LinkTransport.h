#pragma once
#include <cstdint>

namespace ksh
{
    // Link can deliver a new Start with the same playing flag after a local
    // project reset or a Stop/Start pair between audio callbacks.
    struct LinkTransport
    {
        bool observe (bool joining, bool enabled, bool playing, std::int64_t time) noexcept
        {
            const bool changed = !joining && enabled && synced
                              && (playing != lastPlaying || time != lastTime);
            synced = enabled;
            remember (playing, time);
            return changed;
        }

        void remember (bool playing, std::int64_t time) noexcept
        {
            lastPlaying = playing;
            lastTime = time;
        }

    private:
        bool synced = false, lastPlaying = false;
        std::int64_t lastTime = 0;
    };
}
