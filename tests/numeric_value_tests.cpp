#include "studio/numeric_value.hpp"
#include <iostream>
#include <limits>

int main() {
    using studio::parse_numeric_value;
    const auto check = [](bool condition, const char* message) {
        if (!condition)
            std::cerr << message << '\n';
        return condition;
    };
    bool passed = true;
    passed &= check(parse_numeric_value(L"  +42\t", 0, 100) == 42, "Signed integer and whitespace");
    passed &= check(parse_numeric_value(L"-5", 0, 100) == 0, "Negative clamps to minimum");
    passed &= check(parse_numeric_value(L"999999999999999999999999999999999", 300, 1600) == 1600,
                    "Positive overflow clamps to maximum");
    passed &= check(parse_numeric_value(L"-999999999999999999999999999999999", 12, 160) == 12,
                    "Negative overflow clamps to minimum");
    passed &= check(parse_numeric_value(L"-2147483648", std::numeric_limits<int>::min(),
                                       std::numeric_limits<int>::max()) == std::numeric_limits<int>::min(),
                    "Full signed integer range");
    passed &= check(parse_numeric_value(L"0", 1, 2000) == 1, "Diameter minimum");
    passed &= check(parse_numeric_value(L"1600", 300, 1600) == 1600, "Inclusive maximum");
    for (const auto* invalid : {L"", L"  ", L"+", L"-", L"4.2", L"1e3", L"42 px", L"12 3",
                                L"999999999999999999999999999x", L"--2"})
        passed &= check(!parse_numeric_value(invalid, 0, 100), "Malformed input rejected");
    return passed ? 0 : 1;
}
