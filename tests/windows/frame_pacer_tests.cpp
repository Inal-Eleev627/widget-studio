#include "platform/frame_pacer.hpp"
#include <cstdio>
#include "widgets/nebula/flow.hpp"

namespace {
struct State {
    studio::FramePacer pacer;
    unsigned frames = 0;
    bool settled = false;
    ULONGLONG first = 0, last = 0;
};
LRESULT CALLBACK procedure(HWND window, UINT message, WPARAM wp, LPARAM lp) {
    if (message == WM_NCCREATE)
        SetWindowLongPtrW(window, GWLP_USERDATA,
                          reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams));
    auto* state = reinterpret_cast<State*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (state && (message == studio::animation_frame ||
                  (message == WM_TIMER && wp == studio::animation_frame))) {
        if (state->pacer.active()) {
            ++state->frames;
            if (state->frames == 1)
                state->first = GetTickCount64();
            state->last = GetTickCount64();
            if (state->frames >= (state->settled ? 7u : 3u))
                state->pacer.stop();
            else if (state->settled)
                state->pacer.schedule(studio::nebula::Flow{}.due(std::chrono::steady_clock::now()));
            else
                state->pacer.schedule();
        }
        return 0;
    }
    return DefWindowProcW(window, message, wp, lp);
}
void pump(DWORD duration) {
    const auto until = GetTickCount64() + duration;
    do {
        MSG message{};
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        const auto now = GetTickCount64();
        if (now >= until)
            return;
        MsgWaitForMultipleObjectsEx(0, nullptr, static_cast<DWORD>(until - now), QS_ALLINPUT,
                                    MWMO_INPUTAVAILABLE);
    } while (true);
}
} // namespace
int main() {
    WNDCLASSW type{};
    type.hInstance = GetModuleHandleW(nullptr);
    type.lpfnWndProc = procedure;
    type.lpszClassName = L"WidgetStudio.Test.FramePacer";
    if (!RegisterClassW(&type))
        return 1;
    State first, second;
    HWND a = CreateWindowW(type.lpszClassName, L"", WS_POPUP, 0, 0, 10, 10, nullptr, nullptr,
                           type.hInstance, &first);
    HWND b = CreateWindowW(type.lpszClassName, L"", WS_POPUP, 0, 0, 10, 10, nullptr, nullptr,
                           type.hInstance, &second);
    if (!a || !b || !first.pacer.start(a))
        return 2;
    pump(500);
    if (first.frames != 3 || first.pacer.active() || second.frames || second.pacer.active())
        return 3;
    pump(100);
    if (first.frames != 3)
        return 4;
    first.frames = 0;
    if (!first.pacer.start(a) || !second.pacer.start(b))
        return 5;
    first.pacer.stop();
    pump(500);
    if (first.frames || second.frames != 3 || second.pacer.active())
        return 6;
    first.frames = 0;
    first.settled = true;
    if (!first.pacer.start(a))
        return 7;
    pump(600);
    if (first.frames != 7 || first.last - first.first < 180 || first.pacer.active())
        return 8;
    first.frames = 0;
    first.settled = false;
    if (!first.pacer.start(a))
        return 9;
    first.pacer.schedule(std::chrono::steady_clock::now() + std::chrono::seconds(2));
    if (!first.pacer.resume_transition())
        return 10;
    pump(500);
    if (first.frames != 3 || first.pacer.active())
        return 11;
    DestroyWindow(a);
    DestroyWindow(b);
    std::puts("Frame pacing wakes, stops, restarts and isolates hidden windows.");
}
