#include "core/spaces.hpp"
#include <windows.h>

static LRESULT CALLBACK control_proc(HWND window, UINT message, WPARAM wp, LPARAM lp) {
    // The upgrade sends WM_CLOSE synchronously. It never enters the posted queue.
    if (message == WM_CLOSE || message == WM_TIMER) {
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(window, message, wp, lp);
}

// The editor starts this versioned peer on the private test desktop.
// It owns no tray icon, runtime mutex, settings or user folders.
int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    WNDCLASSW type{};
    type.lpfnWndProc = control_proc;
    type.hInstance = instance;
    type.lpszClassName = studio::runtime_class;
    if (!RegisterClassW(&type))
        return 1;
    HWND control =
        CreateWindowW(type.lpszClassName, L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, instance, nullptr);
    if (!control)
        return 2;
    MSG message{};
    SetTimer(control, 1, 15000, nullptr);
    while (GetMessageW(&message, nullptr, 0, 0) > 0)
        DispatchMessageW(&message);
    DestroyWindow(control);
    return 0;
}
