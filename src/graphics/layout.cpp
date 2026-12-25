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
} // namespace studio::water

namespace studio {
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
    for (int i = 0; i < n; ++i) {
        const auto [x, y, k] = water::slot(n, i);
        const float dx = (p.x * 800.f / f.side - 400) / f.content_zoom + 400 - x;
        const float dy = (p.y * 800.f / f.side - 400) / f.content_zoom + 400 - y;
        if (std::abs(dx) < 83 * k && dy >= -54 * k && dy <= 98 * k)
            return i;
    }
    return -1;
}
} // namespace studio
