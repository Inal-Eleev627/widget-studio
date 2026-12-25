#include "core/desktop_folder.hpp"
#include <ole2.h>
#include <shlobj.h>
#include <fstream>
#include <cstdio>

namespace fs = std::filesystem;
using namespace studio;
namespace {
int errors = 0;
// Listen only for explicit Shell updates. A filesystem watcher could hide a
// missing notification by independently discovering a rename.
struct DirectoryUpdates {
    static constexpr UINT changed = WM_APP + 103;
    HWND window = nullptr;
    PIDLIST_ABSOLUTE folder;
    ULONG cookie = 0;
    bool updated = false;
    static LRESULT CALLBACK receive(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        if (msg != changed)
            return DefWindowProcW(hwnd, msg, wp, lp);
        auto self = reinterpret_cast<DirectoryUpdates*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        PIDLIST_ABSOLUTE* items = nullptr;
        LONG event = 0;
        auto handle =
            SHChangeNotification_Lock(reinterpret_cast<HANDLE>(wp), static_cast<DWORD>(lp), &items, &event);
        if (handle) {
            if ((event & SHCNE_UPDATEDIR) && items && items[0] && ILIsEqual(self->folder, items[0]))
                self->updated = true;
            SHChangeNotification_Unlock(handle);
        }
        return 0;
    }
    explicit DirectoryUpdates(const fs::path& path) : folder(ILCreateFromPathW(path.c_str())) {
        WNDCLASSW cls{};
        cls.lpfnWndProc = receive;
        cls.hInstance = GetModuleHandleW(nullptr);
        cls.lpszClassName = L"WidgetStudioTest.DirectoryUpdates";
        RegisterClassW(&cls);
        window = CreateWindowExW(0, cls.lpszClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr,
                                 cls.hInstance, nullptr);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
        SHChangeNotifyEntry entry{folder, FALSE};
        if (window && folder)
            cookie = SHChangeNotifyRegister(window, SHCNRF_ShellLevel | SHCNRF_NewDelivery, SHCNE_UPDATEDIR,
                                            changed, 1, &entry);
        if (!cookie)
            std::fprintf(stderr, "No shell notification registration: %lu\n", GetLastError());
    }
    ~DirectoryUpdates() {
        if (cookie)
            SHChangeNotifyDeregister(cookie);
        if (window)
            DestroyWindow(window);
        CoTaskMemFree(folder);
    }
    bool received() {
        const auto deadline = GetTickCount64() + 1200;
        while (cookie && !updated) {
            MSG msg{};
            while (PeekMessageW(&msg, window, changed, changed, PM_REMOVE))
                DispatchMessageW(&msg);
            const auto now = GetTickCount64();
            if (updated || now >= deadline)
                break;
            MsgWaitForMultipleObjects(0, nullptr, FALSE, static_cast<DWORD>(deadline - now),
                                      QS_POSTMESSAGE | QS_SENDMESSAGE);
        }
        return updated;
    }
};
void check(bool valid, const char* text) {
    if (!valid) {
        std::fprintf(stderr, "%s\n", text);
        ++errors;
    }
}
// Opt in only on a machine with a running Explorer desktop. Use an empty,
// uniquely named folder and a private settings file, never the active profile.
bool check_live_desktop(const fs::path& root) {
    const auto desktop = desktop_paths();
    const auto config = root / L"Profile" / L"spaces.ini";
    if (!desktop.personal.is_absolute() || !storage_volume(desktop.personal, config).empty())
        return false;
    const auto probe = desktop.personal / (L"WidgetStudioTest-" + root.filename().wstring());
    if (!CreateDirectoryW(probe.c_str(), nullptr))
        return false;
    auto visible = [&](bool expected) {
        Space icon;
        icon.desktop_folder = probe;
        const auto start = GetTickCount64();
        do {
            icon.x = icon.y = -1;
            locate_desktop_icon(icon);
            if ((icon.x != -1 || icon.y != -1) == expected) {
                std::printf("Explorer icon %s after %llu ms\n", expected ? "visible" : "absent",
                            GetTickCount64() - start);
                return true;
            }
            Sleep(40);
        } while (GetTickCount64() - start < 3000);
        return false;
    };
    bool ok = visible(true);
    if (ok && convert_folder(probe, desktop, config) == Conversion::Done) {
        const auto spaces = load_spaces(config);
        ok = !fs::exists(probe) && visible(false);
        if (spaces.size() == 1 && spaces.front().restore_path == probe &&
            restore_folder(spaces.front().id, desktop, config) == Conversion::Done)
            ok = visible(true) && ok;
        else
            ok = false;
    } else {
        ok = false;
    }
    // RemoveDirectory never deletes contents if another process added anything.
    return RemoveDirectoryW(probe.c_str()) && ok;
}
} // namespace
int main(int argc, char** argv) {
    if (FAILED(OleInitialize(nullptr)))
        return 1;
    const auto root = fs::temp_directory_path() / new_space_id();
    if (root.filename().empty() || !fs::create_directory(root))
        return 1;
    if (argc == 2 && std::string(argv[1]) == "--live-desktop") {
        const bool ok = check_live_desktop(root);
        fs::remove(root / L"Profile" / L"spaces.ini");
        fs::remove(root / L"Profile" / L"Spaces");
        fs::remove(root / L"Profile");
        fs::remove(root);
        OleUninitialize();
        return ok ? 0 : 3;
    }
    const Desktops desktop{root / L"Desktop", root / L"Public"};
    const auto config = root / L"Profile" / L"spaces.ini", local = desktop.personal / L"Games & demos",
               outside = root / L"Work" / L"Notes";
    fs::create_directories(local / L"nested");
    fs::create_directories(outside);
    std::ofstream(local / L"game.url") << "test";
    std::ofstream(local / L"nested" / L"old") << "nested";
    std::ofstream(local / L"hidden") << "hidden";
    SetFileAttributesW((local / L"hidden").c_str(), FILE_ATTRIBUTE_HIDDEN);
    std::ofstream(outside / L"draft.txt") << "draft";
    auto convert = [&](const auto& path) { return convert_folder(path, desktop, config); };
    Space other;
    other.storage_volume = storage_volume(L"Q:\\Docs\\Project", L"C:\\Profile\\spaces.ini");
    check(space_folder(other, config) == fs::path(L"Q:\\WidgetStudio\\Spaces") / other.id,
          "separate volume uses its own shared store");
    check(storage_volume(local, config).empty(), "profile and source share the same volume");
    other.storage_volume = root / L"OtherVolume";
    check(ensure_folder(other, config) &&
              fs::is_directory(other.storage_volume / L"WidgetStudio" / L"Spaces" / other.id),
          "create missing hierarchy on demand");
    const auto first = space_folder(other, config);
    other.id = new_space_id();
    check(ensure_folder(other, config) && space_folder(other, config).parent_path() == first.parent_path() &&
              first != space_folder(other, config) && fs::exists(first),
          "siblings reuse storage without sharing files");
    auto restore = [&](const Space& s) { return restore_folder(s.id, desktop, config); };
    const auto protected_store = root / L"Protected" / L"Spaces";
    static int requests = 0;
    auto denied = [](const fs::path&) -> DWORD { return ERROR_ACCESS_DENIED; };
    auto cancel = [](const fs::path&) {
        ++requests;
        return false;
    };
    auto allow = [](const fs::path& dir) {
        ++requests;
        return fs::create_directory(dir);
    };
    check(!prepare_storage(protected_store, cancel, denied) && requests == 1 && !fs::exists(protected_store),
          "request permission after access denied and honor cancellation");
    check(prepare_storage(protected_store, allow, denied) && requests == 3 &&
              fs::is_directory(protected_store),
          "verify both folders after permission granted");
    check(prepare_storage(protected_store, cancel, denied) && requests == 3, "reuse store without prompting");
    check(prepare_storage(root / L"ShellCreated" / L"Spaces", nullptr, denied),
          "Shell creates folders when the normal attempt reports access denied");
    check(!prepare_storage(root / L"Missing" / L"Spaces", allow,
                           [](const fs::path&) -> DWORD { return ERROR_DISK_FULL; }) &&
              requests == 3,
          "no permission request on unrelated errors");
    check(convert_folder(local, desktop, config, cancel, denied) == Conversion::StorageFailed &&
              requests == 4 && fs::exists(local / L"game.url") && !fs::exists(config),
          "cancel leaves source and configuration untouched");
    {
        DirectoryUpdates updates(desktop.personal);
        check(convert_folder(local, desktop, config, allow, denied) == Conversion::Done && requests == 6,
              "continue conversion after storage creation is authorized");
        check(updates.received(), "refresh desktop after removing the folder icon");
    }
    auto spaces = load_spaces(config);
    if (spaces.size() != 1)
        return 2;
    const auto storage = space_folder(spaces.front(), config);
    check(!fs::exists(local) && fs::exists(storage / L"game.url") && fs::exists(storage / L"hidden") &&
              spaces.front().name == local.filename() && spaces.front().items.size() == 2 &&
              spaces.front().size == Space{}.size && spaces.front().visible &&
              spaces.front().restore_path == local,
          "default space owns the directory including hidden files");
    check(GetPrivateProfileIntW(L"space.0", L"items", 999, config.c_str()) == 0, "no persisted inventory");
    check(convert(storage) == Conversion::Invalid && convert(desktop.personal) == Conversion::Invalid &&
              convert(storage / L"game.url") == Conversion::Invalid,
          "reject storage, desktop itself and files");
    fs::remove(storage / L"game.url");
    std::ofstream(storage / L"new.txt") << "live";
    fs::create_directory(local);
    std::ofstream(local / L"existing") << "different";
    check(restore(spaces.front()) == Conversion::Collision && fs::exists(storage / L"new.txt") &&
              fs::exists(local / L"existing") && load_spaces(config).size() == 1,
          "conflict never merges or overwrites");
    fs::rename(local, desktop.personal / L"Other");
    spaces.front().name = L"Different title";
    check(save_spaces(spaces, config), "save different widget name");
    HANDLE lock = CreateFileW(config.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                              OPEN_EXISTING, 0, nullptr);
    check(lock != INVALID_HANDLE_VALUE && restore(spaces.front()) == Conversion::SaveFailed &&
              !fs::exists(local) && fs::exists(storage / L"new.txt"),
          "failed configuration commit restores storage");
    CloseHandle(lock);
    {
        DirectoryUpdates updates(desktop.personal);
        check(restore(spaces.front()) == Conversion::Done && !fs::exists(storage) &&
                  fs::exists(local / L"new.txt") && !fs::exists(local / L"game.url") &&
                  fs::exists(local / L"hidden") && fs::exists(local / L"nested" / L"old") &&
                  load_spaces(config).empty(),
              "restore live contents and remove record");
        check(updates.received(), "refresh desktop after restoring the folder icon");
    }
    check(restore(spaces.front()) == Conversion::Invalid, "reject stale restore");
    HANDLE in_use = CreateFileW(outside.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                                OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    check(in_use != INVALID_HANDLE_VALUE && convert(outside) == Conversion::MoveFailed &&
              load_spaces(config).empty() && fs::exists(outside / L"draft.txt"),
          "locked source rolls settings back");
    CloseHandle(in_use);
    check(convert(outside) == Conversion::Done && !fs::exists(outside) &&
              !fs::exists(desktop.personal / L"Notes"),
          "move external folder directly to storage");
    spaces = load_spaces(config);
    check(spaces.size() == 1 && restore(spaces.front()) == Conversion::Done &&
              fs::exists(outside / L"draft.txt"),
          "original location for external folder");
    Space manual;
    manual.name = L"Manual";
    check(ensure_folder(manual, config) && save_spaces({manual}, config), "manual setup");
    const auto managed = space_folder(manual, config);
    std::ofstream(managed / L"project.txt") << "contents";
    check(restore(manual) == Conversion::Done && fs::exists(desktop.personal / L"Manual" / L"project.txt") &&
              !fs::exists(managed) && load_spaces(config).empty(),
          "manual space becomes a desktop folder");
    Space duplicate;
    duplicate.name = L"References";
    check(add_file(duplicate, outside.wstring()) && save_spaces({duplicate}, config) &&
              restore(duplicate) == Conversion::Done &&
              fs::is_regular_file(desktop.personal / L"References" / L"Notes.lnk") &&
              fs::exists(outside / L"draft.txt"),
          "external references become shortcuts without moving originals");
    manual.name = L"..\\escape";
    check(save_spaces({manual}, config) && restore(manual) == Conversion::Invalid &&
              !fs::exists(root / L"escape"),
          "invalid widget names cannot escape the desktop");
    const auto empty = desktop.shared / L"Empty";
    fs::create_directories(empty);
    Space legacy;
    legacy.desktop_folder = empty;
    legacy.name = L"Legacy";
    legacy.tint = 3;
    check(save_spaces({legacy}, config) && convert(empty) == Conversion::Done && !fs::exists(empty),
          "upgrade previous binding");
    spaces = load_spaces(config);
    check(spaces.size() == 1 && spaces[0].id == legacy.id && spaces[0].tint == 3 && spaces[0].items.empty() &&
              restore(legacy) == Conversion::Done && fs::is_directory(empty),
          "preserve existing space and public folder");
    const auto blocked = root / L"blocked";
    std::ofstream(blocked) << "not a directory";
    check(convert_folder(root / L"Work", desktop, blocked / L"settings.ini") == Conversion::StorageFailed &&
              fs::exists(outside / L"draft.txt"),
          "failed storage creation leaves the source intact");
    Spaces full(16);
    check(save_spaces(full, config) && convert(root / L"Work") == Conversion::Done && !fs::exists(outside),
          "conversion adds a seventeenth space");
    spaces = load_spaces(config);
    check(spaces.size() == 17 && restore(spaces.back()) == Conversion::Done &&
              fs::exists(outside / L"draft.txt") && load_spaces(config) == full,
          "seventeenth folder restores without changing the others");
    std::ofstream(config, std::ios::trunc) << "invalid";
    check(convert(root / L"Work") == Conversion::SaveFailed && fs::exists(outside),
          "reject unreadable configuration");
    fs::remove_all(root);
    OleUninitialize();
    return errors ? 1 : 0;
}
