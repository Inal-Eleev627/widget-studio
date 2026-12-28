#pragma once
#include "monitor_profiles.hpp"
#include <string>
#include <vector>

namespace studio::monitors {
// Coordinates and footprints are physical screen pixels. Capture is read-only.
std::vector<Screen> screens();
bool capture(std::vector<Entry>& icons, bool& autoArrange);
// Changes positions only, preserving selection, files, and desktop settings.
// Only identities whose positions were read back successfully are returned.
std::vector<std::wstring> restore(const std::vector<Entry>& targets);
// Recover an interrupted view-only operation from older builds.
bool reveal();
}
