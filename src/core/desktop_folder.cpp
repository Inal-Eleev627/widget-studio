#include "desktop_folder.hpp"
#include <shlobj.h>
#include <shellapi.h>
#include <wrl/client.h>
#include <algorithm>
namespace studio {
namespace fs = std::filesystem;
namespace {
fs::path known(REFKNOWNFOLDERID id) {
    PWSTR raw = nullptr;
    if (FAILED(SHGetKnownFolderPath(id, KF_FLAG_DONT_VERIFY, nullptr, &raw)))
        return {};
    fs::path result(raw);
    CoTaskMemFree(raw);
    return result;
}
bool same(const fs::path& a, const fs::path& b) { return !b.empty() && !_wcsicmp(a.c_str(), b.c_str()); }
bool contains_path(const fs::path& ancestor, const fs::path& path) {
    auto part = path.begin();
    for (const auto& name : ancestor) {
        if (part == path.end() || _wcsicmp(name.c_str(), part->c_str()))
            return false;
        ++part;
    }
    return true;
}
fs::path volume_root(const fs::path& path) {
    std::wstring name(32768, L'\0');
    if (GetVolumePathNameW(path.c_str(), name.data(), static_cast<DWORD>(name.size())))
        return fs::path(name.c_str());
    return path.root_path();
}
bool move(const fs::path& source, const fs::path& target) {
    // Rename only. A changed mount point must never trigger copy/delete.
    return MoveFileExW(source.c_str(), target.c_str(), MOVEFILE_WRITE_THROUGH) != FALSE;
}
} // namespace
fs::path storage_volume(const fs::path& folder, const fs::path& config) {
    const auto volume = volume_root(folder);
    return same(volume, volume_root(config)) ? fs::path{} : volume;
}
ConfigUpdate::ConfigUpdate() {
    mutex = CreateMutexW(nullptr, FALSE, L"Local\\WidgetStudio.ConfigUpdate");
    if (mutex) {
        const auto status = WaitForSingleObject(mutex, 2000);
        if (status != WAIT_OBJECT_0 && status != WAIT_ABANDONED) {
            CloseHandle(mutex);
            mutex = nullptr;
        }
    }
}
ConfigUpdate::~ConfigUpdate() { release(); }
void ConfigUpdate::release() {
    if (mutex) {
        ReleaseMutex(mutex);
        CloseHandle(mutex);
        mutex = nullptr;
    }
}
Desktops desktop_paths() { return {known(FOLDERID_Desktop), known(FOLDERID_PublicDesktop)}; }
bool Desktops::contains(const fs::path& folder) const {
    return same(folder.parent_path(), personal) || same(folder.parent_path(), shared);
}
namespace {
bool available(const fs::path& path) {
    if (GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES)
        return false;
    return GetLastError() == ERROR_FILE_NOT_FOUND || GetLastError() == ERROR_PATH_NOT_FOUND;
}
bool regular_directory(const fs::path& path) {
    const auto flags = GetFileAttributesW(path.c_str());
    if (flags == INVALID_FILE_ATTRIBUTES || !(flags & FILE_ATTRIBUTE_DIRECTORY) ||
        (flags & FILE_ATTRIBUTE_SYSTEM))
        return false;
    // Cloud-backed folders may be reparse points. Refuse link redirection only.
    if (!(flags & FILE_ATTRIBUTE_REPARSE_POINT))
        return true;
    WIN32_FIND_DATAW data{};
    const auto search = FindFirstFileW(path.c_str(), &data);
    if (search == INVALID_HANDLE_VALUE)
        return false;
    FindClose(search);
    return !IsReparseTagNameSurrogate(data.dwReserved0);
}
bool request_creation(const fs::path& path) {
    using Microsoft::WRL::ComPtr;
    ComPtr<IFileOperation> op;
    ComPtr<IShellItem> parent;
    BOOL cancelled = TRUE;
    // The Shell brokers just this directory creation. The editor stays unelevated.
    return SUCCEEDED(
               CoCreateInstance(CLSID_FileOperation, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&op))) &&
           SUCCEEDED(
               SHCreateItemFromParsingName(path.parent_path().c_str(), nullptr, IID_PPV_ARGS(&parent))) &&
           SUCCEEDED(op->SetOperationFlags(FOF_NOERRORUI | FOFX_EARLYFAILURE | FOFX_SHOWELEVATIONPROMPT)) &&
           SUCCEEDED(op->NewItem(parent.Get(), FILE_ATTRIBUTE_DIRECTORY, path.filename().c_str(), nullptr,
                                 nullptr)) &&
           SUCCEEDED(op->PerformOperations()) && SUCCEEDED(op->GetAnyOperationsAborted(&cancelled)) &&
           !cancelled;
}
bool valid_leaf(const std::wstring& name) {
    if (name.empty() || name.back() == L'.' || name.back() == L' ' ||
        name.find_first_of(L"\\/:*?\"<>|") != std::wstring::npos)
        return false;
    const auto stem = name.substr(0, name.find(L'.'));
    if (!_wcsicmp(stem.c_str(), L"CON") || !_wcsicmp(stem.c_str(), L"PRN") ||
        !_wcsicmp(stem.c_str(), L"AUX") || !_wcsicmp(stem.c_str(), L"NUL"))
        return false;
    return !(stem.size() == 4 &&
             (!_wcsnicmp(stem.c_str(), L"COM", 3) || !_wcsnicmp(stem.c_str(), L"LPT", 3)) &&
             iswdigit(stem.back()));
}
void retarget(Spaces& spaces, const fs::path& from, const fs::path& to) {
    for (auto& space : spaces)
        for (auto& item : space.items) {
            const fs::path path(item.path);
            if (same(path.parent_path(), from))
                item.path = (to / path.filename()).wstring();
        }
}
void notify_move(const fs::path& from, const fs::path& to) {
    // Explorer can miss a rename that crosses folder views. Notify both parents
    // and finish delivery before the short-lived conversion process exits.
    SHChangeNotify(SHCNE_RMDIR, SHCNF_PATHW, from.c_str(), nullptr);
    SHChangeNotify(SHCNE_MKDIR, SHCNF_PATHW, to.c_str(), nullptr);
    SHChangeNotify(SHCNE_UPDATEDIR, SHCNF_PATHW, from.parent_path().c_str(), nullptr);
    SHChangeNotify(SHCNE_UPDATEDIR, SHCNF_PATHW | SHCNF_FLUSH, to.parent_path().c_str(), nullptr);
    const auto desktop = desktop_paths();
    if (desktop.contains(from) || desktop.contains(to))
        refresh_desktop_view();
}
// A duplicate can reference another space's files. Materialize those references
// as shortcuts without moving their targets or replacing a real file.
struct ReferenceLinks {
    std::vector<fs::path> created;
    ~ReferenceLinks() {
        for (const auto& path : created)
            DeleteFileW(path.c_str());
    }
    bool add(const fs::path& path, const fs::path& folder) {
        Microsoft::WRL::ComPtr<IShellLinkW> link;
        Microsoft::WRL::ComPtr<IPersistFile> file;
        if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&link))) ||
            FAILED(link->SetPath(path.c_str())) || FAILED(link.As(&file)))
            return false;
        const auto stem = path.filename().wstring().substr(0, 230);
        auto output = folder / (stem + L".lnk");
        for (int i = 2; !available(output); ++i) {
            if (i > max_items + 1)
                return false;
            output = folder / (stem + L" (" + std::to_wstring(i) + L").lnk");
        }
        const auto temp = folder / (new_space_id() + L".lnk");
        if (!available(temp))
            return false;
        if (FAILED(file->Save(temp.c_str(), TRUE)) || !MoveFileW(temp.c_str(), output.c_str())) {
            DeleteFileW(temp.c_str());
            return false;
        }
        created.push_back(output);
        return true;
    }
};
} // namespace
bool prepare_storage(const fs::path& base, CreateDirectoryRequest request, CreateDirectoryAttempt attempt) {
    if (!base.is_absolute() || base.filename() != L"Spaces")
        return false;
    if (!attempt)
        attempt = [](const fs::path& dir) -> DWORD {
            return CreateDirectoryW(dir.c_str(), nullptr) ? ERROR_SUCCESS : GetLastError();
        };
    if (!request)
        request = request_creation;
    for (const auto& dir : {base.parent_path(), base}) {
        if (regular_directory(dir))
            continue;
        const DWORD error = attempt(dir);
        if (error == ERROR_ACCESS_DENIED || error == ERROR_PRIVILEGE_NOT_HELD ||
            error == ERROR_ELEVATION_REQUIRED) {
            if (!request(dir))
                return false;
        }
        if (!regular_directory(dir))
            return false;
    }
    return true;
}
Conversion convert_folder(const fs::path& input, const Desktops& desktop, const fs::path& config,
                          CreateDirectoryRequest request, CreateDirectoryAttempt attempt) {
    auto source = input.lexically_normal();
    if (source.filename().empty())
        source = source.parent_path();
    const auto volume = storage_volume(source, config);
    const auto base =
        volume.empty() ? config.parent_path() / L"Spaces" : volume / L"WidgetStudio" / L"Spaces";
    if (!source.is_absolute() || source == source.root_path() || !desktop.personal.is_absolute() ||
        !config.is_absolute() || contains_path(source, desktop.personal) ||
        contains_path(source, desktop.shared) || contains_path(source, config) ||
        contains_path(base, source) || contains_path(source, base) ||
        !valid_leaf(source.filename().wstring()) || !regular_directory(source))
        return Conversion::Invalid;
    std::wstring module(32768, L'\0');
    const DWORD length = GetModuleFileNameW(nullptr, module.data(), static_cast<DWORD>(module.size()));
    if (!length || length >= module.size() || contains_path(source, fs::path(module.c_str())))
        return Conversion::Invalid;
    ConfigUpdate guard;
    if (!guard)
        return Conversion::SaveFailed;
    std::error_code ec;
    Spaces spaces;
    const bool had_config = fs::exists(config, ec);
    if (had_config) {
        bool ok = false;
        spaces = load_spaces(config, &ok);
        if (!ok)
            return Conversion::SaveFailed;
    }
    if (ec)
        return Conversion::SaveFailed;
    const auto previous = spaces;
    auto existing = std::find_if(spaces.begin(), spaces.end(),
                                 [&](const auto& s) { return same(source, s.desktop_folder); });
    const bool clear_hidden = existing != spaces.end() && !existing->originally_hidden;
    if (existing == spaces.end()) {
        if (spaces.size() >= max_spaces)
            return Conversion::Capacity;
        if (std::any_of(spaces.begin(), spaces.end(),
                        [&](const auto& s) { return same(s.restore_path, source); }))
            return Conversion::Collision;
        auto& value = spaces.emplace_back();
        value.name = source.filename().wstring();
        if (desktop.contains(source)) {
            value.desktop_folder = source;
            locate_desktop_icon(value);
        }
        existing = spaces.end() - 1;
    }
    existing->desktop_folder.clear();
    existing->originally_hidden = false;
    existing->storage_volume = volume;
    existing->restore_path = source;
    existing->visible = true;
    const auto target = space_folder(*existing, config);
    if (target.empty())
        return Conversion::Invalid;
    if (!prepare_storage(base, request, attempt))
        return Conversion::StorageFailed;
    if (!regular_directory(source))
        return Conversion::Invalid;
    if (!available(target))
        return Conversion::Collision;
    retarget(spaces, source, target);
    // Publish the recovery path before moving any data. Never copy a file list into the record.
    if (!save_spaces(spaces, config))
        return Conversion::SaveFailed;
    if (!move(source, target)) {
        if (had_config ? !save_spaces(previous, config) : !DeleteFileW(config.c_str()))
            return Conversion::Recovery;
        return Conversion::MoveFailed;
    }
    if (clear_hidden) {
        const auto attr = GetFileAttributesW(target.c_str());
        if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_HIDDEN))
            SetFileAttributesW(target.c_str(), attr & ~FILE_ATTRIBUTE_HIDDEN);
    }
    guard.release();
    notify_move(source, target);
    return Conversion::Done;
}
fs::path restore_destination(const Space& space, const Desktops& desktop) {
    if (!space.desktop_folder.empty())
        return desktop.contains(space.desktop_folder) ? space.desktop_folder : fs::path{};
    if (!space.restore_path.empty())
        return space.restore_path;
    if (!valid_leaf(space.name))
        return {};
    return desktop.personal / space.name;
}
static Conversion restore_checked(const std::wstring& id, const Desktops& desktop, const fs::path& config,
                                  const fs::path& expected) {
    ConfigUpdate guard;
    if (!guard)
        return Conversion::SaveFailed;
    bool ok = false;
    auto spaces = load_spaces(config, &ok);
    if (!ok)
        return Conversion::SaveFailed;
    const auto found = std::find_if(spaces.begin(), spaces.end(), [&](const auto& s) { return s.id == id; });
    if (found == spaces.end())
        return Conversion::Invalid;
    const auto source = space_folder(*found, config);
    const auto target = restore_destination(*found, desktop);
    if (!expected.empty() && !same(target, expected))
        return Conversion::Invalid;
    if (source.empty() || !target.is_absolute() || target != target.lexically_normal() ||
        !valid_leaf(target.filename().wstring()) || contains_path(config.parent_path() / L"Spaces", target) ||
        contains_path(target, config))
        return Conversion::Invalid;
    if (!found->desktop_folder.empty()) {
        if (!regular_directory(source))
            return Conversion::Invalid;
        const bool unhide = !found->originally_hidden;
        spaces.erase(found);
        if (!save_spaces(spaces, config))
            return Conversion::SaveFailed;
        const auto attrs = GetFileAttributesW(source.c_str());
        if (unhide && attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_HIDDEN))
            SetFileAttributesW(source.c_str(), attrs & ~FILE_ATTRIBUTE_HIDDEN);
        return Conversion::Done;
    }
    if (contains_path(source.parent_path(), target))
        return Conversion::Invalid;
    if (!available(target))
        return Conversion::Collision;
    if (!ensure_folder(*found, config) || !regular_directory(source) ||
        !regular_directory(source.parent_path()))
        return Conversion::MoveFailed;
    ReferenceLinks links;
    for (const auto& item : found->items)
        if (item.sample < 0 && !managed_item(*found, item, config) && !links.add(item.path, source))
            return Conversion::MoveFailed;
    spaces.erase(found);
    retarget(spaces, source, target);
    if (!move(source, target))
        return available(target) ? Conversion::MoveFailed : Conversion::Recovery;
    if (!save_spaces(spaces, config)) {
        if (!move(target, source)) {
            links.created.clear();
            return Conversion::Recovery;
        }
        return Conversion::SaveFailed;
    }
    links.created.clear();
    guard.release();
    notify_move(source, target);
    return Conversion::Done;
}
Conversion restore_folder(const std::wstring& id, const Desktops& desktop, const fs::path& config) {
    return restore_checked(id, desktop, config, {});
}
const wchar_t* conversion_error(Conversion result) {
    switch (result) {
    case Conversion::Done:
        return nullptr;
    case Conversion::Collision:
        return ui::folder_collision();
    case Conversion::Capacity:
        return ui::space_limit();
    case Conversion::StorageFailed:
        return ui::storage_error();
    case Conversion::MoveFailed:
        return ui::folder_move_error();
    case Conversion::Recovery:
        return ui::folder_recovery();
    case Conversion::SaveFailed:
        return ui::save_error();
    default:
        return ui::folder_invalid();
    }
}
bool confirm_restore(HWND owner, const Space& space) {
    const auto desktop = desktop_paths();
    const auto path = restore_destination(space, desktop);
    if (path.empty()) {
        MessageBoxW(owner, ui::restore_name_error(), ui::restore_folder(), MB_ICONWARNING);
        return false;
    }
    const std::wstring prompt = ui::confirm_restore() + path.wstring();
    if (MessageBoxW(owner, prompt.c_str(), ui::restore_folder(),
                    MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES)
        return false;
    const auto result = restore_checked(space.id, desktop, config_path(), path);
    if (const auto error = conversion_error(result)) {
        auto detail = std::wstring(error) + L"\n\n" + path.wstring();
        if (result == Conversion::Recovery)
            detail += L"\n" + space_folder(space).wstring();
        MessageBoxW(owner, detail.c_str(), ui::restore_folder(), MB_ICONWARNING);
        return false;
    }
    return true;
}
} // namespace studio
