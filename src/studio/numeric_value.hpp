#pragma once
#include <algorithm>
#include <optional>
#include <string_view>

namespace studio {
inline std::optional<int> parse_numeric_value(std::wstring_view text, int minimum, int maximum) {
    const auto first = text.find_first_not_of(L" \t\r\n");
    if (first == std::wstring_view::npos || minimum > maximum)
        return std::nullopt;
    text = text.substr(first, text.find_last_not_of(L" \t\r\n") - first + 1);
    const bool negative = text.front() == L'-';
    if (negative || text.front() == L'+')
        text.remove_prefix(1);
    if (text.empty())
        return std::nullopt;
    // Saturate while still checking every character, so overflow never wraps or hides bad input.
    const long long lower = minimum, upper = maximum;
    const long long limit = std::max(lower < 0 ? -lower : lower, upper < 0 ? -upper : upper);
    long long magnitude = 0;
    for (const wchar_t character : text) {
        if (character < L'0' || character > L'9')
            return std::nullopt;
        const int digit = character - L'0';
        if (magnitude > limit / 10 || (magnitude == limit / 10 && digit > limit % 10))
            magnitude = limit;
        else
            magnitude = magnitude * 10 + digit;
    }
    return static_cast<int>(std::clamp(negative ? -magnitude : magnitude, lower, upper));
}
} // namespace studio
