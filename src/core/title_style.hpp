#pragma once
#include <algorithm>
#include <array>
#include <cstddef>
#include <string>
#include <string_view>

namespace studio {
struct TitleStyle {
    static constexpr int min_size = 12, max_size = 160;
    static constexpr int min_position = 0, max_position = 100;
    static constexpr std::size_t max_font_length = 31;

    std::wstring font = L"Segoe UI";
    int size = 39; // Font size in an 800-unit reference square.
    unsigned color = 0xffffff; // 0xRRGGBB, without alpha.
    bool bold = true, italic = false, underline = false, shadow = true, visible = true;
    int x = 50, y = 15; // Text center as percentages of the reference square.
    bool operator==(const TitleStyle&) const = default;

    static TitleStyle closed() {
        TitleStyle result;
        result.visible = false;
        result.y = 50;
        result.size = 44;
        return result;
    }

    bool valid() const {
        return !font.empty() && font.size() <= max_font_length &&
               std::none_of(font.begin(), font.end(), [](wchar_t c) {
                   return c < L' ' || c == L'\x7f';
               }) &&
               font.find_first_not_of(L' ') != std::wstring::npos &&
               size >= min_size && size <= max_size && color <= 0xffffff &&
               x >= min_position && x <= max_position && y >= min_position && y <= max_position;
    }

    std::wstring encode() const {
        if (!valid())
            return {};
        const unsigned flags = (visible ? 1u : 0u) | (bold ? 2u : 0u) | (italic ? 4u : 0u) |
                               (underline ? 8u : 0u) | (shadow ? 16u : 0u);
        // The family is the final field, so its punctuation never requires escaping.
        return L"1|" + std::to_wstring(size) + L"|" + std::to_wstring(color) + L"|" +
               std::to_wstring(flags) + L"|" + std::to_wstring(x) + L"|" + std::to_wstring(y) +
               L"|" + font;
    }

    static TitleStyle decode(const std::wstring& value, const TitleStyle& fallback) {
        // Bound both parsing work and allocations before examining untrusted settings.
        if (value.size() > max_font_length + 64 || !value.starts_with(L"1|"))
            return fallback;
        std::array<unsigned, 5> fields{};
        std::size_t start = 2;
        for (auto& field : fields) {
            const auto delimiter = value.find(L'|', start);
            if (delimiter == std::wstring::npos || delimiter == start)
                return fallback;
            unsigned number = 0;
            for (std::size_t i = start; i < delimiter; ++i) {
                const wchar_t digit = value[i];
                if (digit < L'0' || digit > L'9')
                    return fallback;
                const unsigned unit = static_cast<unsigned>(digit - L'0');
                if (number > (0xffffffu - unit) / 10u)
                    return fallback;
                number = number * 10u + unit;
            }
            field = number;
            start = delimiter + 1;
        }
        if (fields[0] < min_size || fields[0] > max_size || fields[2] > 31 ||
            fields[3] > max_position || fields[4] > max_position)
            return fallback;
        TitleStyle result;
        result.font = value.substr(start);
        result.size = static_cast<int>(fields[0]);
        result.color = fields[1];
        result.visible = (fields[2] & 1) != 0;
        result.bold = (fields[2] & 2) != 0;
        result.italic = (fields[2] & 4) != 0;
        result.underline = (fields[2] & 8) != 0;
        result.shadow = (fields[2] & 16) != 0;
        result.x = static_cast<int>(fields[3]);
        result.y = static_cast<int>(fields[4]);
        return result.valid() ? result : fallback;
    }
};
} // namespace studio
