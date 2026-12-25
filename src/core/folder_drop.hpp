#pragma once
#include "spaces.hpp"
#include <windows.h>
#include <functional>

namespace studio {
inline constexpr UINT folder_change = WM_APP + 77;
class FolderWatch {
    ULONG cookie = 0;
    std::wstring id;

  public:
    FolderWatch() = default;
    FolderWatch(const FolderWatch&) = delete;
    FolderWatch& operator=(const FolderWatch&) = delete;
    ~FolderWatch() { reset(); }
    void watch(HWND window, const Space& space);
    void reset();
    static void receive(WPARAM, LPARAM);
};
class FolderDrop {
    struct Target;
    Target* target = nullptr;

  public:
    FolderDrop() = default;
    FolderDrop(const FolderDrop&) = delete;
    FolderDrop& operator=(const FolderDrop&) = delete;
    ~FolderDrop() { detach(); }
    bool attach(HWND window, std::function<Space*()> destination, std::function<void()> changed,
                std::function<bool(POINT)> hover = {}, std::function<void()> leave = {},
                std::function<bool()> before_drop = {});
    void detach();
    bool active() const;
};
} // namespace studio
