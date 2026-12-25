#include "widgets/drop/motion.hpp"

#include <chrono>
#include <cmath>

namespace studio::drop {
namespace {

using namespace std::chrono_literals;
constexpr Motion::Seconds open_duration{840ms};
constexpr Motion::Seconds close_duration{672ms};

} // namespace

void Motion::set_expanded(bool expanded) noexcept {
    expanded_ = expanded;
}

bool Motion::needs_frame() const noexcept {
    return expanded_ ? progress_ < 1.0 : progress_ > 0.0;
}

bool Motion::advance(Seconds elapsed) noexcept {
    if (!needs_frame() || !(elapsed > Seconds::zero())) {
        return false;
    }

    const double target = expanded_ ? 1.0 : 0.0;
    const double delta = elapsed / (expanded_ ? open_duration : close_duration);
    // Accumulation error must not cost an extra wake-up at the endpoint.
    constexpr double tolerance = 1e-12;
    if (delta + tolerance >= std::abs(target - progress_)) {
        progress_ = target;
    } else {
        progress_ += expanded_ ? delta : -delta;
    }
    return true;
}

} // namespace studio::drop
