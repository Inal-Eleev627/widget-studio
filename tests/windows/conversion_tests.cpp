#include "core/desktop_folder.hpp"
#include <ole2.h>
#include <fstream>
#include <cstdio>

namespace fs = std::filesystem;
using namespace studio;
namespace {
int errors = 0;
void check(bool valid, const char* text) {
    if (!valid) {
        std::fprintf(stderr, "%s\n", text);
        ++errors;
    }
}
} // namespace
int main() {
    if (FAILED(OleInitialize(nullptr)))
        return 1;
    const auto root = fs::temp_directory_path() / new_space_id();
    if (root.filename().empty() || !fs::create_directory(root))
        return 1;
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
    check(convert_folder(local, desktop, config, allow, denied) == Conversion::Done && requests == 6,
          "continue conversion after storage creation is authorized");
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
    check(restore(spaces.front()) == Conversion::Done && !fs::exists(storage) &&
              fs::exists(local / L"new.txt") && !fs::exists(local / L"game.url") &&
              fs::exists(local / L"hidden") && fs::exists(local / L"nested" / L"old") &&
              load_spaces(config).empty(),
          "restore live contents and remove record");
    check(restore(spaces.front()) == Conversion::Invalid, "reject stale restore");
    HANDLE in_use = CreateFileW(outside.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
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
    Spaces full(max_spaces);
    check(save_spaces(full, config) && convert(root / L"Work") == Conversion::Capacity && fs::exists(outside),
          "space limit before move");
    std::ofstream(config, std::ios::trunc) << "invalid";
    check(convert(root / L"Work") == Conversion::SaveFailed && fs::exists(outside),
          "reject unreadable configuration");
    fs::remove_all(root);
    OleUninitialize();
    return errors ? 1 : 0;
}
