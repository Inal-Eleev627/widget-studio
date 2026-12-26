#pragma once
#include "core/spaces.hpp"
#include <cmath>

namespace studio::nebula {
inline bool enabled(const SpaceSettings& space, double progress) {
    return space.cosmic() && space.ripple && space.blur > 0 && progress > 0;
}

// Transitions run at display cadence. Only the settled gas is limited to 30 Hz.
struct Flow {
    double seconds = 0, pending = 0;
    bool advance(double elapsed, bool active) {
        if (!active) {
            pending = 0;
            return false;
        }
        constexpr double period = 1. / 30;
        seconds = std::fmod(seconds + elapsed, 60.);
        pending += elapsed;
        if (pending < period)
            return false;
        pending = std::fmod(pending, period);
        return true;
    }
};
} // namespace studio::nebula
