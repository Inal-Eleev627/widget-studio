#include "runtime/file_tooltip.hpp"
#include <iostream>

namespace {
LRESULT CALLBACK host_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    auto* tip = reinterpret_cast<studio::FileTooltip*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (tip && message == WM_NOTIFY)
        tip->shown(*reinterpret_cast<const NMHDR*>(lparam));
    if (tip && message == studio::FileTooltip::ready) {
        tip->update(window);
        return 0;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

int exercise(HWND host, const wchar_t* exe) {
    studio::FileTooltip tip;
    SetWindowLongPtrW(host, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&tip));
    POINT point{};
    GetCursorPos(&point);
    ScreenToClient(host, &point);
    const auto focus = GetFocus();
    studio::Item item{L"Widget & Runtime.exe", exe, -1};
    tip.hover(host, point, item);
    HWND popup = FindWindowExW(nullptr, nullptr, TOOLTIPS_CLASSW, nullptr);
    if (!popup || IsWindowVisible(popup))
        return 3;
    const auto deadline = GetTickCount64() + 5000;
    bool displayed = false;
    while (GetTickCount64() < deadline) {
        MSG msg{};
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (IsWindowVisible(popup)) {
            wchar_t buffer[4096]{};
            GetWindowTextW(popup, buffer, static_cast<int>(std::size(buffer)));
            const std::wstring text(buffer);
            if (text.starts_with(item.name + L"\r\n") && text.find(L"Widget Studio") != text.npos) {
                displayed = true;
                break;
            }
        }
        MsgWaitForMultipleObjectsEx(0, nullptr, 20, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
    }
    if (!displayed || GetFocus() != focus) {
        std::cerr << "Shell details missing or focus changed, visible=" << IsWindowVisible(popup)
                  << " text length=" << GetWindowTextLengthW(popup) << '\n';
        return 4;
    }
    // Supersede an active request before the UI thread consumes its response.
    const studio::Item missing{L"Unavailable & offline", item.path + L".missing", -1};
    tip.hover(host, point, missing);
    tip.hover(host, point, item);
    tip.shown(NMHDR{popup, 1, TTN_SHOW});
    tip.hover(host, point, missing);
    tip.update(host);
    TOOLINFOW tool{sizeof(tool)};
    tool.hwnd = host;
    tool.uId = 1;
    wchar_t buffer[4096]{};
    tool.lpszText = buffer;
    SendMessageW(popup, TTM_GETTEXTW, std::size(buffer), reinterpret_cast<LPARAM>(&tool));
    if (missing.name != buffer)
        return 8;
    tip.dismiss(host);
    SetWindowLongPtrW(host, GWLP_USERDATA, 0);
    return SendMessageW(popup, TTM_GETTOOLCOUNT, 0, 0) ? 5 : 0;
}
} // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc != 2)
        return 1;
    // Keep the real pointer and user windows untouched.
    const auto original = GetThreadDesktop(GetCurrentThreadId());
    auto name = L"WidgetTooltip-" + std::to_wstring(GetCurrentProcessId());
    auto desktop = CreateDesktopW(name.c_str(), nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    if (!desktop || !SetThreadDesktop(desktop))
        return 2;
    WNDCLASSW type{};
    type.lpfnWndProc = host_proc;
    type.lpszClassName = L"WidgetStudio.TooltipTest";
    type.hInstance = GetModuleHandleW(nullptr);
    if (!RegisterClassW(&type))
        return 6;
    const int width = GetSystemMetrics(SM_CXVIRTUALSCREEN), height = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    auto parent = CreateWindowExW(WS_EX_NOACTIVATE, L"STATIC", L"", WS_POPUP | WS_VISIBLE,
                                  GetSystemMetrics(SM_XVIRTUALSCREEN), GetSystemMetrics(SM_YVIRTUALSCREEN),
                                  width, height, nullptr, nullptr, type.hInstance, nullptr);
    auto host = CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP, type.lpszClassName, L"", WS_CHILD | WS_VISIBLE,
                                0, 0, width, height, parent, nullptr, type.hInstance, nullptr);
    if (!host)
        return 7;
    const int result = exercise(host, argv[1]);
    DestroyWindow(parent);
    SetThreadDesktop(original);
    CloseDesktop(desktop);
    return result;
}
