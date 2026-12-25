#include "core/title_style.hpp"
#include <iostream>
#include <string>

namespace {
int failures = 0;
void check(bool value, const char* message) {
    if (!value) {
        std::cerr << message << '\n';
        ++failures;
    }
}
} // namespace

int main() {
    const studio::TitleStyle open;
    check(open.font == L"Segoe UI" && open.size == 39 && open.color == 0xffffff,
          "expanded typography defaults");
    check(open.bold && !open.italic && !open.underline && open.shadow && open.visible,
          "expanded decoration defaults");
    check(open.x == 50 && open.y == 15 && open.valid(), "expanded position defaults");
    const auto closed = studio::TitleStyle::closed();
    check(!closed.visible && closed.x == 50 && closed.y == 50 && closed.size == 44 && closed.valid(),
          "closed title defaults");
    check(studio::TitleStyle::decode(open.encode(), closed) == open, "default round trip");
    check(studio::TitleStyle::decode(closed.encode(), open) == closed, "closed round trip");

    auto custom = open;
    custom.font = L"Шрифт | 漢字";
    custom.size = studio::TitleStyle::max_size;
    custom.color = 0x03a9f4;
    custom.x = 0;
    custom.y = 100;
    for (unsigned flags = 0; flags < 32; ++flags) {
        custom.visible = (flags & 1) != 0;
        custom.bold = (flags & 2) != 0;
        custom.italic = (flags & 4) != 0;
        custom.underline = (flags & 8) != 0;
        custom.shadow = (flags & 16) != 0;
        check(studio::TitleStyle::decode(custom.encode(), open) == custom,
              "Unicode, delimiter, color, position and every decoration combination round trip");
    }
    custom.size = studio::TitleStyle::min_size;
    custom.color = 0;
    custom.x = 100;
    custom.y = 0;
    check(custom.valid() && studio::TitleStyle::decode(custom.encode(), open) == custom,
          "minimum size and opposite position boundaries round trip");

    for (const auto* malformed : {
             L"", L"garbage", L"2|39|16777215|19|50|15|Segoe UI", L"1|39|16777215|19|50|15",
             L"1||16777215|19|50|15|Segoe UI", L"1|+39|16777215|19|50|15|Segoe UI",
             L"1| 39|16777215|19|50|15|Segoe UI", L"1|39x|16777215|19|50|15|Segoe UI",
             L"1|999999999999999999999999|16777215|19|50|15|Segoe UI",
             L"1|11|16777215|19|50|15|Segoe UI", L"1|161|16777215|19|50|15|Segoe UI",
             L"1|39|16777216|19|50|15|Segoe UI", L"1|39|16777215|32|50|15|Segoe UI",
             L"1|39|16777215|19|-1|15|Segoe UI", L"1|39|16777215|19|50|101|Segoe UI",
             L"1|39|16777215|19|50|15|", L"1|39|16777215|19|50|15|   ",
             L"1|39|16777215|19|50|15|Segoe\nUI"}) {
        check(studio::TitleStyle::decode(malformed, closed) == closed,
              "malformed data preserves complete caller fallback");
    }
    auto invalid = open;
    invalid.size = 0;
    check(!invalid.valid() && invalid.encode().empty(), "reject invalid size on encoding");
    invalid = open;
    invalid.font.assign(studio::TitleStyle::max_font_length + 1, L'a');
    check(!invalid.valid() && invalid.encode().empty(), "reject oversized family");
    invalid = open;
    invalid.font = std::wstring(L"Segoe\0UI", 8);
    check(!invalid.valid(), "reject embedded NUL");
    invalid = open;
    invalid.color = 0x1000000;
    check(!invalid.valid(), "reject alpha bits in RGB color");
    invalid = open;
    invalid.x = 101;
    check(!invalid.valid(), "reject position outside reference square");
    invalid = open;
    invalid.y = -1;
    check(!invalid.valid(), "reject negative position");
    return failures == 0 ? 0 : 1;
}
