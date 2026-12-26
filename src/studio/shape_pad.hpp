#pragma once
#include "core/shape.hpp"
#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>
#include <algorithm>
#include <cmath>
#include <optional>
#include <vector>

namespace studio {
// All coordinates are editor logical coordinates. The editor owns capture and invalidation.
class ShapePad {
public:
    void paint(Gdiplus::Graphics& graphics, const Shape& saved, Gdiplus::RectF area, bool nebula = false) {
        if (!valid_area(area)) {
            cancel();
            area_ = {};
            return;
        }
        if (drawing_ && (nebula != nebula_ || area.X != area_.X || area.Y != area_.Y ||
                         area.Width != area_.Width || area.Height != area_.Height))
            cancel();
        nebula_ = nebula;
        area_ = area;
        const auto state = graphics.Save();
        graphics.SetClip(area, Gdiplus::CombineModeIntersect);
        graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        Gdiplus::SolidBrush background(Gdiplus::Color(255, 24, 29, 38));
        graphics.FillRectangle(&background, area);
        Gdiplus::Pen border(Gdiplus::Color(255, 63, 73, 89), 1.f);
        graphics.DrawRectangle(&border, area.X + .5f, area.Y + .5f, area.Width - 1.f, area.Height - 1.f);

        const float center_x = area.X + area.Width * .5f;
        const float center_y = area.Y + area.Height * .5f;
        const float radius = (std::min)(area.Width, area.Height) * .5f - 22.f;
        Gdiplus::Pen guide(Gdiplus::Color(255, 44, 54, 68), 1.f);
        guide.SetDashStyle(Gdiplus::DashStyleDot);
        graphics.DrawLine(&guide, center_x, area.Y + 12.f, center_x, area.GetBottom() - 12.f);
        graphics.DrawLine(&guide, area.X + 12.f, center_y, area.GetRight() - 12.f, center_y);
        graphics.DrawEllipse(&guide, center_x - radius, center_y - radius, 2.f * radius, 2.f * radius);

        if (drawing_ && preview_) {
            draw_profile(graphics, saved, center_x, center_y, radius, true);
            draw_profile(graphics, *preview_, center_x, center_y, radius, false);
        } else {
            draw_profile(graphics, saved, center_x, center_y, radius, false);
        }
        if (drawing_ && !points_.empty()) {
            Gdiplus::Pen stroke(Gdiplus::Color(255, 244, 224, 172), 2.4f);
            stroke.SetStartCap(Gdiplus::LineCapRound);
            stroke.SetEndCap(Gdiplus::LineCapRound);
            stroke.SetLineJoin(Gdiplus::LineJoinRound);
            for (size_t i = 1; i < points_.size(); ++i)
                graphics.DrawLine(&stroke, points_[i - 1].x, points_[i - 1].y, points_[i].x, points_[i].y);
            const auto first = points_.front();
            Gdiplus::SolidBrush dot(Gdiplus::Color(255, 244, 224, 172));
            graphics.FillEllipse(&dot, first.x - 3.f, first.y - 3.f, 6.f, 6.f);
            if (points_.size() > 2) {
                Gdiplus::Pen closure(Gdiplus::Color(140, 244, 224, 172), 1.f);
                closure.SetDashStyle(Gdiplus::DashStyleDash);
                const auto last = points_.back();
                graphics.DrawLine(&closure, last.x, last.y, first.x, first.y);
            }
        }
        graphics.Restore(state);
    }

    bool begin(float x, float y) {
        if (!valid_area(area_) || !std::isfinite(x) || !std::isfinite(y) ||
            x < area_.X || x > area_.GetRight() || y < area_.Y || y > area_.GetBottom())
            return false;
        cancel();
        drawing_ = true;
        points_.push_back(clipped(x, y));
        return true;
    }

    void move(float x, float y) {
        if (!drawing_ || !std::isfinite(x) || !std::isfinite(y))
            return;
        const auto point = clipped(x, y);
        const auto last = points_.back();
        if (std::hypot(point.x - last.x, point.y - last.y) < 1.25f)
            return;
        // Bound both memory and the work required for live ray sampling on a long drag.
        if (points_.size() >= 1024) {
            size_t destination = 1;
            for (size_t source = 2; source < points_.size(); source += 2)
                points_[destination++] = points_[source];
            points_.resize(destination);
        }
        points_.push_back(point);
        preview_ = Shape::from_points(points_, nebula_);
    }

