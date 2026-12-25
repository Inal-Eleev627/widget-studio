#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <iomanip>
#include <limits>
#include <locale>
#include <optional>
#include <span>
#include <sstream>
#include <string>

namespace studio {
struct ShapePoint {
    float x = 0;
    float y = 0;
};

// Radii run clockwise from positive X in screen coordinates. Zeroes select the built-in contour.
struct Shape {
    std::array<float, 128> radii{};
    bool operator==(const Shape&) const = default;

    bool custom() const {
        return std::all_of(radii.begin(), radii.end(), [](float radius) {
            return std::isfinite(radius) && radius >= .25f && radius <= 1.f;
        });
    }

    std::wstring encode() const {
        if (!custom())
            return {};
        std::wostringstream stream;
        stream.imbue(std::locale::classic());
        stream << L"v1;" << std::setprecision(std::numeric_limits<float>::max_digits10);
        for (size_t i = 0; i < radii.size(); ++i) {
            if (i)
                stream << L',';
            stream << radii[i];
        }
        return stream.str();
    }

    static Shape decode(const std::wstring& text) {
        if (text.size() > 4096 || !text.starts_with(L"v1;"))
            return {};
        std::wistringstream stream(text.substr(3));
        stream.imbue(std::locale::classic());
        Shape result;
        for (size_t i = 0; i < result.radii.size(); ++i) {
            if (i) {
                wchar_t separator = 0;
                if (!(stream >> separator) || separator != L',')
                    return {};
            }
            if (!(stream >> result.radii[i]))
                return {};
        }
        stream >> std::ws;
        if (!stream.eof() || !result.custom())
            return {};
        return result;
    }

    // Close the stroke, center its bounds, then retain the outermost boundary along each ray.
    // Drawing position and size do not become widget position or size.
    static std::optional<Shape> from_points(std::span<const ShapePoint> points) {
        if (points.size() < 3 || points.size() > 16384)
            return std::nullopt;
        float left = points.front().x, right = left;
        float top = points.front().y, bottom = top;
        for (const auto point : points) {
            if (!std::isfinite(point.x) || !std::isfinite(point.y) ||
                std::abs(point.x) > 1.e6f || std::abs(point.y) > 1.e6f)
                return std::nullopt;
            left = (std::min)(left, point.x);
            right = (std::max)(right, point.x);
            top = (std::min)(top, point.y);
            bottom = (std::max)(bottom, point.y);
        }
        const double width = static_cast<double>(right) - left;
        const double height = static_cast<double>(bottom) - top;
        if (width < 8. || height < 8.)
            return std::nullopt;
        const double center_x = (static_cast<double>(left) + right) * .5;
        const double center_y = (static_cast<double>(top) + bottom) * .5;
        double twice_area = 0;
        double length = 0;
        for (size_t i = 0; i < points.size(); ++i) {
            const auto a = points[i];
            const auto b = points[(i + 1) % points.size()];
            const double ax = a.x - center_x, ay = a.y - center_y;
            const double bx = b.x - center_x, by = b.y - center_y;
            twice_area += ax * by - ay * bx;
            length += std::hypot(bx - ax, by - ay);
        }
        if (length < 24. || std::abs(twice_area) < (std::max)(40., width * height * .05))
            return std::nullopt;

        constexpr double full_turn = 6.2831853071795864769;
        Shape result;
        size_t hits = 0;
        for (size_t i = 0; i < result.radii.size(); ++i) {
            const double angle = full_turn * static_cast<double>(i) / static_cast<double>(result.radii.size());
            const double dx = std::cos(angle), dy = std::sin(angle);
            double radius = 0;
            for (size_t j = 0; j < points.size(); ++j) {
                const auto a = points[j];
                const auto b = points[(j + 1) % points.size()];
                const double ax = a.x - center_x, ay = a.y - center_y;
                const double ex = static_cast<double>(b.x) - a.x;
                const double ey = static_cast<double>(b.y) - a.y;
                const double denominator = dx * ey - dy * ex;
                if (std::abs(denominator) < 1.e-9)
                    continue;
                const double distance = (ax * ey - ay * ex) / denominator;
                const double fraction = (ax * dy - ay * dx) / denominator;
                if (distance > 0 && fraction >= -1.e-7 && fraction <= 1.0000001)
                    radius = (std::max)(radius, distance);
            }
            result.radii[i] = static_cast<float>(radius);
            if (radius > 0)
                ++hits;
        }
        if (hits < 16)
            return std::nullopt;

        // A deeply concave stroke can miss some rays from its bounding-box center.
        // Interpolate those angular gaps to retain a safe star-shaped approximation.
        const auto sampled = result.radii;
        const size_t count = sampled.size();
        for (size_t i = 0; i < count; ++i) {
            if (sampled[i] > 0)
                continue;
            size_t before = 1, after = 1;
            while (before < count && sampled[(i + count - before) % count] <= 0)
                ++before;
            while (after < count && sampled[(i + after) % count] <= 0)
                ++after;
            const float a = sampled[(i + count - before) % count];
            const float b = sampled[(i + after) % count];
            result.radii[i] = (a * static_cast<float>(after) + b * static_cast<float>(before)) /
                              static_cast<float>(before + after);
        }
        for (int pass = 0; pass < 2; ++pass) {
            const auto previous = result.radii;
            for (size_t i = 0; i < count; ++i)
                result.radii[i] = (previous[(i + count - 2) % count] +
                                  4.f * previous[(i + count - 1) % count] + 6.f * previous[i] +
                                  4.f * previous[(i + 1) % count] + previous[(i + 2) % count]) / 16.f;
        }
        const float maximum = *std::max_element(result.radii.begin(), result.radii.end());
        if (!std::isfinite(maximum) || maximum <= 0)
            return std::nullopt;
        for (auto& radius : result.radii)
            radius = std::clamp(radius / maximum, .25f, 1.f);
        return result;
    }
};
} // namespace studio
