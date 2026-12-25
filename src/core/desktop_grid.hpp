#pragma once
#include <windows.h>

namespace studio {
struct DesktopGrid {
    POINT origin{}; // Bottom center of any icon image in screen pixels.
    POINT step{};
};
DesktopGrid desktop_grid(RECT work, UINT dpi);
} // namespace studio
