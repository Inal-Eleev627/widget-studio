#include "core/monitor_shell.hpp"
#include <objbase.h>
#include <cstdio>
#include <set>
#include <algorithm>
#include <stdexcept>

namespace {
void require(bool condition, const char* message) {
    if (!condition)
        throw std::runtime_error(message);
}
}
int main() {
    const HRESULT initialized = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    try {
        using namespace studio::monitors;
        require(restore({}).empty(), "empty restoration has no effects");
        const auto connected = screens();
        require(!connected.empty(), "enumerate active desktop displays");
        std::set<std::wstring> devices;
        for (const auto& screen : connected) {
            require(!screen.id.empty() && devices.insert(screen.id).second, "unique physical display identity");
            require(screen.number > 0 && screen.dpi > 0, "display ordinal and DPI available");
            require(screen.work.right > screen.work.left && screen.work.bottom > screen.work.top,
                    "positive physical work area");
        }
        std::vector<Entry> first, second;
        bool automatic = false, secondAutomatic = false;
        if (!capture(first, automatic)) {
            std::puts("SKIP: Explorer desktop view is unavailable; display checks passed.");
        } else {
            require(capture(second, secondAutomatic), "repeat read-only desktop capture");
            std::set<std::wstring> identities;
            for (const auto& icon : first) {
                require(!icon.id.empty() && identities.insert(icon.id).second, "unambiguous item identities");
                require(!icon.name.empty() && icon.size.cx > 0 && icon.size.cy > 0,
                        "icon label footprint available");
            }
            // An unknown ID must never fall back to a path or display name.
            Entry unknown{};
            unknown.id = L"widget-studio-test:missing-item";
            unknown.point = {0, 0};
            unknown.size = {1, 1};
            require(restore({unknown}).empty(), "unknown icon is not moved");
            std::vector<Entry> after;
            require(capture(after, secondAutomatic), "capture after rejected restore");
            for (const auto& icon : second) {
                const auto found = std::find_if(after.begin(), after.end(), [&](const auto& item) {
                    return item.id == icon.id;
                });
                require(found != after.end() && found->point.x == icon.point.x &&
                        found->point.y == icon.point.y, "rejected request preserves desktop positions");
            }
        }
        if (SUCCEEDED(initialized))
            CoUninitialize();
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        if (SUCCEEDED(initialized))
            CoUninitialize();
        return 1;
    }
}
