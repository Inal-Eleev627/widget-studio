#pragma once
#include "core/spaces.hpp"
#include <windows.h>
#include <commctrl.h>
#include <condition_variable>
#include <mutex>
#include <thread>

namespace studio {
// One native tool and at most one waiting Shell query for the entire desktop.
class FileTooltip {
  public:
    static constexpr UINT ready = WM_APP + 87;
    ~FileTooltip();
    void hover(HWND window, POINT point, const Item& item);
    void dismiss(HWND window);
    void shown(const NMHDR& notification);
    void update(HWND window);

  private:
    HWND popup = nullptr;
    TOOLINFOW tool{sizeof(tool)};
    std::wstring name, path;
    bool requested = false;
    std::mutex mutex;
    std::condition_variable_any wake;
    unsigned long long generation = 0;
    HWND destination = nullptr;
    std::wstring pending, details;
    std::jthread worker;
    void run(std::stop_token stop);
};
} // namespace studio
