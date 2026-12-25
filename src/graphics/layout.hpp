#pragma once
#include "drop_renderer.hpp"

namespace studio::water {
struct Slot {
    float x, y, scale;
};
Slot slot(int count, int index);
Slot slot(const Frame& f, int count, int index);
float spread(float progress);
const std::array<ShapePoint, 128>& directions();
bool place_selection(Space& space, const Frame& frame, POINT delta);
} // namespace studio::water
