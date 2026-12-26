#include "core/spaces.hpp"
#include "core/shape_presets.hpp"
#include <windows.h>
#include <fstream>
#include <iostream>

namespace {
int failures = 0;
void check(bool value, const char* message) {
    if (!value) {
        std::cerr << message << '\n';
        ++failures;
    }
}

void check_peer_notifications() {
    // FindWindow must never route test notifications to a running copy of Widget Studio.
    const auto original = GetThreadDesktop(GetCurrentThreadId());
    const auto name = L"WidgetStudioPeers-" + std::to_wstring(GetCurrentProcessId());
    const auto desktop = CreateDesktopW(name.c_str(), nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    if (!desktop || !SetThreadDesktop(desktop)) {
        check(false, "isolate peer windows");
        if (desktop)
            CloseDesktop(desktop);
        return;
    }
    for (bool runtime : {true, false}) {
        WNDCLASSW type{};
        type.lpfnWndProc = DefWindowProcW;
        type.hInstance = GetModuleHandleW(nullptr);
        type.lpszClassName = runtime ? studio::runtime_class : studio::studio_class;
        check(RegisterClassW(&type) != 0, "register peer control");
        const HWND peer = CreateWindowExW(0, type.lpszClassName, L"", 0, 0, 0, 0, 0, nullptr, nullptr,
                                          type.hInstance, nullptr);
        check(peer && studio::launch_peer(runtime), "notify existing hidden peer");
        const UINT id = runtime ? studio::reload_message : studio::raise_message;
        MSG message{};
        check(peer && PeekMessageW(&message, peer, id, id, PM_REMOVE),
              runtime ? "runtime receives reload" : "editor receives raise");
        DestroyWindow(peer);
        UnregisterClassW(type.lpszClassName, type.hInstance);
    }
    check(SetThreadDesktop(original) != FALSE, "restore test desktop");
    CloseDesktop(desktop);
}
} // namespace
int main() {
    check_peer_notifications();
    auto spaces = studio::defaults();
    check(spaces.size() == 3, "three defaults");
    check(spaces[0].name == L"Студия" && spaces[0].items.size() == 9, "starter set");
    check(spaces[1].tint == 2 && spaces[2].tint == 3, "default tints");
    check(std::none_of(spaces.begin(), spaces.end(), [](const auto& space) { return space.cosmic(); }),
          "existing spaces use the drop style by default");
    for (int i = 0; i < 9; ++i) {
        const auto& item = spaces[0].items[static_cast<std::size_t>(i)];
        check(item.sample == i && item.path.empty(), "safe sample");
        check(!studio::open_item(item), "samples cannot launch");
    }
    auto directory = std::filesystem::temp_directory_path() /
                     (L"WidgetStudioTests-" + std::to_wstring(GetCurrentProcessId()));
    std::filesystem::create_directories(directory);
    const auto config = directory / L"spaces.ini";
    const auto preferences = directory / L"ui.ini";
    check(!studio::ui::load_language(preferences), "default Russian");
    check(studio::ui::save_language(preferences, true) && studio::ui::load_language(preferences),
          "restore English");
    check(!std::filesystem::exists(config), "language never applies drafts");
    check(studio::ui::save_language(preferences, false) && !studio::ui::load_language(preferences),
          "restore Russian");
    for (size_t i = 0; i < studio::shape_presets.size(); ++i) {
        auto presets = studio::defaults();
        const auto closed = studio::shape_presets[i];
        const auto open = studio::shape_presets[(i + 1) % studio::shape_presets.size()];
        presets[0].closed_shape = studio::make_shape_preset(closed);
        presets[0].open_shape = studio::make_shape_preset(open);
        const auto preset_config = directory / L"presets.ini";
        check(studio::save_spaces(presets, preset_config), "save independent pose presets");
        const auto loaded = studio::load_spaces(preset_config);
        check(studio::selected_shape_preset(loaded[0].closed_shape) == closed &&
                  studio::selected_shape_preset(loaded[0].open_shape) == open,
              "preset selection in both poses survives settings restart");
    }
    check(studio::load_spaces(config).size() == 3, "missing config defaults");
    {
        const auto nebula_config = directory / L"nebula-presets.ini";
        auto presets = studio::defaults();
        constexpr const wchar_t* ids[] = {L"classic", L"butterfly", L"helix", L"catseye",
                                           L"hourglass", L"crab"};
        check(presets[0].closed_nebula == studio::NebulaPreset::Classic &&
                  presets[0].open_nebula == studio::NebulaPreset::Classic,
              "new spaces use classic nebula presets in both poses");
        for (size_t i = 0; i < std::size(ids); ++i) {
            const auto open = (i + 1) % std::size(ids);
            presets[0].closed_nebula = static_cast<studio::NebulaPreset>(i);
            presets[0].open_nebula = static_cast<studio::NebulaPreset>(open);
            for (auto style : {studio::SpaceStyle::Nebula, studio::SpaceStyle::Drop,
                               studio::SpaceStyle::Nova, studio::SpaceStyle::Eclipse}) {
                presets[0].style = style;
                presets[0].closed_shape = studio::Shape::infinity();
                presets[0].open_shape = studio::Shape{};
                check(studio::save_spaces(presets, nebula_config) &&
                          studio::load_spaces(nebula_config) == presets,
                      "independent nebula presets survive every style and shape");
                wchar_t closed_id[32]{}, open_id[32]{};
                GetPrivateProfileStringW(L"space.0", L"closedNebula", L"", closed_id,
                                         static_cast<DWORD>(std::size(closed_id)), nebula_config.c_str());
                GetPrivateProfileStringW(L"space.0", L"openNebula", L"", open_id,
                                         static_cast<DWORD>(std::size(open_id)), nebula_config.c_str());
                check(std::wstring_view(closed_id) == ids[i] && std::wstring_view(open_id) == ids[open],
                      "nebula presets use stable lowercase string ids");
            }
        }
        presets[0].style = studio::SpaceStyle::Nebula;
        presets[0].closed_nebula = studio::NebulaPreset::Butterfly;
        presets[0].open_nebula = studio::NebulaPreset::Helix;
        for (const auto* key : {L"closedNebula", L"openNebula"}) {
            for (const auto* value : {static_cast<const wchar_t*>(nullptr), L"unknown", L"2"}) {
                check(studio::save_spaces(presets, nebula_config) &&
                          WritePrivateProfileStringW(L"space.0", key, value, nebula_config.c_str()),
                      "simulate missing or unknown nebula preset");
                auto expected = presets;
                if (std::wstring_view(key) == L"closedNebula")
                    expected[0].closed_nebula = studio::NebulaPreset::Classic;
                else
                    expected[0].open_nebula = studio::NebulaPreset::Classic;
                bool loaded = false;
                check(studio::load_spaces(nebula_config, &loaded) == expected && loaded,
                      "missing or unknown nebula id defaults only its pose to classic");
            }
        }
        for (auto invalid : {static_cast<studio::NebulaPreset>(-1), static_cast<studio::NebulaPreset>(6)}) {
            presets[0].closed_nebula = invalid;
            check(!studio::save_spaces(presets, nebula_config), "reject invalid closed nebula preset");
            presets[0].closed_nebula = studio::NebulaPreset::Butterfly;
            presets[0].open_nebula = invalid;
            check(!studio::save_spaces(presets, nebula_config), "reject invalid open nebula preset");
            presets[0].open_nebula = studio::NebulaPreset::Helix;
        }
    }
    {
        const auto styles_config = directory / L"styles.ini";
        auto styles = studio::defaults();
        styles[1].style = studio::SpaceStyle::Nebula;
        styles[1].closed_shape = studio::Shape::infinity();
        styles[1].ripple = false;
        styles[2].style = studio::SpaceStyle::Nova;
        styles[2].open_shape = studio::Shape::infinity();
        check(studio::save_spaces(styles, styles_config) &&
                  studio::load_spaces(styles_config) == styles,
              "independent cosmic styles and inward flow survive save and reload");
        check(WritePrivateProfileStringW(L"space.1", L"style", nullptr, styles_config.c_str()),
              "simulate legacy nebula space");
        auto legacy_styles = studio::load_spaces(styles_config);
        check(legacy_styles[1].style == studio::SpaceStyle::Nebula && !legacy_styles[1].ripple &&
                  legacy_styles[2].style == studio::SpaceStyle::Nova &&
                  legacy_styles[1].items == styles[1].items && legacy_styles[1].id == styles[1].id,
              "legacy nebula key preserves contents, identity and motion setting");
        check(WritePrivateProfileStringW(L"space.1", L"nebula", nullptr, styles_config.c_str()) &&
                  studio::load_spaces(styles_config)[1].style == studio::SpaceStyle::Drop,
              "legacy space without either style key defaults to drop");
        for (auto style : {studio::SpaceStyle::Drop, studio::SpaceStyle::Nebula,
                           studio::SpaceStyle::Nova, studio::SpaceStyle::Eclipse}) {
            styles[1].style = style;
            check(studio::save_spaces(styles, styles_config) &&
                      studio::load_spaces(styles_config) == styles,
                  "each style round trips without changing the space");
            check(styles[1].cosmic() == (style != studio::SpaceStyle::Drop),
                  "all cosmic styles share behavior");
        }
        check(WritePrivateProfileStringW(L"space.1", L"style", L"drop", styles_config.c_str()) &&
                  WritePrivateProfileStringW(L"space.1", L"nebula", L"1", styles_config.c_str()) &&
                  studio::load_spaces(styles_config)[1].style == studio::SpaceStyle::Drop,
              "explicit drop style takes precedence over legacy nebula key");
        bool valid_style = true;
        check(WritePrivateProfileStringW(L"space.1", L"style", L"unknown", styles_config.c_str()),
              "simulate invalid stored style");
        studio::load_spaces(styles_config, &valid_style);
        check(!valid_style, "reject invalid stored style");
        styles[1].style = static_cast<studio::SpaceStyle>(-1);
        check(!studio::save_spaces(styles, styles_config), "reject negative style value");
        styles[1].style = static_cast<studio::SpaceStyle>(4);
        check(!studio::save_spaces(styles, styles_config), "reject unknown style value");
    }
    {
        studio::Space sorted;
        const auto base = studio::space_folder(sorted, config);
        std::filesystem::create_directories(base);
        std::ofstream(base / L"a10.txt") << "123";
        std::ofstream(base / L"a2.txt") << "1";
        const auto sorted_config = directory / L"sorted.ini";
        check(studio::save_spaces({sorted}, sorted_config) &&
                  WritePrivateProfileStringW(L"space.0", L"sortBy", L"1", sorted_config.c_str()),
              "configure natural order");
        sorted = studio::load_spaces(sorted_config).at(0);
        check(sorted.items.size() == 2 && sorted.items[0].path == (base / L"a2.txt").wstring(),
              "natural name sort");
        sorted.items.front().placement = {150, 220, true};
        studio::sort_items(sorted, studio::SortBy::Size, true);
        check(sorted.items.front().path == (base / L"a10.txt").wstring() &&
                  sorted.items.back().placement == studio::Placement{},
              "sort clears manual layout");
        std::ofstream(base / L"b.bin") << "123456";
        check(studio::refresh_folder(sorted, sorted_config) &&
                  sorted.items.front().path == (base / L"b.bin").wstring(),
              "new files join the sorted list");
        check(studio::save_spaces({sorted}, sorted_config) &&
                  studio::load_spaces(sorted_config).at(0) == sorted,
              "sort direction persists");
        std::ofstream(base / L"a2.txt") << "123456789";
        check(studio::refresh_folder(sorted, sorted_config) &&
                  sorted.items.front().path == (base / L"a2.txt").wstring(),
              "size updates reorder existing files");
        studio::sort_items(sorted, studio::SortBy::Type, false);
        check(sorted.items.front().path == (base / L"b.bin").wstring(), "extension sort");
        std::filesystem::last_write_time(base / L"a10.txt", std::filesystem::file_time_type::clock::now() -
                                                                std::chrono::hours(2));
        studio::sort_items(sorted, studio::SortBy::Modified, false);
        check(sorted.items.front().path == (base / L"a10.txt").wstring(), "date sort");
        std::filesystem::create_directory(base / L"z");
        studio::refresh_folder(sorted, sorted_config);
        check(sorted.items.front().path == (base / L"z").wstring(), "folders first");
    }
    check(studio::save_spaces({}, config) && studio::load_spaces(config).empty(),
          "deleting the last space persists");
    spaces[0].name = L"  Тест 漢字 = [\"цитата\"]  ";
    spaces[0].icon_mode = studio::IconMode::Large;
    spaces[0].size = 365;
    spaces[0].closed_title.visible = true;
    check(!spaces[0].title_below && !spaces[0].snap_to_grid, "preserve free placement by default");
    check(!spaces[0].position_locked && !spaces[0].open_on_click, "default to unlocked hover interaction");
    spaces[0].position_locked = true;
    spaces[1].open_on_click = true;
    spaces[0].title_below = spaces[0].snap_to_grid = true;
    spaces[0].closed_title.x = 64;
    spaces[0].open_title.visible = false;
    spaces[0].open_title.font = L"Arial";
    spaces[0].closed_shape.radii.fill(.723481f);
    spaces[0].open_shape.radii.fill(.5123f);
    spaces[0].expanded_size = 987;
    spaces[0].custom_rgb = 0x38A751;
    spaces[0].x = -2048;
    spaces[0].y = 120;
    spaces[0].visible = false;
    check(studio::save_spaces(spaces, config), "save");
    auto restored = studio::load_spaces(config);
    check(restored[0].position_locked && !restored[0].open_on_click &&
              !restored[1].position_locked && restored[1].open_on_click, "independent space interaction flags");
    check(restored[0].title_below && restored[0].snap_to_grid && !restored[1].snap_to_grid,
          "desktop options persist per space");
    check(restored.front().icon_mode == studio::IconMode::Large, "icon sizing round trip");
    check(restored.front().custom_rgb == 0x38A751, "custom water color round trip");
    check(restored[0].open_shape == spaces[0].open_shape &&
              restored[0].closed_shape == spaces[0].closed_shape,
          "both shapes persisted");
    check(restored[0].closed_title == spaces[0].closed_title &&
              restored[0].open_title == spaces[0].open_title,
          "independent title visibility and style");
    check(restored[0].name == spaces[0].name && restored[0].size == 365 && restored[0].expanded_size == 987 &&
              restored[0].x == -2048 && !restored[0].visible,
          "round trip");
    spaces[0].size = 0;
    check(!studio::save_spaces(spaces, config), "reject invalid size");
    check(studio::load_spaces(config)[0].size == 365, "failed save preserves existing");
    const auto file = directory / L"пример.txt";
    {
        std::ofstream output(file);
        output << "user data";
    }
    auto space = studio::defaults()[0];
    check(!studio::add_file(space, L"https://example.com"), "reject URL");
    check(!studio::add_file(space, (directory / L"missing").wstring()), "reject missing target");
    check(space.items.size() == 9, "invalid addition preserves demos");
    check(studio::add_file(space, file.wstring()), "add real file");
    check(space.items.size() == 1 && space.items[0].sample == -1, "replace demo group");
    check(!studio::add_file(space, file.wstring()), "reject duplicate");
    check(studio::add_file(space, directory.wstring()), "add folder");
    check(std::filesystem::exists(file), "preserve user target");
    check(studio::save_spaces({space}, config), "save real targets");
    restored = studio::load_spaces(config);
    check(restored.size() == 1 && restored[0].items.size() == 2 &&
              restored[0].items[0].path == file.wstring(),
          "restore real targets");
    check(restored.front().id == space.id, "stable identity");
    check(WritePrivateProfileStringW(L"space.0", L"id", nullptr, config.c_str()) != FALSE,
          "simulate version one without id");
    auto legacy = studio::load_spaces(config);
    check(legacy[0].id == studio::load_spaces(config)[0].id && std::filesystem::exists(file),
          "migration is stable and non-destructive");
    auto& migrated = legacy.front();
    check(studio::ensure_folder(migrated, config), "create storage");
    const auto folder = studio::space_folder(migrated, config);
    const auto url = folder / L"Battlerite.url";
    {
        std::ofstream stream(url);
        stream << "[InternetShortcut]\r\nURL=https://example.invalid/\r\n";
    }
    check(studio::refresh_folder(migrated, config) && migrated.items.size() == 3, "discover a new disk item");
    check(migrated.items.back().name == L"Battlerite" &&
              studio::managed_item(migrated, migrated.items.back(), config),
          "Windows URL caption");
    check(!studio::managed_item(migrated, migrated.items.front(), config), "legacy item remains external");
    migrated.name = L"Renamed";
    check(studio::save_spaces(legacy, config) &&
              studio::space_folder(studio::load_spaces(config)[0], config) == folder,
          "rename keeps directory");
    migrated.items.back().placement = {173, 382, false};
    const auto bytes = std::filesystem::file_size(url);
    const auto modified = std::filesystem::last_write_time(url);
    check(studio::save_spaces(legacy, config) && studio::load_spaces(config)[0].items == migrated.items,
          "manual shortcut location survives folder discovery");
    auto positioned = migrated;
    positioned.open_shape.radii.fill(.5f);
    positioned.items.back().placement = {200, 300, false};
    const auto position_config = directory / L"placement.ini";
    check(studio::save_spaces({positioned}, position_config) &&
              studio::load_spaces(position_config).front().items.back().placement ==
                  positioned.items.back().placement,
          "contour positions survive a save and reload");
    check(WritePrivateProfileStringW(L"space.0", L"contourLayout", nullptr, position_config.c_str()) &&
              studio::load_spaces(position_config).front().items.back().placement ==
                  studio::Placement{300, 350, false},
          "migrate positions from the smaller legacy drawing without moving icons");
    check(std::filesystem::file_size(url) == bytes && std::filesystem::last_write_time(url) == modified &&
              std::distance(std::filesystem::directory_iterator(folder),
                            std::filesystem::directory_iterator{}) == 1,
          "local placement never copies or writes the shortcut");
    auto copy = migrated;
    copy.id = studio::new_space_id();
    check(studio::space_folder(copy, config) != folder, "independent directories");
    copy.id = L"../escape";
    check(!studio::ensure_folder(copy, config) && !studio::save_spaces({copy}, config),
          "reject unsafe directory id");
    std::filesystem::rename(url, folder / L"Launch.url");
    check(studio::refresh_folder(migrated, config) && migrated.items.back().name == L"Launch",
          "rename reflected");
    std::filesystem::remove(folder / L"Launch.url");
    check(studio::refresh_folder(migrated, config) && migrated.items.size() == 2,
          "remove stale disk entries");
    check(!studio::refresh_folder(migrated, config), "unchanged directory requires no redraw");
    for (int i = 0; i < 60; ++i)
        std::ofstream(folder / (std::to_wstring(i) + L".txt")) << "sample";
    check(studio::refresh_folder(migrated, config) && migrated.items.size() == 62,
          "discover overflow beyond first 36");
    check(studio::save_spaces(legacy, config) && studio::load_spaces(config)[0].items.size() == 62,
          "restore all folder rows and external references");
    std::swap(migrated.items[3], migrated.items[55]);
    migrated.items[3].placement.ordered = migrated.items[55].placement.ordered = true;
    check(studio::save_spaces(legacy, config) && studio::load_spaces(config)[0].items == migrated.items,
          "swapped shortcuts survive a restart in a scrollable folder");
    space.name = L"invalid\nname";
    check(!studio::save_spaces({space}, config), "reject multiline values");
    studio::Spaces many(128);
    auto& large = many.back();
    check(studio::ensure_folder(large, config), "large folder");
    const auto storage = studio::space_folder(large, config);
    for (int i = 0; i < 1100; ++i)
        std::ofstream(storage / (std::to_wstring(i) + L".txt")) << i;
    check(studio::refresh_folder(large, config) && large.items.size() == 1100, "discover all 1100 files");
    check(!studio::refresh_folder(large, config), "stable large folder refresh");
    check(studio::add_file(large, file.wstring()), "add external link past 1024");
    std::reverse(large.items.begin(), large.items.end());
    for (auto& item : large.items)
        item.placement.ordered = true;
    check(studio::save_spaces(many, config) && studio::load_spaces(config) == many,
          "manual order, external target and 128 spaces round trip");
    large.visible = false;
    studio::LoadOptions runtime_options;
    runtime_options.visible_only = true;
    runtime_options.remember(large);
    check(studio::save_spaces(many, config) &&
              studio::load_spaces(config, nullptr, runtime_options).back().items.empty() &&
              studio::load_spaces(config) == many,
          "hidden runtime space skips contents without losing saved layout");
    bool complete = true;
    check(WritePrivateProfileStringW(L"space.127", L"placements", L"2147483647", config.c_str()),
          "corrupt placement count");
    studio::load_spaces(config, &complete);
    check(!complete, "invalid placement count must not wipe manual order on next save");
    many.front().id = large.id;
    check(!studio::save_spaces(many, config), "reject duplicate ids in large collections");
    // Duplicated spaces store external references. The INI can exceed one MiB.
    studio::Space references;
    for (int i = 0; i < 2300; ++i)
        references.items.push_back({std::wstring(220, L'x'), file.wstring(), -1});
    bool loaded = false;
    if (studio::save_spaces({references}, config)) {
        const auto result = studio::load_spaces(config, &loaded);
        check(loaded && std::filesystem::file_size(config) > 1024 * 1024 &&
                  result.front().items.size() == references.items.size(),
              "settings above one MiB reload");
    } else
        check(false, "write settings above one MiB");
    {
        std::ofstream output(config, std::ios::trunc);
        output << "[WidgetStudio]\nversion=1\ncount=2147483647\n";
    }
    studio::load_spaces(config, &loaded);
    check(!loaded, "missing sections must not allocate based on a declared count");
    {
        std::ofstream output(config, std::ios::trunc);
        output << "[WIDGETSTUDIO]\nVersion = 1\nCOUNT=0\n";
    }
    check(studio::load_spaces(config, &loaded).empty() && loaded,
          "Windows profile section and key names are case insensitive");
    {
        std::ofstream output(config, std::ios::trunc);
        output << "malformed";
    }
    check(studio::load_spaces(config)[0].items.size() == 9, "corrupt config fallback");
    std::filesystem::remove_all(directory);
    return failures == 0 ? 0 : 1;
}
