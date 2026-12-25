#pragma once
#include "shape.hpp"

namespace studio {
enum class ShapePreset { Circle, Square, Triangle, Diamond, Pentagon, Hexagon };
inline constexpr std::array shape_presets{ShapePreset::Circle, ShapePreset::Square, ShapePreset::Triangle,
                                          ShapePreset::Diamond, ShapePreset::Pentagon, ShapePreset::Hexagon};

inline Shape make_shape_preset(ShapePreset preset) {
    constexpr double pi = 3.14159265358979323846;
    Shape result;
    if (preset == ShapePreset::Circle) {
        result.radii.fill(1.f);
        return result;
    }
    const int sides = preset == ShapePreset::Triangle ? 3 : preset == ShapePreset::Pentagon ? 5 :
                      preset == ShapePreset::Hexagon ? 6 : 4;
    const double sector = 2. * pi / sides;
    const double vertex = preset == ShapePreset::Square ? pi / 4. : -pi / 2.;
    const double normal = vertex + sector / 2.;
    const double apothem = std::cos(pi / sides);
    // Intersect each schema ray with a polygon edge, without smoothing its corners.
    for (size_t i = 0; i < result.radii.size(); ++i) {
        const double angle = 2. * pi * static_cast<double>(i) / result.radii.size();
        const double offset = std::remainder(angle - normal, sector);
        result.radii[i] = std::clamp(static_cast<float>(apothem / std::cos(offset)), .25f, 1.f);
    }
    return result;
}

inline const Shape& preset_shape(ShapePreset preset){
    static const auto profiles=[]{
        std::array<Shape,shape_presets.size()> result{};
        for(size_t i=0;i<result.size();++i)result[i]=make_shape_preset(shape_presets[i]);
        return result;
    }();
    return profiles.at(static_cast<size_t>(preset));
}
inline std::optional<ShapePreset> selected_shape_preset(const Shape& shape) {
    for (const auto preset : shape_presets)
        if (shape == preset_shape(preset))
            return preset;
    return std::nullopt;
}
} // namespace studio
