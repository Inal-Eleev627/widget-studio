#pragma once
#include "spaces.hpp"
#include <windows.h>
#include <memory>
namespace studio {
struct Desktops {
    std::filesystem::path personal, shared;
    bool contains(const std::filesystem::path& folder) const;
};
Desktops desktop_paths();
void locate_desktop_icon(Space& space);
class ConfigUpdate {
    HANDLE mutex = nullptr;

  public:
    ConfigUpdate();
    ConfigUpdate(const ConfigUpdate&) = delete;
    ConfigUpdate& operator=(const ConfigUpdate&) = delete;
    ~ConfigUpdate();
    explicit operator bool() const { return mutex != nullptr; }
};
enum class Conversion { Done, Invalid, Collision, Capacity, MoveFailed, SaveFailed, LeftOnDesktop };
Conversion convert_folder(const std::filesystem::path& source, const Desktops& desktop,
                          const std::filesystem::path& config);
class FolderVisibility {
    struct Icon;
    std::vector<std::unique_ptr<Icon>> hidden;

  public:
    FolderVisibility();
    void sync(const std::vector<std::filesystem::path>& folders);
    ~FolderVisibility();
};
} // namespace studio
