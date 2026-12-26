#pragma once

#include "frame_cadence.hpp"
#include <windows.h>
#include <chrono>

namespace studio {

inline constexpr UINT animation_frame = WM_APP + 35;

// One pending wake-up per window. No rendering or window state is touched by the worker.
class FramePacer final {
public:
    FramePacer() = default;
    ~FramePacer();
    FramePacer(const FramePacer&) = delete;
    FramePacer& operator=(const FramePacer&) = delete;
    bool start(HWND window);
    void stop();
    void schedule(std::chrono::steady_clock::time_point earliest = {});
    bool resume_transition();
    void refresh();
    [[nodiscard]] bool active() const noexcept { return active_; }

private:
    static void CALLBACK ready(PTP_CALLBACK_INSTANCE, void*, PTP_WAIT, TP_WAIT_RESULT);
    void arm(double earliest = 0);
    HWND window_ = nullptr;
    HANDLE timer_ = nullptr;
    PTP_WAIT wait_ = nullptr;
    HMONITOR monitor_ = nullptr;
    double rate_ = 60;
    FrameCadence cadence_;
    bool active_ = false, fallback_ = false, delayed_ = false;
};

} // namespace studio
