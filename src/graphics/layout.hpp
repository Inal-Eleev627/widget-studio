#pragma once
#include "drop_renderer.hpp"

namespace studio::water {
struct Slot {
    float x, y, scale;
};
Slot slot(int count, int index);
Slot slot(const Frame& f, int count, int index);
float spread(float progress);
} // namespace studio::water
