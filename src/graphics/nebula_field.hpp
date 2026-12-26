#pragma once
#include "core/shape.hpp"

namespace studio::nebula {
// Two independent distance channels keep the crossing glow fixed to the
// user's stroke even when the visible gas travels along the outer contour.
constexpr int resolution = 384;
struct Distances {
    unsigned char stroke = 255, star = 255;
};
inline std::vector<Distances> field(const Shape& shape) {
    std::vector<Distances> pixels(resolution * resolution);
    constexpr float scale = resolution * .5f;
    constexpr float range = scale * .24f;
    auto project = [](ShapePoint p) {
        return ShapePoint{(p.x + 1) * scale - .5f, (p.y + 1) * scale - .5f};
    };
    auto stamp = [&](ShapePoint a, ShapePoint b, unsigned char Distances::*channel) {
        const float dx = b.x - a.x, dy = b.y - a.y;
        const float inv = 1.f / std::max(.00001f, dx * dx + dy * dy);
        const int right = std::min(resolution - 1, static_cast<int>(std::max(a.x, b.x) + range));
        const int bottom = std::min(resolution - 1, static_cast<int>(std::max(a.y, b.y) + range));
        const int left = std::max(0, static_cast<int>(std::min(a.x, b.x) - range));
        const int top = std::max(0, static_cast<int>(std::min(a.y, b.y) - range));
        for (int y = top; y <= bottom; ++y)
            for (int x = left; x <= right; ++x) {
                const float t = std::clamp(((x - a.x) * dx + (y - a.y) * dy) * inv, 0.f, 1.f);
                const float u = x - a.x - t * dx, v = y - a.y - t * dy;
                float distance = std::sqrt(u * u + v * v) * (255.f / range);
                auto& value = pixels[y * resolution + x].*channel;
                if (distance < value)
                    value = static_cast<unsigned char>(distance);
            }
    };
    auto previous = project(shape.stroke.back());
    for (auto point : shape.stroke) {
        const auto next = project(point);
        stamp(previous, next, &Distances::stroke);
        previous = next;
    }
    for (auto point : shape.crossings())
        stamp(project(point), project(point), &Distances::star);
    return pixels;
}
} // namespace studio::nebula
