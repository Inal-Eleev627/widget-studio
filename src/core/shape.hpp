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
#include <vector>

namespace studio {
struct ShapePoint {
    float x = 0;
    float y = 0;
    bool operator==(const ShapePoint&) const = default;
};

// Radii run clockwise from positive X in screen coordinates. Zeroes select the built-in contour.
struct Shape {
    std::array<float, 128> radii{};
    // Closed, ordered Nebula path in the same centered unit-disc coordinates as the radii.
    std::vector<ShapePoint> stroke;
    bool operator==(const Shape&) const = default;

    bool custom() const {
        return valid_stroke() && std::all_of(radii.begin(), radii.end(), [](float radius) {
            return std::isfinite(radius) && radius >= .25f && radius <= 1.f;
        });
    }

    std::wstring encode() const {
        if (!custom())
            return {};
        std::wostringstream stream;
        stream.imbue(std::locale::classic());
        stream << (stroke.empty() ? L"v1;" : L"v2;")
               << std::setprecision(std::numeric_limits<float>::max_digits10);
        for (size_t i = 0; i < radii.size(); ++i) {
            if (i)
                stream << L',';
            stream << radii[i];
        }
        if (!stroke.empty()) {
            stream << L';' << stroke.size();
            for (const auto point : stroke)
                stream << L';' << point.x << L',' << point.y;
        }
        return stream.str();
    }

    static Shape decode(const std::wstring& text) {
        const bool version2 = text.starts_with(L"v2;");
        if (text.size() > (version2 ? 8192u : 4096u) || (!version2 && !text.starts_with(L"v1;")))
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
        if (version2) {
            wchar_t separator = 0;
            size_t count = 0;
            if (!(stream >> separator) || separator != L';' || !(stream >> count) || count < 3 || count > 128)
                return {};
            result.stroke.resize(count);
            for (auto& point : result.stroke) {
                if (!(stream >> separator) || separator != L';' || !(stream >> point.x) ||
                    !(stream >> separator) || separator != L',' || !(stream >> point.y))
                    return {};
            }
        }
        stream >> std::ws;
        if (!stream.eof() || !result.custom())
            return {};
        return result;
    }

    std::vector<ShapePoint> crossings() const {
        std::vector<ShapePoint> result;
        if (stroke.size() < 4 || stroke.size() > 128)
            return result;
        for (size_t i = 0; i < stroke.size(); ++i) {
            const auto a = stroke[i], b = stroke[(i + 1) % stroke.size()];
            const double ex = b.x - a.x, ey = b.y - a.y;
            for (size_t j = i + 2; j < stroke.size(); ++j) {
                if ((j + 1) % stroke.size() == i)
                    continue;
                const auto c = stroke[j], d = stroke[(j + 1) % stroke.size()];
                const double fx = d.x - c.x, fy = d.y - c.y;
                const double determinant = ex * fy - ey * fx;
                // Collinear overlap and retracing do not create a crossing star.
                if (!std::isfinite(determinant) || std::abs(determinant) < 1.e-10)
                    continue;
                const double dx = c.x - a.x, dy = c.y - a.y;
                const double t = (dx * fy - dy * fx) / determinant;
                const double u = (dx * ey - dy * ex) / determinant;
                if (t < -1.e-6 || t > 1.000001 || u < -1.e-6 || u > 1.000001)
                    continue;
                const ShapePoint point{static_cast<float>(a.x + t * ex), static_cast<float>(a.y + t * ey)};
                if (std::none_of(result.begin(), result.end(), [point](ShapePoint other) {
                    return std::hypot(point.x - other.x, point.y - other.y) < .0001f;
                }))
                    result.push_back(point);
            }
        }
        return result;
    }

    static Shape infinity() {
        std::array<ShapePoint, 128> points;
        constexpr double angle = -.48;
        for (size_t i = 0; i < points.size(); ++i) {
            const double t = 6.2831853071795864769 * static_cast<double>(i) / points.size();
            const double x = 120. * std::sin(t), y = 48. * std::sin(2. * t);
            points[i] = {static_cast<float>(x * std::cos(angle) - y * std::sin(angle)),
                         static_cast<float>(x * std::sin(angle) + y * std::cos(angle))};
        }
        return *from_points(points, true);
    }

