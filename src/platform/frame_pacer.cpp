#include "frame_pacer.hpp"

#include <algorithm>
#include <chrono>
#include <vector>

namespace studio {
namespace {
double seconds() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
double refresh_rate(HMONITOR monitor) {
    MONITORINFOEXW info{};
    info.cbSize = sizeof(info);
    if (!GetMonitorInfoW(monitor, &info))
        return 60;
    UINT32 path_count = 0, mode_count = 0;
    if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &path_count, &mode_count) == ERROR_SUCCESS) {
        std::vector<DISPLAYCONFIG_PATH_INFO> paths(path_count);
        std::vector<DISPLAYCONFIG_MODE_INFO> modes(mode_count);
        if (QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &path_count, paths.data(), &mode_count, modes.data(),
                               nullptr) == ERROR_SUCCESS) {
            for (UINT32 i = 0; i < path_count; ++i) {
                const auto& path = paths[i];
                DISPLAYCONFIG_SOURCE_DEVICE_NAME source{};
                source.header = {DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME, sizeof(source),
                                 path.sourceInfo.adapterId, path.sourceInfo.id};
                if (DisplayConfigGetDeviceInfo(&source.header) == ERROR_SUCCESS &&
                    !_wcsicmp(source.viewGdiDeviceName, info.szDevice) &&
                    path.targetInfo.refreshRate.Denominator && path.targetInfo.refreshRate.Numerator)
                    return static_cast<double>(path.targetInfo.refreshRate.Numerator) /
                           path.targetInfo.refreshRate.Denominator;
            }
        }
    }
    DEVMODEW mode{};
    mode.dmSize = sizeof(mode);
    if (EnumDisplaySettingsExW(info.szDevice, ENUM_CURRENT_SETTINGS, &mode, 0) && mode.dmDisplayFrequency > 1)
        return mode.dmDisplayFrequency;
    return 60;
}
} // namespace

FramePacer::~FramePacer() {
    stop();
    if (wait_)
        CloseThreadpoolWait(wait_);
    if (timer_)
        CloseHandle(timer_);
}
void CALLBACK FramePacer::ready(PTP_CALLBACK_INSTANCE, void* context, PTP_WAIT, TP_WAIT_RESULT) {
    const auto* self = static_cast<FramePacer*>(context);
    PostMessageW(self->window_, animation_frame, 0, 0);
}
bool FramePacer::start(HWND window) {
    if (active_)
        return true;
    window_ = window;
    if (!timer_) {
        // CREATE_WAITABLE_TIMER_HIGH_RESOLUTION is available on Windows 10 1803 and newer.
        timer_ = CreateWaitableTimerExW(nullptr, nullptr, 0x00000002, TIMER_ALL_ACCESS);
        if (!timer_)
            timer_ = CreateWaitableTimerExW(nullptr, nullptr, 0, TIMER_ALL_ACCESS);
        if (timer_)
            wait_ = CreateThreadpoolWait(ready, this, nullptr);
    }
    fallback_ = !timer_ || !wait_;
    active_ = true;
    if (!monitor_ || monitor_ != MonitorFromWindow(window_, MONITOR_DEFAULTTONEAREST))
        refresh();
    else
        cadence_.reset(seconds(), rate_);
    arm();
    return active_;
}
void FramePacer::stop() {
    active_ = false;
    if (window_)
        KillTimer(window_, animation_frame);
    if (wait_) {
        SetThreadpoolWait(wait_, nullptr, nullptr);
        WaitForThreadpoolWaitCallbacks(wait_, TRUE);
    }
    if (timer_)
        CancelWaitableTimer(timer_);
    // Drop a wake-up posted before cancellation, including when a transition is restarted.
    MSG message{};
    if (window_)
        while (PeekMessageW(&message, window_, animation_frame, animation_frame, PM_REMOVE)) {}
}
void FramePacer::refresh() {
    if (!active_) {
        monitor_ = nullptr;
        return;
    }
    monitor_ = MonitorFromWindow(window_, MONITOR_DEFAULTTONEAREST);
    rate_ = refresh_rate(monitor_);
    cadence_.reset(seconds(), rate_);
}
void FramePacer::schedule() {
    if (!active_)
        return;
    if (monitor_ != MonitorFromWindow(window_, MONITOR_DEFAULTTONEAREST))
        refresh();
    else
        cadence_.advance(seconds());
    arm();
}
void FramePacer::arm() {
    if (fallback_) {
        active_ = SetTimer(window_, animation_frame, 16, nullptr) != 0;
        return;
    }
    LARGE_INTEGER due{};
    due.QuadPart = -std::max<LONGLONG>(1, static_cast<LONGLONG>((cadence_.next() - seconds()) * 1e7));
    if (!SetWaitableTimer(timer_, &due, 0, nullptr, nullptr, FALSE)) {
        fallback_ = true;
        active_ = SetTimer(window_, animation_frame, 16, nullptr) != 0;
        return;
    }
    SetThreadpoolWait(wait_, timer_, nullptr);
}
} // namespace studio
