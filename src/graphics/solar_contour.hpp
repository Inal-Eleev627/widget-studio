#pragma once
#include "core/spaces.hpp"
#include <array>
#include <cmath>

namespace studio::solar {
// Percentage of each plate's half width. Clockwise from +X, including a
// feather around the outermost loops. Keep transparent corners click-through.
using Profile = std::array<int, 32>;
inline constexpr Profile nova_idle = {
    92, 89, 88, 87, 86, 85, 85, 84, 84, 84, 84, 88, 89, 90, 87, 92,
    93, 92, 92, 100, 100, 100, 100, 98, 96, 96, 98, 100, 100, 96, 92, 92};
inline constexpr Profile nova_open = {
    99, 99, 94, 90, 89, 88, 86, 88, 86, 82, 88, 87, 89, 97, 100, 100,
    96, 100, 100, 100, 100, 100, 95, 86, 83, 87, 94, 100, 100, 100, 100, 100};
inline constexpr Profile eclipse_idle = {
    93, 92, 91, 87, 84, 83, 82, 85, 86, 86, 86, 86, 88, 93, 95, 95,
    95, 95, 97, 99, 100, 99, 97, 92, 95, 96, 88, 86, 87, 87, 90, 92};
inline constexpr Profile eclipse_open = {
    97, 96, 93, 91, 91, 90, 88, 88, 88, 88, 90, 91, 91, 92, 93, 96,
    99, 98, 100, 100, 100, 100, 100, 95, 91, 93, 98, 99, 100, 100, 100, 100};

inline float boundary(SpaceStyle style, bool open, size_t ray) {
    const auto& profile = style == SpaceStyle::Nova ? (open ? nova_open : nova_idle)
                                                    : (open ? eclipse_open : eclipse_idle);
    const auto i = ray / 4;
    return .01f * std::lerp(float(profile[i]), float(profile[(i + 1) % profile.size()]), .25f * (ray % 4));
}
} // namespace studio::solar
