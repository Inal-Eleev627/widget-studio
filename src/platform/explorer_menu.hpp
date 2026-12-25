#pragma once

namespace studio {
// Register classic Explorer commands for the current user and current UI language.
bool install_explorer_menu();
// Remove only the two Widget Studio directory commands for the current user.
bool remove_explorer_menu();
} // namespace studio
