#include "core/desktop_folder.hpp"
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
bool hidden(const fs::path& p) { return (GetFileAttributesW(p.c_str()) & FILE_ATTRIBUTE_HIDDEN) != 0; }
} // namespace
int main() {
    const auto root = fs::temp_directory_path() / new_space_id();
    if (root.filename().empty() || !fs::create_directory(root))
        return 1;
    const Desktops desktop{root / L"Desktop", root / L"Public"};
    const auto config = root / L"Profile" / L"spaces.ini", local = desktop.personal / L"Games & demos",
               outside = root / L"Work" / L"Notes";
    fs::create_directories(local / L"nested");
    fs::create_directories(outside);
    std::ofstream(local / L"game.url") << "test";
    std::ofstream(outside / L"draft.txt") << "draft";
    auto convert = [&](const auto& path) { return convert_folder(path, desktop, config); };
    check(convert(local) == Conversion::Done, "convert desktop folder");
    auto spaces = load_spaces(config);
    check(spaces.size() == 1 && spaces[0].name == local.filename() && spaces[0].items.size() == 2 &&
              space_folder(spaces[0], config) == local && spaces[0].size == Space{}.size && spaces[0].visible,
          "default space points to the existing folder, no samples");
    check(convert(local) == Conversion::Done && load_spaces(config).size() == 1,
          "repeat conversion is idempotent");
    check(convert(outside) == Conversion::Done && !fs::exists(outside) &&
              fs::exists(desktop.personal / L"Notes/draft.txt"),
          "move external folder");
    fs::create_directories(outside);
    std::ofstream(outside / L"other.txt") << "other";
    check(convert(outside) == Conversion::Collision && fs::exists(outside / L"other.txt") &&
              !fs::exists(desktop.personal / L"Notes/other.txt"),
          "never merge or overwrite");
    check(convert(desktop.personal) == Conversion::Invalid &&
              convert(local / L"game.url") == Conversion::Invalid,
          "reject desktop itself and files");
    std::ofstream(local / L"new.txt") << "live";
    spaces = load_spaces(config);
    check(spaces.size() == 2 && spaces[0].items.size() == 3, "live file discovery");
    {
        FolderVisibility visibility;
        visibility.sync({local});
        check(hidden(local) && !hidden(local / L"game.url"), "hide only the represented icon");
        visibility.sync({});
        check(!hidden(local), "restore on removal");
        visibility.sync({local});
    }
    check(!hidden(local), "restore on shutdown");
    const auto renamed = desktop.personal / L"Renamed";
    {
        FolderVisibility visibility;
        visibility.sync({local});
        fs::rename(local, renamed);
    }
    check(!hidden(renamed), "restore the original directory after an external rename");
    check(!ensure_folder(spaces.front(), config) && !fs::exists(local),
          "do not recreate a missing directory");
    const auto empty = desktop.shared / L"Empty";
    fs::create_directories(empty);
    check(convert(empty) == Conversion::Done && load_spaces(config).back().items.empty(),
          "empty public desktop folder has no sample icons");
    const auto blocked = root / L"blocked";
    std::ofstream(blocked) << "not a directory";
    check(convert_folder(root / L"Work", desktop, blocked / L"settings.ini") == Conversion::SaveFailed &&
              fs::exists(outside / L"other.txt") && !fs::exists(desktop.personal / L"Work"),
          "failed settings write leaves the source intact");
    Spaces full(max_spaces);
    check(save_spaces(full, config) && convert(root / L"Work") == Conversion::Capacity && fs::exists(outside),
          "space limit before move");
    std::ofstream(config, std::ios::trunc) << "invalid";
    check(convert(root / L"Work") == Conversion::SaveFailed && fs::exists(outside),
          "reject unreadable configuration");
    fs::remove_all(root);
    return errors ? 1 : 0;
}
