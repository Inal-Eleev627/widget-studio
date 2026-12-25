#pragma once
#include "spaces.hpp"
#include <windows.h>
namespace studio {
struct Desktops {
    std::filesystem::path personal, shared;
    bool contains(const std::filesystem::path& folder) const;
};
Desktops desktop_paths();
std::filesystem::path storage_volume(const std::filesystem::path& folder,
                                     const std::filesystem::path& config);
void locate_desktop_icon(Space& space);
void refresh_desktop_view();
class ConfigUpdate {
    HANDLE mutex = nullptr;

  public:
    ConfigUpdate();
    ConfigUpdate(const ConfigUpdate&) = delete;
    ConfigUpdate& operator=(const ConfigUpdate&) = delete;
    ~ConfigUpdate();
    void release();
    explicit operator bool() const { return mutex != nullptr; }
};
using CreateDirectoryRequest = bool (*)(const std::filesystem::path&);
using CreateDirectoryAttempt = DWORD (*)(const std::filesystem::path&);
bool prepare_storage(const std::filesystem::path& base, CreateDirectoryRequest request = nullptr,
                     CreateDirectoryAttempt attempt = nullptr);
enum class Conversion { Done, Invalid, Collision, MoveFailed, SaveFailed, StorageFailed, Recovery };
Conversion convert_folder(const std::filesystem::path& source, const Desktops& desktop,
                          const std::filesystem::path& config, CreateDirectoryRequest request = nullptr,
                          CreateDirectoryAttempt attempt = nullptr);
std::filesystem::path restore_destination(const SpaceSettings& space, const Desktops& desktop);
Conversion restore_folder(const std::wstring& id, const Desktops& desktop,
                          const std::filesystem::path& config);
bool confirm_restore(HWND owner, const SpaceSettings& space);
const wchar_t* conversion_error(Conversion result);
} // namespace studio
