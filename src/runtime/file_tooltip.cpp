#include "file_tooltip.hpp"
#include "core/shell_ops.hpp"
#include <utility>

namespace studio {
FileTooltip::~FileTooltip() {
    if (popup)
        DestroyWindow(popup);
}

void FileTooltip::dismiss(HWND window) {
    if (!window || tool.hwnd != window)
        return;
    {
        std::lock_guard lock(mutex);
        ++generation;
        destination = nullptr;
        pending.clear();
        details.clear();
    }
    SendMessageW(popup, TTM_DELTOOLW, 0, reinterpret_cast<LPARAM>(&tool));
    tool.hwnd = nullptr;
    requested = false;
}

void FileTooltip::hover(HWND window, POINT point, const Item& item) {
    if (item.sample >= 0 || item.path.empty()) {
        dismiss(window);
        return;
    }
    if (!popup) {
        INITCOMMONCONTROLSEX init{sizeof(init), ICC_BAR_CLASSES};
        InitCommonControlsEx(&init);
        popup = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE, TOOLTIPS_CLASSW, nullptr,
                                WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX, 0, 0, 0, 0, nullptr,
                                nullptr, GetModuleHandleW(nullptr), nullptr);
        if (!popup)
            return;
    }
    if (tool.hwnd != window || path != item.path || name != item.name) {
        dismiss(tool.hwnd);
        name = item.name;
        path = item.path;
        tool.hwnd = window;
        tool.uId = 1;
        tool.uFlags = TTF_TRANSPARENT;
        tool.lpszText = name.data();
        // The widget already hit-tests curved outlines, manual positions and scrolled rows.
        GetClientRect(window, &tool.rect);
        SendMessageW(popup, TTM_SETMAXTIPWIDTH, 0, MulDiv(480, GetDpiForWindow(window), 96));
        if (!SendMessageW(popup, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&tool))) {
            tool.hwnd = nullptr;
            return;
        }
    }
    MSG move{window, WM_MOUSEMOVE, 0, MAKELPARAM(point.x, point.y), GetTickCount(), point};
    ClientToScreen(window, &move.pt);
    SendMessageW(popup, TTM_RELAYEVENT, 0, reinterpret_cast<LPARAM>(&move));
}

void FileTooltip::shown(const NMHDR& notification) {
    // Comctl32 owns the hover delay, placement and auto-hide. Avoid I/O during flyovers.
    if (!tool.hwnd || notification.hwndFrom != popup || notification.code != TTN_SHOW || requested)
        return;
    requested = true;
    if (!worker.joinable())
        worker = std::jthread([this](std::stop_token stop) { run(stop); });
    {
        std::lock_guard lock(mutex);
        destination = tool.hwnd;
        pending = path;
    }
    wake.notify_one();
}

void FileTooltip::run(std::stop_token stop) {
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)))
        return;
    while (!stop.stop_requested()) {
        std::unique_lock lock(mutex);
        if (!wake.wait(lock, stop, [&] { return !pending.empty(); }))
            break;
        const auto id = generation;
        auto file = std::exchange(pending, {});
        lock.unlock();
        auto text = shell::info_tip(file);
        lock.lock();
        if (id == generation && !text.empty()) {
            details = std::move(text);
            PostMessageW(destination, ready, 0, 0);
        }
    }
    CoUninitialize();
}

void FileTooltip::update(HWND window) {
    std::wstring text;
    {
        std::lock_guard lock(mutex);
        if (destination != window || details.empty())
            return;
        text = std::exchange(details, {});
    }
    if (text == name)
        return;
    if (!text.starts_with(name + L"\r\n") && !text.starts_with(name + L"\n"))
        text = name + L"\r\n" + text;
    auto changed = tool;
    changed.lpszText = text.data();
    SendMessageW(popup, TTM_UPDATETIPTEXTW, 0, reinterpret_cast<LPARAM>(&changed));
}
} // namespace studio
