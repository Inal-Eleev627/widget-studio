#include "layout.hpp"
#include "contour.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace studio::water {
float spread(float t) {
    const float u = std::min(t / .78f, 1.f);
    return std::clamp(u * u * (3 - 2 * u) + .022f * std::sin(t * 3.141593f) * std::sin(8.7f * t), 0.f, 1.f);
}

Slot slot(int count, int index) {
    // Positions in the coordinate system of the original 800-unit drawing.
    constexpr float xs[]{214.f, 400.f, 600.f, 212.f, 405.f, 597.f, 213.f, 405.f, 601.f};
    constexpr float ys[]{251.f, 251.f, 251.f, 404.f, 410.f, 406.f, 566.f, 566.f, 566.f};
    if (count == 9)
        return {xs[index], ys[index], 1};
    const int cols = static_cast<int>(std::ceil(std::sqrt(static_cast<float>(count))));
    const int rows = (count + cols - 1) / cols, row = index / cols;
    const int cells = std::min(cols, count - row * cols);
    const float scale = std::min(1.0f, 2.7f / cols);
    return {400 + ((index % cols) - (cells - 1) * .5f) * 180 * scale,
            409 + (row - (rows - 1) * .5f) * 152 * scale, scale};
}
static Slot automatic_slot(const Frame& f, int count, int index) {
    const auto& g = f.grid;
    if (!g.columns)
        return slot(std::min(count, 36), index - f.first(count));
    const int row = index / g.columns, cells = std::min(g.columns, count - row * g.columns);
    const int rows = std::min(g.rows, (count + g.columns - 1) / g.columns);
    return {400.f + ((index % g.columns) - (cells - 1) * .5f) * g.width,
            426.f + (row - f.first(count) / g.columns - (rows - 1) * .5f) * g.height -
                (g.height - g.icon) * .36f,
            g.icon / 82.f};
}
Slot slot(const Frame& f, int count, int index) {
    auto cell = automatic_slot(f, count, index);
    if (f.centers.size() == static_cast<size_t>(count)) {
        cell.x = f.centers[index].x;
        cell.y = f.centers[index].y;
    }
    return cell;
}
static bool fits(const Frame& f, const Space& space, const std::vector<ShapePoint>& points, int i) {
    const auto& g = f.grid;
    const auto cell = automatic_slot(f, static_cast<int>(points.size()), i);
    const float w = g.columns ? g.width : 166.f * cell.scale, h = g.columns ? g.height : 152.f * cell.scale;
    const float lift = g.columns ? (g.height - g.icon) * .36f : 22.f * cell.scale;
    const auto p = points[i];
    for (size_t j = 0; j < points.size(); ++j)
        if (static_cast<int>(j) != i && std::abs(points[j].x - p.x) < w * .96f &&
            std::abs(points[j].y - p.y) < h * .96f)
            return false;
    // Test against the final open contour even while the drop animates.
    const auto& shape = space.open_shape;
    const bool custom = shape.custom();
    const float inset = custom ? *std::min_element(shape.radii.begin(), shape.radii.end()) : 1.f;
    for (int a : {-1, 0, 1})
        for (int b : {-1, 0, 1}) {
            const float x = p.x - 400 + w * .48f * a, y = p.y - 400 + lift + h * .48f * b;
            const float angle = std::atan2(y, x) * 64.f / std::numbers::pi_v<float> + 128;
            const int lo = static_cast<int>(angle);
            const auto boundary = [&](int k) {
                return custom ? 384.f * shape.radii[k & 127] / inset : open[k & 127];
            };
            const float r = std::lerp(boundary(lo), boundary(lo + 1), angle - lo);
            if (x * x + y * y > r * r)
                return false;
        }
    return true;
}
static void resolve_positions(Frame& f, const Space& space) {
    f.centers.clear();
    const int n = static_cast<int>(space.items.size());
    if (f.overflow(n) || std::none_of(space.items.begin(), space.items.end(),
                                      [](const auto& item) { return item.placement.x >= 0; }))
        return;
    for (int i = 0; i < n; ++i) {
        const auto& p = space.items[i].placement;
        const auto cell = automatic_slot(f, n, i);
        f.centers.push_back(p.x < 0 ? ShapePoint{cell.x, cell.y}
                                    : ShapePoint{static_cast<float>(p.x), static_cast<float>(p.y)});
    }
    // A changed grid or contour must not make any icon inaccessible.
    for (int i = 0; i < n; ++i)
        if (space.items[i].placement.x >= 0 && !fits(f, space, f.centers, i)) {
            f.centers.clear();
            return;
        }
}
bool place_selection(Space& space, const Frame& f, POINT delta) {
    const int n = static_cast<int>(space.items.size());
    if (!n || f.side <= 0 || f.progress < .99f || f.overflow(n) || !f.selected.any())
        return false;
    std::vector<ShapePoint> centers;
    for (int i = 0; i < n; ++i) {
        const auto cell = slot(f, n, i);
        centers.push_back({cell.x, cell.y});
    }
    const float unit = 800.f / (f.side * f.content_zoom);
    auto candidate = centers;
    // Stop at the nearest valid position on this drag line if the rim is too close.
    for (int step = 32; step > 0; --step) {
        for (int i = 0; i < n; ++i)
            if (f.selected[i])
                candidate[i] = {std::round(centers[i].x + delta.x * unit * step / 32),
                                std::round(centers[i].y + delta.y * unit * step / 32)};
        bool valid = true;
        for (int i = 0; i < n && valid; ++i)
            if (f.selected[i])
                valid = fits(f, space, candidate, i);
        if (!valid)
            continue;
        bool changed = false;
        for (int i = 0; i < n; ++i)
            if (f.selected[i]) {
                auto& p = space.items[i].placement;
                if (std::abs(candidate[i].x - centers[i].x) < 1 &&
                    std::abs(candidate[i].y - centers[i].y) < 1)
                    continue;
                p.x = static_cast<int>(candidate[i].x);
                p.y = static_cast<int>(candidate[i].y);
                changed = true;
            }
        return changed;
    }
    return false;
}
} // namespace studio::water

