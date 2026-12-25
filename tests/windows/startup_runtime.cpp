#include "core/spaces.hpp"
#include <windows.h>

// The editor starts this versioned peer on the private test desktop.
// It owns no tray icon, runtime mutex, settings or user folders.
int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    WNDCLASSW type{};
    type.lpfnWndProc = DefWindowProcW;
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
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        if (message.message == WM_CLOSE || message.message == WM_TIMER)
            break;
        DispatchMessageW(&message);
    }
    DestroyWindow(control);
    return 0;
}
