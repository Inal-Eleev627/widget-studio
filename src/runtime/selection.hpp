#pragma once
#include "graphics/layout.hpp"
#include <algorithm>
#include <bitset>
#include <cmath>

namespace studio {
struct Selection {
    using Bits = std::bitset<max_items>;
    int anchor = -1;
    int focus = -1;
    Bits before;
    void reset(Frame& f) {
        f.selected.reset();
        f.marquee = {};
        anchor = focus = -1;
    }
    void select(Frame& f, int index, bool ctrl = false, bool shift = false) {
        if (index < 0 || index >= max_items) {
            if (!ctrl && !shift)
                reset(f);
            return;
        }
        focus = index;
        if (!ctrl)
            f.selected.reset();
        if (shift && anchor >= 0) {
            for (int i = std::min(anchor, index); i <= std::max(anchor, index); ++i)
                f.selected.set(i);
        } else {
            anchor = index;
            f.selected.flip(index);
        }
    }
    void all(Frame& f, int count) {
        reset(f);
        for (int i = 0; i < count; ++i)
            f.selected.set(i);
        if (count > 0)
            anchor = focus = 0;
    }
    void navigate(Frame& f, int key, int count, bool ctrl, bool shift) {
        if (!count)
            return;
        const int cols = f.columns(count);
        int i = focus;
        if (key == VK_HOME || (i < 0 && key != VK_END))
            i = 0;
        else if (key == VK_END)
            i = count - 1;
        else if (key == VK_LEFT)
            --i;
        else if (key == VK_RIGHT)
            ++i;
        else if (key == VK_UP)
            i -= cols;
        else if (key == VK_DOWN)
            i += cols;
        i = std::clamp(i, 0, count - 1);
        f.reveal(i, count);
        if (ctrl && !shift)
            focus = i;
        else
            select(f, i, ctrl, shift);
    }
    void rectangle(Frame& f, int count, POINT start, POINT end) {
        f.marquee = {std::min(start.x, end.x), std::min(start.y, end.y), std::max(start.x, end.x),
                     std::max(start.y, end.y)};
        f.selected = before;
        for (int i = f.first(count), limit = f.last(count); i < limit; ++i) {
            const auto [x, y, scale] = water::slot(f, count, i);
            if (f.position(x + 40 * scale) >= f.marquee.left &&
                f.position(x - 40 * scale) <= f.marquee.right &&
                f.position(y + 40 * scale) >= f.marquee.top &&
                f.position(y - 40 * scale) <= f.marquee.bottom) {
                f.selected.flip(i);
                focus = i;
            }
        }
    }
};
} // namespace studio
