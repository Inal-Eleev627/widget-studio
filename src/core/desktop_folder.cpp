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
bool move(const fs::path& source, const fs::path& target) {
    if (MoveFileW(source.c_str(), target.c_str()))
        return true;
    if (GetLastError() != ERROR_NOT_SAME_DEVICE)
        return false;
    // Explorer handles cross-volume directory transfers and cancellation.
    using Microsoft::WRL::ComPtr;
    ComPtr<IFileOperation> op;
    ComPtr<IShellItem> from, to;
    BOOL cancelled = TRUE;
    return SUCCEEDED(
               CoCreateInstance(CLSID_FileOperation, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&op))) &&
           SUCCEEDED(SHCreateItemFromParsingName(source.c_str(), nullptr, IID_PPV_ARGS(&from))) &&
           SUCCEEDED(SHCreateItemFromParsingName(target.parent_path().c_str(), nullptr, IID_PPV_ARGS(&to))) &&
           SUCCEEDED(op->SetOperationFlags(FOFX_EARLYFAILURE | FOF_NOERRORUI)) &&
           SUCCEEDED(op->MoveItem(from.Get(), to.Get(), target.filename().c_str(), nullptr)) &&
           SUCCEEDED(op->PerformOperations()) && SUCCEEDED(op->GetAnyOperationsAborted(&cancelled)) &&
           !cancelled && GetFileAttributesW(source.c_str()) == INVALID_FILE_ATTRIBUTES &&
           GetFileAttributesW(target.c_str()) != INVALID_FILE_ATTRIBUTES;
}
} // namespace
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
ConfigUpdate::~ConfigUpdate() {
    if (mutex) {
        ReleaseMutex(mutex);
        CloseHandle(mutex);
    }
}
Desktops desktop_paths() { return {known(FOLDERID_Desktop), known(FOLDERID_PublicDesktop)}; }
bool Desktops::contains(const fs::path& folder) const {
    return same(folder.parent_path(), personal) || same(folder.parent_path(), shared);
}
Conversion convert_folder(const fs::path& input, const Desktops& desktop, const fs::path& config) {
    auto source = input.lexically_normal();
    if (source.filename().empty())
        source = source.parent_path();
    if (!source.is_absolute() || source == source.root_path() || !desktop.personal.is_absolute() ||
        !config.is_absolute() || contains_path(source, desktop.personal) ||
        contains_path(source, desktop.shared) || contains_path(source, config) ||
        contains_path(config.parent_path() / L"Spaces", source))
        return Conversion::Invalid;
    const DWORD flags = GetFileAttributesW(source.c_str());
    if (flags == INVALID_FILE_ATTRIBUTES || !(flags & FILE_ATTRIBUTE_DIRECTORY) ||
        (flags & FILE_ATTRIBUTE_SYSTEM))
        return Conversion::Invalid;
    const bool relocate = !desktop.contains(source);
    if (relocate) {
        std::wstring module(32768, L'\0');
        const DWORD length = GetModuleFileNameW(nullptr, module.data(), static_cast<DWORD>(module.size()));
        if (!length || length >= module.size() || contains_path(source, fs::path(module.c_str())))
            return Conversion::Invalid;
        // Cloud-backed folders may be reparse points. Refuse link redirection only.
        if (flags & FILE_ATTRIBUTE_REPARSE_POINT) {
            WIN32_FIND_DATAW data{};
            const auto search = FindFirstFileW(source.c_str(), &data);
            if (search == INVALID_HANDLE_VALUE)
                return Conversion::Invalid;
            FindClose(search);
            if (IsReparseTagNameSurrogate(data.dwReserved0))
                return Conversion::Invalid;
        }
    }
    const fs::path target = relocate ? desktop.personal / source.filename() : source;
    ConfigUpdate guard;
    if (!guard)
        return Conversion::SaveFailed;
    std::error_code ec;
    Spaces spaces;
    if (fs::exists(config, ec)) {
        bool ok = false;
        spaces = load_spaces(config, &ok);
        if (!ok)
            return Conversion::SaveFailed;
    }
    if (ec)
        return Conversion::SaveFailed;
    if (relocate && (fs::exists(target, ec) || ec))
        return Conversion::Collision;
    for (auto& space : spaces) {
        if (!same(space.desktop_folder, target))
            continue;
        if (relocate)
            return Conversion::Collision;
        space.visible = true;
        return save_spaces(spaces, config) ? Conversion::Done : Conversion::SaveFailed;
    }
    if (spaces.size() >= max_spaces)
        return Conversion::Capacity;
    Space space;
    space.name = source.filename().wstring();
    space.desktop_folder = target;
    space.originally_hidden = (flags & FILE_ATTRIBUTE_HIDDEN) != 0;
    if (!relocate)
        locate_desktop_icon(space);
    spaces.push_back(std::move(space));
    if (relocate && !move(source, target))
        return Conversion::MoveFailed;
    if (!save_spaces(spaces, config)) {
        if (relocate && !move(target, source))
            return Conversion::LeftOnDesktop;
        return Conversion::SaveFailed;
    }
    if (relocate)
        SHChangeNotify(SHCNE_RENAMEFOLDER, SHCNF_PATHW | SHCNF_FLUSHNOWAIT, source.c_str(), target.c_str());
    return Conversion::Done;
}
// Keep a share-delete handle so restoration follows the directory across a rename.
struct FolderVisibility::Icon {
    fs::path path;
    HANDLE handle;
    bool changed = false;
    explicit Icon(const fs::path& value)
        : path(value),
          handle(CreateFileW(path.c_str(), FILE_READ_ATTRIBUTES | FILE_WRITE_ATTRIBUTES,
                             FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                             FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr)) {
        if (handle != INVALID_HANDLE_VALUE)
            changed = update(true);
    }
    bool update(bool hide) const {
        FILE_BASIC_INFO info{};
        if (!GetFileInformationByHandleEx(handle, FileBasicInfo, &info, sizeof(info)) ||
            !(info.FileAttributes & FILE_ATTRIBUTE_DIRECTORY))
            return false;
        FILE_BASIC_INFO next{};
        next.FileAttributes =
            hide ? info.FileAttributes | FILE_ATTRIBUTE_HIDDEN : info.FileAttributes & ~FILE_ATTRIBUTE_HIDDEN;
        if (next.FileAttributes == info.FileAttributes)
            return true;
        if (!SetFileInformationByHandle(handle, FileBasicInfo, &next, sizeof(next)))
            return false;
        SHChangeNotify(SHCNE_UPDATEITEM, SHCNF_PATHW | SHCNF_FLUSHNOWAIT, path.c_str(), nullptr);
        return true;
    }
    ~Icon() {
        if (changed)
            update(false);
        if (handle != INVALID_HANDLE_VALUE)
            CloseHandle(handle);
    }
};
FolderVisibility::FolderVisibility() = default;
FolderVisibility::~FolderVisibility() = default;
void FolderVisibility::sync(const std::vector<fs::path>& folders) {
    std::erase_if(hidden, [&](const auto& icon) {
        return std::find(folders.begin(), folders.end(), icon->path) == folders.end();
    });
    for (const auto& path : folders) {
        if (std::any_of(hidden.begin(), hidden.end(), [&](const auto& icon) { return icon->path == path; }))
            continue;
        auto icon = std::make_unique<Icon>(path);
        if (icon->changed)
            hidden.push_back(std::move(icon));
    }
}
} // namespace studio
