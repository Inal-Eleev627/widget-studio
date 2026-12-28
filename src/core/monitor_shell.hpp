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
// Optional view-only omission. Explorer may repopulate these items at any time.
// The caller must journal references before conceal and refresh after recovery.
bool conceal(const std::vector<Entry>& icons);
bool reveal();
}
