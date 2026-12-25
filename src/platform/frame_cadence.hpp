#pragma once

#include <cmath>

namespace studio {

// Monotonic seconds are supplied by the caller; this policy does not poll a clock.
class FrameCadence final {
public:
    void reset(double now, double refresh) noexcept {
        period_ = 1.0 / (std::isfinite(refresh) && refresh >= 1 && refresh <= 1000 ? refresh : 60.0);
        next_ = now + period_;
    }
    void advance(double now) noexcept {
        next_ += period_;
        if (next_ <= now)
            next_ += (std::floor((now - next_) / period_) + 1) * period_;
        if (next_ <= now)
            next_ = now + period_; // Guard rounding at a missed-frame boundary.
    }
    [[nodiscard]] double next() const noexcept { return next_; }

private:
    double period_ = 1.0 / 60;
    double next_ = 0;
};

} // namespace studio
