#pragma once
#include "drop_renderer.hpp"

namespace studio {
struct Box {
    float left = 0, top = 0, right = 0, bottom = 0;
    bool empty() const { return right <= left || bottom <= top; }
};

// Immutable for one combination of open contour, icon metrics, title and item count.
struct IconPlan {
    Shape shape;
    SpaceStyle material = SpaceStyle::Drop;
    TitleStyle style;
    std::wstring name;
    int count = 0, dip = 0, last_row = 0;
    float unit = 0;
    Box title;
    std::vector<ShapePoint> track;
    std::vector<ShapePoint> slots;
    std::vector<int> starts;
    int capacity() const { return static_cast<int>(slots.size()); }
    int offset(int row) const;
    int stop(int offset) const;
    bool fits(const IconGrid& grid, ShapePoint center) const;
};
void prepare_grid(IconGrid& grid, const Space& space, float open_pixels, float pixels_per_dip,
                  int desktop_size);
} // namespace studio
