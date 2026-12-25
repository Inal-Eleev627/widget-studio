#include "core/spaces.hpp"
#include <windows.h>
#include <fstream>
#include <iostream>

namespace {
int failures = 0;
void check(bool value, const char* message) {
    if (!value) { std::cerr << message << '\n'; ++failures; }
}
}
int main() {
    auto spaces = studio::defaults();
    check(spaces.size() == 3, "three defaults");
    check(spaces[0].name == L"Студия" && spaces[0].items.size() == 9, "starter set");
    check(spaces[1].tint == 2 && spaces[2].tint == 3, "default tints");
    for (int i = 0; i < 9; ++i) {
        const auto& item = spaces[0].items[static_cast<std::size_t>(i)];
        check(item.sample == i && item.path.empty(), "safe sample");
        check(!studio::open_item(item), "samples cannot launch");
    }
    auto directory = std::filesystem::temp_directory_path() / (L"WidgetStudioTests-" + std::to_wstring(GetCurrentProcessId()));
    std::filesystem::create_directories(directory);
    const auto config = directory / L"spaces.ini";
    check(studio::load_spaces(config).size() == 3, "missing config defaults");
    spaces[0].name = L"  Тест 漢字 = [\"цитата\"]  ";
    spaces[0].size = 220;
    spaces[0].x = -2048;
    spaces[0].y = 120;
    spaces[0].visible = false;
    check(studio::save_spaces(spaces, config), "save");
    auto restored = studio::load_spaces(config);
    check(restored[0].name == spaces[0].name && restored[0].size == 220 && restored[0].x == -2048 && !restored[0].visible, "round trip");
    spaces[0].size = 221;
    check(!studio::save_spaces(spaces, config), "reject invalid size");
    check(studio::load_spaces(config)[0].size == 220, "failed save preserves existing");
    const auto file = directory / L"пример.txt";
    { std::ofstream output(file); output << "user data"; }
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
    check(restored.size() == 1 && restored[0].items.size() == 2 && restored[0].items[0].path == file.wstring(), "restore real targets");
    space.name = L"invalid\nname";
    check(!studio::save_spaces({space}, config), "reject multiline values");
    WNDCLASSW runtimeClass{};
    runtimeClass.lpfnWndProc = DefWindowProcW;
    runtimeClass.hInstance = GetModuleHandleW(nullptr);
    runtimeClass.lpszClassName = studio::runtime_class;
    check(RegisterClassW(&runtimeClass) != 0, "register runtime control");
    const HWND runtime = CreateWindowExW(0, studio::runtime_class, L"", 0, 0, 0, 0, 0, nullptr, nullptr, runtimeClass.hInstance, nullptr);
    check(runtime != nullptr && studio::launch_peer(true), "notify existing hidden runtime");
    MSG message{};
    check(PeekMessageW(&message, runtime, studio::reload_message, studio::reload_message, PM_REMOVE) != FALSE, "runtime receives reload");
    DestroyWindow(runtime);
    UnregisterClassW(studio::runtime_class, runtimeClass.hInstance);
    runtimeClass.lpszClassName = studio::studio_class;
    check(RegisterClassW(&runtimeClass) != 0, "register editor control");
    const HWND editor = CreateWindowExW(0, studio::studio_class, L"", 0, 0, 0, 0, 0, nullptr, nullptr, runtimeClass.hInstance, nullptr);
    check(editor != nullptr && studio::launch_peer(false), "notify existing editor");
    check(PeekMessageW(&message, editor, studio::raise_message, studio::raise_message, PM_REMOVE) != FALSE, "editor receives raise");
    DestroyWindow(editor);
    UnregisterClassW(studio::studio_class, runtimeClass.hInstance);
    studio::Spaces tooMany(static_cast<std::size_t>(studio::max_spaces + 1));
    check(!studio::save_spaces(tooMany, config), "space limit");
    spaces = studio::defaults();
    spaces[0].items.resize(studio::max_items + 1);
    check(!studio::save_spaces(spaces, config), "item limit");
    { std::ofstream output(config, std::ios::trunc); output << "malformed"; }
    check(studio::load_spaces(config)[0].items.size() == 9, "corrupt config fallback");
    std::filesystem::remove_all(directory);
    return failures == 0 ? 0 : 1;
}
