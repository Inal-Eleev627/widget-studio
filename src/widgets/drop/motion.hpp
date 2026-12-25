#pragma once

#include <chrono>

namespace studio::drop {

class Motion final {
public:
    using Seconds = std::chrono::duration<double>;

    void set_expanded(bool expanded) noexcept;
    [[nodiscard]] bool needs_frame() const noexcept;
    [[nodiscard]] double progress() const noexcept { return progress_; }

    // True also on the last changed frame, even when the next frame is not needed.
    [[nodiscard]] bool advance(Seconds elapsed) noexcept;

private:
    double progress_ = 0.0;
    bool expanded_ = false;
};

} // namespace studio::drop
