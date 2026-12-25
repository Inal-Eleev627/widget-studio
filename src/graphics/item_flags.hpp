#pragma once
#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace studio {
// An untouched frame allocates nothing. A copied cut/marquee snapshot owns its bits.
class ItemFlags {
    using Word = std::uint64_t;
    static constexpr size_t width = 64;
    std::vector<Word> words;
    static Word mask(size_t i) { return Word{1} << (i % width); }

  public:
    bool operator[](size_t i) const { return i / width < words.size() && (words[i / width] & mask(i)); }
    void reset() { words.clear(); }
    void set(size_t i, bool value = true) {
        if (i / width >= words.size()) {
            if (!value)
                return;
            words.resize(i / width + 1);
        }
        auto& word = words[i / width];
        word = value ? word | mask(i) : word & ~mask(i);
    }
    void flip(size_t i) { set(i, !(*this)[i]); }
    void select_all(size_t count) {
        words.assign((count + width - 1) / width, ~Word{0});
        if (count % width)
            words.back() = mask(count) - 1;
    }
    bool any() const {
        return std::any_of(words.begin(), words.end(), [](Word w) { return w != 0; });
    }
    size_t count() const {
        size_t n = 0;
        for (auto w : words)
            n += std::popcount(w);
        return n;
    }
};
} // namespace studio