    // Return true only when a valid completed stroke changes the saved contour.
    bool finish(Shape& shape) {
        if (!drawing_)
            return false;
        const auto candidate = Shape::from_points(points_, nebula_);
        const bool changed = candidate && *candidate != shape;
        if (changed)
            shape = *candidate;
        cancel();
        return changed;
    }

    void cancel() {
        drawing_ = false;
        points_.clear();
        preview_.reset();
    }

    bool drawing() const { return drawing_; }

private:
    Gdiplus::RectF area_{};
    std::vector<ShapePoint> points_;
    std::optional<Shape> preview_;
    bool drawing_ = false;
    bool nebula_ = false;

    static bool valid_area(const Gdiplus::RectF& area) {
        return std::isfinite(area.X) && std::isfinite(area.Y) && std::isfinite(area.Width) &&
               std::isfinite(area.Height) && area.Width >= 64.f && area.Height >= 64.f &&
               std::abs(area.X) <= 1.e5f && std::abs(area.Y) <= 1.e5f &&
               area.Width <= 1.e5f && area.Height <= 1.e5f;
    }

    ShapePoint clipped(float x, float y) const {
        return {std::clamp(x, area_.X + 4.f, area_.GetRight() - 4.f),
                std::clamp(y, area_.Y + 4.f, area_.GetBottom() - 4.f)};
    }

    static void draw_profile(Gdiplus::Graphics& graphics, const Shape& shape,
                             float center_x, float center_y, float radius, bool ghost) {
        if (shape.custom() && !shape.stroke.empty()) {
            std::vector<Gdiplus::PointF> points;
            points.reserve(shape.stroke.size());
            for (const auto point : shape.stroke)
                points.emplace_back(center_x + radius * point.x, center_y + radius * point.y);
            Gdiplus::GraphicsPath path;
            path.AddPolygon(points.data(), static_cast<INT>(points.size()));
            Gdiplus::Pen outline(Gdiplus::Color(static_cast<BYTE>(ghost ? 75 : 235), 140, 200, 255),
                                 ghost ? 1.f : 2.4f);
            outline.SetLineJoin(Gdiplus::LineJoinRound);
            graphics.DrawPath(&outline, &path);
            if (!ghost) {
                Gdiplus::SolidBrush star(Gdiplus::Color(255, 255, 246, 223));
                for (const auto point : shape.crossings()) {
                    const float x = center_x + radius * point.x, y = center_y + radius * point.y;
                    graphics.FillEllipse(&star, x - 3.f, y - 3.f, 6.f, 6.f);
                }
            }
            return;
        }
        std::array<Gdiplus::PointF, 128> points;
        const bool custom = shape.custom();
        for (size_t i = 0; i < points.size(); ++i) {
            const double angle = 6.2831853071795864769 * static_cast<double>(i) /
                                 static_cast<double>(points.size());
            const float distance = radius * (custom ? shape.radii[i] : .88f);
            points[i] = {center_x + distance * static_cast<float>(std::cos(angle)),
                         center_y + distance * static_cast<float>(std::sin(angle))};
        }
        Gdiplus::GraphicsPath path;
        path.AddPolygon(points.data(), static_cast<INT>(points.size()));
        Gdiplus::SolidBrush fill(Gdiplus::Color(static_cast<BYTE>(ghost ? 8 : 35), 114, 200, 250));
        graphics.FillPath(&fill, &path);
        Gdiplus::Pen outline(Gdiplus::Color(static_cast<BYTE>(ghost ? 90 : 230), 114, 200, 250),
                             ghost ? 1.f : 2.f);
        if (ghost || !custom)
            outline.SetDashStyle(Gdiplus::DashStyleDash);
        outline.SetLineJoin(Gdiplus::LineJoinRound);
        graphics.DrawPath(&outline, &path);
    }
};
} // namespace studio