namespace studio {
int Frame::columns(int count) const {
    return grid.columns
               ? grid.columns
               : std::max(1, static_cast<int>(std::ceil(std::sqrt(static_cast<float>(std::min(count, 36))))));
}
int Frame::overflow(int count) const {
    const int cols = columns(count);
    return std::max(0, (count + cols - 1) / cols - (grid.rows ? grid.rows : 6));
}
int Frame::first(int count) const { return std::clamp(row, 0, overflow(count)) * columns(count); }
int Frame::last(int count) const {
    return std::min(count, first(count) + (grid.columns ? grid.columns * grid.rows : 36));
}
bool Frame::wheel(int delta, int count) {
    if (progress < .99f || !overflow(count))
        return false;
    wheel_delta += delta;
    const int before = std::clamp(row, 0, overflow(count));
    row = std::clamp(before - wheel_delta / WHEEL_DELTA, 0, overflow(count));
    wheel_delta %= WHEEL_DELTA;
    return row != before;
}
void Frame::reveal(int index, int count) {
    if (index < 0 || index >= count)
        return;
    const int target = index / columns(count);
    const int rows = grid.rows ? grid.rows : 6;
    row = std::clamp(std::clamp(row, target - rows + 1, target), 0, overflow(count));
    wheel_delta = 0;
}
void configure_icons(Frame& f, const Space& space, float open_pixels, float pixels_per_dip,
                     int desktop_size) {
    f.grid = {};
    if (space.icon_mode == IconMode::Adaptive || open_pixels <= 0) {
        water::resolve_positions(f, space);
        return;
    }
    const auto& shape = space.open_shape;
    const float inset = shape.custom() ? *std::min_element(shape.radii.begin(), shape.radii.end()) : 1.f;
    const int dip = space.icon_mode == IconMode::Small    ? 32
                    : space.icon_mode == IconMode::Medium ? 48
                    : space.icon_mode == IconMode::Large  ? 96
                                                          : desktop_size;
    // Keep caption type independent of icon size. Only shrink when even one cell cannot fit.
    float unit = 768.f * pixels_per_dip / (open_pixels * inset);
    const float width = std::max(88.f, dip + 24.f), height = dip + 44.f;
    unit = std::min({unit, 528.f / width, 464.f / height});
    auto& g = f.grid;
    g.width = width * unit;
    g.height = height * unit;
    g.icon = dip * unit;
    g.font = 12.f * unit;
    g.columns = std::max(1, static_cast<int>(528.f / g.width));
    g.rows = std::max(1, static_cast<int>(464.f / g.height));
    water::resolve_positions(f, space);
}
void set_diameters(Frame& f, float closed, float opened, const Space* space) {
    const float t = water::spread(f.progress);
    const float diameter = std::lerp(closed, opened, t);
    f.zoom = diameter * 800.f / (f.side * std::lerp(290.34f, 768.f, t));
    f.content_zoom = f.zoom;
    const bool a = space && space->closed_shape.custom(), b = space && space->open_shape.custom();
    f.custom = (a && t < 1) || (b && t > 0);
    if (!f.custom)
        return;
    if (b)
        f.content_zoom *= *std::min_element(space->open_shape.radii.begin(), space->open_shape.radii.end());
    for (size_t i = 0; i < f.contour.size(); ++i)
        f.contour[i] = std::lerp(a ? 145.17f * space->closed_shape.radii[i] : water::rest[i],
                                 b ? 384.f * space->open_shape.radii[i] : water::open[i], t);
}
float radius(const Frame& f, int index) {
    const auto i = index & 127;
    return f.custom ? f.contour[i] : std::lerp(water::rest[i], water::open[i], water::spread(f.progress));
}
float reference_radius(const Frame& f) {
    return std::lerp(145.17f, 384.f, water::spread(f.progress)) * f.zoom * f.side / 800.f;
}
POINT fit_center(const Frame& f, RECT work, POINT rest) {
    // Use the visible silhouette, not the transparent margins of the shared surface.
    static const auto rays = [] {
        std::array<ShapePoint, 128> result{};
        for (int i = 0; i < 128; ++i) {
            const auto angle = i * std::numbers::pi_v<float> / 64.f;
            result[i] = {std::cos(angle), std::sin(angle)};
        }
        return result;
    }();
    const float r = reference_radius(f);
    if (rest.x - r >= work.left && rest.x + r <= work.right && rest.y - r >= work.top &&
        rest.y + r <= work.bottom)
        return rest;
    float left = 0, top = 0, right = 0, bottom = 0;
    for (int i = 0; i < 128; ++i) {
        const float k = radius(f, i) * f.zoom * f.side / 800.f;
        const float x = k * rays[i].x, y = k * rays[i].y;
        left = std::min(left, x);
        right = std::max(right, x);
        top = std::min(top, y);
        bottom = std::max(bottom, y);
    }
    const float offset = f.side % 2 ? .5f : 0.f;
    auto fit = [offset](LONG value, LONG start, LONG end, float low, float high) {
        const LONG a = start - std::lround(low + offset), b = end - std::lround(high + offset);
        return std::clamp(value, a, std::max(a, b));
    };
    return {fit(rest.x, work.left, work.right, left, right), fit(rest.y, work.top, work.bottom, top, bottom)};
}
float anchor_size(const Frame& f) {
    const float h = radius(f, 96) * f.zoom * f.side / 800.f;
    return std::min(h * .28f, std::clamp(h * .075f, 4.f, 9.f));
}
POINT anchor_point(const Frame& f) {
    const float h = radius(f, 96) * f.zoom * f.side / 800.f;
    const float offset = std::max(0.f, h - anchor_size(f) * 1.7f);
    return {f.side / 2, static_cast<LONG>(std::lround(f.side * .5f - offset))};
}
bool on_anchor(const Frame& f, POINT p) {
    if (f.progress > .08f || f.side <= 0)
        return false;
    const POINT c = anchor_point(f);
    const float target = std::min(anchor_size(f) + 7.f, radius(f, 96) * f.zoom * f.side / 1600.f);
    return std::hypot(static_cast<float>(c.x - p.x), static_cast<float>(c.y - p.y)) <= target;
}
bool inside(const Frame& f, POINT p) {
    if (f.side <= 0)
        return false;
    const float x = p.x * 800.f / f.side - 400, y = p.y * 800.f / f.side - 400;
    float angle = std::atan2(y, x) * (64.f / std::numbers::pi_v<float>)+128;
    int lo = static_cast<int>(angle);
    const float r = std::lerp(radius(f, lo), radius(f, lo + 1), angle - lo);
    return x * x + y * y <= r * r * f.zoom * f.zoom;
}

int item_at(const Space& s, const Frame& f, POINT p) {
    if (f.progress < .99f || !inside(f, p))
        return -1;
    const int n = static_cast<int>(s.items.size());
    for (int i = f.first(n), end = f.last(n); i < end; ++i) {
        const auto [x, y, k] = water::slot(f, n, i);
        const float dx = (p.x * 800.f / f.side - 400) / f.content_zoom + 400 - x;
        const float dy = (p.y * 800.f / f.side - 400) / f.content_zoom + 400 - y;
        if (f.grid.columns) {
            if (std::abs(dx) < f.grid.width * .49f &&
                std::abs(dy - (f.grid.height - f.grid.icon) * .36f) < f.grid.height * .49f)
                return i;
        } else if (std::abs(dx) < 83 * k && dy >= -54 * k && dy <= 98 * k)
            return i;
    }
    return -1;
}
} // namespace studio
