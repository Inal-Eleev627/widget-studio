#pragma once
#include "core/language.hpp"
#include "core/shape_presets.hpp"
#include "core/nebula_presets.hpp"
#include <array>
#include <memory>
#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>

namespace studio {
inline Gdiplus::RectF shape_preset_bounds(size_t index) {
    return {1270.f + static_cast<float>(index % 3) * 129.f, 307.f + static_cast<float>(index / 3) * 70.f,
            119.f, 62.f};
}

inline void paint_shape_presets(Gdiplus::Graphics& graphics, const Shape& saved) {
    using namespace Gdiplus;
    const wchar_t* labels[]{studio::ui::circle(),  studio::ui::square(),   studio::ui::triangle(),
                            studio::ui::diamond(), studio::ui::pentagon(), studio::ui::hexagon()};
    const auto selected = selected_shape_preset(saved);
    const auto state = graphics.Save();
    graphics.SetSmoothingMode(SmoothingModeAntiAlias);
    for (size_t i = 0; i < shape_presets.size(); ++i) {
        const auto bounds = shape_preset_bounds(i);
        const bool active = selected == shape_presets[i];
        GraphicsPath card;
        constexpr float diameter = 16.f;
        card.AddArc(bounds.X, bounds.Y, diameter, diameter, 180.f, 90.f);
        card.AddArc(bounds.GetRight() - diameter, bounds.Y, diameter, diameter, 270.f, 90.f);
        card.AddArc(bounds.GetRight() - diameter, bounds.GetBottom() - diameter, diameter, diameter, 0.f,
                    90.f);
        card.AddArc(bounds.X, bounds.GetBottom() - diameter, diameter, diameter, 90.f, 90.f);
        card.CloseFigure();
        SolidBrush background(active ? Color(255, 43, 74, 96) : Color(255, 44, 51, 63));
        Pen border(active ? Color(255, 114, 200, 250) : Color(255, 72, 83, 101), active ? 2.f : 1.f);
        graphics.FillPath(&background, &card);
        graphics.DrawPath(&border, &card);

        const auto& profile = preset_shape(shape_presets[i]);
        std::array<PointF, 128> points;
        for (size_t j = 0; j < points.size(); ++j) {
            const double angle = 6.2831853071795864769 * static_cast<double>(j) / points.size();
            const float distance = 14.f * profile.radii[j];
            points[j] = {bounds.X + bounds.Width / 2 + distance * static_cast<float>(std::cos(angle)),
                         bounds.Y + 20.f + distance * static_cast<float>(std::sin(angle))};
        }
        SolidBrush fill(Color(active ? 95 : 45, 114, 200, 250));
        Pen outline(Color(255, 155, 218, 253), 1.8f);
        outline.SetLineJoin(LineJoinRound);
        graphics.FillPolygon(&fill, points.data(), static_cast<INT>(points.size()));
        graphics.DrawPolygon(&outline, points.data(), static_cast<INT>(points.size()));
        Font font(L"Segoe UI", 14.f, active ? FontStyleBold : FontStyleRegular, UnitPixel);
        StringFormat format;
        format.SetAlignment(StringAlignmentCenter);
        format.SetLineAlignment(StringAlignmentCenter);
        format.SetFormatFlags(StringFormatFlagsNoWrap);
        SolidBrush text(Color(255, 244, 245, 248));
        graphics.DrawString(labels[i], -1, &font, RectF(bounds.X + 2, bounds.Y + 37, bounds.Width - 4, 21),
                            &format, &text);
    }
    graphics.Restore(state);
}

inline Gdiplus::RectF nebula_preset_bounds(size_t index) {
    return {1270.f + static_cast<float>(index % 3) * 129.f,
            307.f + static_cast<float>(index / 3) * 104.f, 119.f, 96.f};
}

inline void paint_nebula_presets(
    Gdiplus::Graphics& graphics, NebulaPreset selected,
    const std::array<std::unique_ptr<Gdiplus::Bitmap>, 6>& thumbnails) {
    using namespace Gdiplus;
    const wchar_t* labels[]{ui::nebula_classic(), ui::nebula_butterfly(), ui::nebula_helix(),
                            ui::nebula_catseye(), ui::nebula_hourglass(), ui::nebula_crab()};
    const auto state = graphics.Save();
    graphics.SetSmoothingMode(SmoothingModeAntiAlias);
    graphics.SetInterpolationMode(InterpolationModeHighQualityBicubic);
    for (size_t i = 0; i < thumbnails.size(); ++i) {
        const auto bounds = nebula_preset_bounds(i);
        const bool active = static_cast<size_t>(selected) == i;
        GraphicsPath card;
        constexpr float diameter = 16.f;
        card.AddArc(bounds.X, bounds.Y, diameter, diameter, 180.f, 90.f);
        card.AddArc(bounds.GetRight() - diameter, bounds.Y, diameter, diameter, 270.f, 90.f);
        card.AddArc(bounds.GetRight() - diameter, bounds.GetBottom() - diameter, diameter, diameter,
                    0.f, 90.f);
        card.AddArc(bounds.X, bounds.GetBottom() - diameter, diameter, diameter, 90.f, 90.f);
        card.CloseFigure();
        SolidBrush background(active ? Color(255, 35, 44, 65) : Color(255, 22, 27, 38));
        Pen border(active ? Color(255, 155, 184, 255) : Color(255, 62, 70, 90), active ? 2.f : 1.f);
        graphics.FillPath(&background, &card);
        graphics.DrawPath(&border, &card);
        if (thumbnails[i])
            graphics.DrawImage(thumbnails[i].get(), RectF(bounds.X + 22.5f, bounds.Y + 1.f, 74.f, 74.f));
        Font font(L"Segoe UI", i == 4 ? 12.8f : 14.f, active ? FontStyleBold : FontStyleRegular, UnitPixel);
        StringFormat format;
        format.SetAlignment(StringAlignmentCenter);
        format.SetLineAlignment(StringAlignmentCenter);
        format.SetFormatFlags(StringFormatFlagsNoWrap);
        SolidBrush text(active ? Color(255, 245, 246, 255) : Color(255, 206, 214, 230));
        graphics.DrawString(labels[i], -1, &font,
                            RectF(bounds.X + 2.f, bounds.Y + 72.f, bounds.Width - 4.f, 22.f), &format, &text);
    }
    graphics.Restore(state);
}
} // namespace studio