    // Close the stroke, center its bounds, then retain the outermost boundary along each ray.
    // Drawing position and size do not become widget position or size.
    static std::optional<Shape> from_points(std::span<const ShapePoint> points, bool nebula = false) {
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
        double absolute_area = 0;
        double length = 0;
        for (size_t i = 0; i < points.size(); ++i) {
            const auto a = points[i];
            const auto b = points[(i + 1) % points.size()];
            const double ax = a.x - center_x, ay = a.y - center_y;
            const double bx = b.x - center_x, by = b.y - center_y;
            twice_area += ax * by - ay * bx;
            absolute_area += std::abs(ax * by - ay * bx);
            length += std::hypot(bx - ax, by - ay);
        }
        if (length < 24. || absolute_area < (std::max)(40., width * height * .05))
            return std::nullopt;

        Shape result;
        if (nebula) {
            // Keep sparse paths exact; bound dense freehand paths with arc-length resampling.
            std::vector<ShapePoint> path(points.begin(), points.end());
            if (path.size() > 1 && path.front() == path.back())
                path.pop_back();
            if (path.size() <= 128) {
                result.stroke = path;
            } else {
                double walked = 0;
                size_t edge = 0;
                for (size_t i = 0; i < 128; ++i) {
                    const double target = length * static_cast<double>(i) / 128.;
                    while (edge + 1 < path.size()) {
                        const auto a = path[edge], b = path[(edge + 1) % path.size()];
                        const double segment = std::hypot(b.x - a.x, b.y - a.y);
                        if (walked + segment >= target)
                            break;
                        walked += segment;
                        ++edge;
                    }
                    const auto a = path[edge], b = path[(edge + 1) % path.size()];
                    const double segment = std::hypot(b.x - a.x, b.y - a.y);
                    const double fraction = segment > 0 ? (target - walked) / segment : 0;
                    result.stroke.push_back({static_cast<float>(a.x + fraction * (b.x - a.x)),
                                             static_cast<float>(a.y + fraction * (b.y - a.y))});
                }
            }
            double maximum = 0;
            for (const auto point : result.stroke)
                maximum = (std::max)(maximum, std::hypot(point.x - center_x, point.y - center_y));
            if (maximum < 1.e-6)
                return std::nullopt;
            for (auto& point : result.stroke) {
                point.x = static_cast<float>((point.x - center_x) * .9 / maximum);
                point.y = static_cast<float>((point.y - center_y) * .9 / maximum);
            }
            if (!result.crossings().empty()) {
                result.make_stroke_envelope();
                return result;
            }
            result.stroke.clear();
        }
        if (std::abs(twice_area) < (std::max)(40., width * height * .05))
            return std::nullopt;

        constexpr double full_turn = 6.2831853071795864769;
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

private:
    bool valid_stroke() const {
        if (stroke.empty())
            return true;
        return stroke.size() >= 3 && stroke.size() <= 128 &&
               std::all_of(stroke.begin(), stroke.end(), [](ShapePoint point) {
                   return point.x * point.x + point.y * point.y <= 1.f;
               });
    }

    void make_stroke_envelope() {
        constexpr double padding = .08;
        for (size_t i = 0; i < radii.size(); ++i) {
            const double angle = 6.2831853071795864769 * static_cast<double>(i) / radii.size();
            const double dx = std::cos(angle), dy = std::sin(angle);
            double radius = .25;
            for (size_t j = 0; j < stroke.size(); ++j) {
                const auto a = stroke[j], b = stroke[(j + 1) % stroke.size()];
                // Each endpoint disc and the two offset sides form a segment capsule.
                const double along = a.x * dx + a.y * dy, across = a.x * dy - a.y * dx;
                if (std::abs(across) <= padding)
                    radius = (std::max)(radius, along + std::sqrt(padding * padding - across * across));
                const double ex = b.x - a.x, ey = b.y - a.y;
                const double length = std::hypot(ex, ey);
                if (length < 1.e-10)
                    continue;
                for (const double sign : {-1., 1.}) {
                    const double ax = a.x - sign * ey * padding / length;
                    const double ay = a.y + sign * ex * padding / length;
                    const double denominator = dx * ey - dy * ex;
                    if (std::abs(denominator) < 1.e-10)
                        continue;
                    const double distance = (ax * ey - ay * ex) / denominator;
                    const double fraction = (ax * dy - ay * dx) / denominator;
                    if (distance > 0 && fraction >= 0 && fraction <= 1)
                        radius = (std::max)(radius, distance);
                }
            }
            // A small angular guard keeps linear interpolation between rays conservative.
            radii[i] = static_cast<float>((std::min)(1., radius + .008));
        }
    }
};
} // namespace studio
