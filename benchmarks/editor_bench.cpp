#include "metrics.hpp"
#include <windows.h>
// Exercise the actual editor model without starting the application or installing Shell verbs.
#define wWinMain benchmark_editor_entry
#include "studio/editor.cpp"
#undef wWinMain

void bench::editor() {
    studio::Spaces spaces(256);
    for (auto& space : spaces)
        space.restore_path = L"C:\\Sample";
    for (size_t i = 0; i < 8; ++i)
        spaces[i].items.resize(1024, {L"Example item", L"C:\\Sample\\Example item", -1});
    Model model(spaces);
    measure("editor_8_badges_1024", 31, 50, [&] {
        for (size_t i = 0; i < 8; ++i)
            check(model.phase(i) == Phase::Applied, "badge");
    });
    model.spaces[0].name = L"Draft";
    model.dirty = true;
    measure("editor_merge_256", 21, 1, [&] {
        check(model.preserve_positions(spaces) && model.spaces.front().name == L"Draft", "editor merge");
    });
}
