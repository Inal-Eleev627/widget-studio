#pragma once
#include "core/spaces.hpp"
#include <cmath>
#include <chrono>

namespace studio::nebula {
inline bool enabled(const SpaceSettings& space, double progress) {
    return space.cosmic() && space.ripple && space.blur > 0 && progress > 0;
}

// Transitions run at display cadence. Only the settled gas is limited to 30 Hz.
struct Flow {
    static constexpr double period = 1. / 30;
    double seconds = 0, pending = 0;
    std::chrono::steady_clock::time_point due(std::chrono::steady_clock::time_point tick) const {
        return tick + std::chrono::ceil<std::chrono::steady_clock::duration>(
                          std::chrono::duration<double>(period - pending));
    }
    bool advance(double elapsed, bool active) {
        if (!active) {
            pending = 0;
            return false;
        }
        seconds = std::fmod(seconds + elapsed, 60.);
        pending += elapsed;
        if (pending < period)
            return false;
        pending = std::fmod(pending, period);
        return true;
    }
};
} // namespace studio::nebula
