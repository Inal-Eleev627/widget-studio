#pragma once
#include "shape.hpp"
#include "nebula_profiles.hpp"

namespace studio {
enum class NebulaPreset { Classic, Butterfly, Helix, CatsEye, Hourglass, Crab };
inline constexpr std::array<const wchar_t*, 6> nebula_preset_ids{
    L"classic", L"butterfly", L"helix", L"catseye", L"hourglass", L"crab"};

inline const Shape& nebula_outline(NebulaPreset preset) {
    static const auto shapes = [] {
        std::array<Shape, nebula_profiles.size()> result{};
        for (size_t i = 0; i < result.size(); ++i) {
            const auto& profile = nebula_profiles[i];
            for (size_t j = 0; j < profile.edge.size(); ++j)
                result[i].radii[j] = float(profile.edge[j]) / float(profile.half);
        }
        return result;
    }();
    return shapes.at(static_cast<size_t>(preset) - 1);
}
} // namespace studio
