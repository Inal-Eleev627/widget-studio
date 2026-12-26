#include "layout.hpp"
#include "contour.hpp"
#include "nebula_contour.hpp"
#include "solar_contour.hpp"
#include "icon_plan.hpp"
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
    const auto visible = index - f.first(count);
    if (!g.plan)
        return slot(std::min(count, 36), visible);
    const auto point = g.plan->slots.at(static_cast<size_t>(visible));
    return {point.x, point.y, g.icon / 82.f};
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
    const float lift = 22.f * cell.scale;
    const auto p = points[i];
    for (size_t j = 0; j < points.size(); ++j)
        if (static_cast<int>(j) != i && std::abs(points[j].x - p.x) < w * .96f &&
            std::abs(points[j].y - p.y) < h * .96f)
            return false;
    if (g.plan)
        return g.plan->fits(g, p);
    // Unconfigured frames retain the original artwork's coordinate system.
    const auto& shape = space.effective_open_shape();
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
    if (grid.plan && grid.plan->count == count)
        return grid.plan->last_row;
    if (grid.plan)
        return grid.plan->stop(std::max(0, count - grid.plan->capacity()));
    const int cols = columns(count);
    return std::max(0, (count + cols - 1) / cols - 6);
}
int Frame::first(int count) const {
    if (row <= 0)
        return 0;
    const int stop = std::clamp(row, 0, overflow(count));
    if (grid.plan)
        return std::min(grid.plan->offset(stop), std::max(0, count - grid.plan->capacity()));
    return stop * columns(count);
}
int Frame::last(int count) const {
    const int begin = first(count);
    return begin + std::min(count - begin, grid.plan ? grid.plan->capacity() : 36);
}
bool Frame::wheel(int delta, int count) {
    const int end = overflow(count);
    if (progress < .99f || !end)
        return false;
    wheel_delta += delta;
    const int before = std::clamp(row, 0, end);
    row = std::clamp(before - wheel_delta / WHEEL_DELTA, 0, end);
    wheel_delta %= WHEEL_DELTA;
    return row != before;
}
void Frame::reveal(int index, int count) {
    if (index < 0 || index >= count)
        return;
    if (grid.plan) {
        if (index < first(count))
            row = std::max(0, grid.plan->stop(index + 1) - 1);
        else if (index >= last(count))
            row = grid.plan->stop(index - grid.plan->capacity() + 1);
        row = std::clamp(row, 0, overflow(count));
    } else {
        const int target = index / columns(count);
        row = std::clamp(std::clamp(row, target - 5, target), 0, overflow(count));
    }
    wheel_delta = 0;
}
int Frame::adjacent(int index, int count, int direction) {
    if (index < 0 || index >= count)
        return std::max(0, count - 1);
    if (!grid.plan)
        return index + direction * columns(count);
    reveal(index, count);
    const auto current = water::slot(*this, count, index);
    const auto nearest = [&](bool scrolled) {
        float best = 1e9f;
        int target = index;
        for (int i = first(count), end = last(count); i < end; ++i) {
            const auto v = water::slot(*this, count, i);
            const float distance = (v.y - current.y) * direction;
            if (scrolled ? (i - index) * direction <= 0 : distance < grid.height * .45f)
                continue;
            const float score = (scrolled ? -distance : distance) * 1000.f + std::abs(v.x - current.x);
            if (score < best) {
                best = score;
                target = i;
            }
        }
        return target;
    };
    const int next = nearest(false);
    if (next != index)
        return next;
    const int before = row;
    row = std::clamp(row + direction, 0, overflow(count));
    return row == before ? index : nearest(true);
}
void configure_icons(Frame& f, const Space& space, float open_pixels, float pixels_per_dip,
                     int desktop_size) {
    if (open_pixels > 0 && pixels_per_dip > 0) {
        prepare_grid(f.grid, space, open_pixels, pixels_per_dip, desktop_size);
        f.content_zoom = f.zoom;
        f.row = std::clamp(f.row, 0, f.overflow(static_cast<int>(space.items.size())));
    } else
        f.grid = {};
    water::resolve_positions(f, space);
}
namespace {
struct CaptionMetrics {
    float em;
    int gap, height, width;
};
CaptionMetrics caption_metrics(const Space& space, float closed, float scale) {
    // At the default size use a 9 pt desktop caption, independent of the water diameter.
    const float em = space.closed_title.size * (12.f / 44.f) * scale;
    return {em, std::max(1, static_cast<int>(std::lround(3 * scale))),
            static_cast<int>(std::ceil(1.55f * em)) + 2,
            static_cast<int>(std::ceil(std::max(closed, 100 * scale)))};
}
} // namespace
SurfaceSize surface_size(const Space& space, int closed, int opened, float dpi_scale, int limit) {
    if (!space.title_below || !space.closed_title.visible)
        return {closed, std::max(closed, opened) + 2};
    const auto m = caption_metrics(space, static_cast<float>(closed), dpi_scale);
    const int extra = m.gap + m.height + 2;
    closed = std::min(closed, std::max(1, limit - extra));
    return {closed, std::max({closed + 2 * extra, opened, m.width}) + 2};
}
void set_diameters(Frame& f, float closed, float opened, const Space* space, float dpi_scale) {
    const float t = water::spread(f.progress);
    const float diameter = std::lerp(closed, opened, t);
    f.zoom = diameter * 800.f / (f.side * std::lerp(290.34f, 768.f, t));
    f.content_zoom = f.zoom;
    const auto* closed_form = space ? &space->effective_closed_shape() : nullptr;
    const auto* open_form = space ? &space->effective_open_shape() : nullptr;
    const bool a = closed_form && closed_form->custom(), b = open_form && open_form->custom();
    const bool cosmic = space && space->cosmic();
    f.custom = cosmic || (a && t < 1) || (b && t > 0);
    if (f.custom && b && !f.grid.plan)
        f.content_zoom *= *std::min_element(open_form->radii.begin(), open_form->radii.end());
    if (f.custom)
        for (size_t i = 0; i < f.contour.size(); ++i) {
            float idle = water::rest[i], full = water::open[i];
            if (cosmic && space->style == SpaceStyle::Nebula) {
                idle = 145.17f * nebula::rest[i] / nebula::rest_extent;
                full = 384.f * nebula::open[i] / nebula::open_extent;
            } else if (cosmic) {
                idle = 145.17f * solar::boundary(space->style, false, i);
                const bool waves = space->style == SpaceStyle::Nova && space->ripple && space->blur > 0;
                full = waves ? 384.f : 384.f * solar::boundary(space->style, true, i);
            }
            f.contour[i] = std::lerp(a ? 145.17f * closed_form->radii[i] : idle,
                                     b ? 384.f * open_form->radii[i] : full, t);
        }
    f.caption = {};
    if (space && space->title_below && space->closed_title.visible && f.progress < .24f) {
        const auto m = caption_metrics(*space, closed, dpi_scale);
        const auto base = bottom_point(f);
        const LONG width = std::min(f.side, m.width);
        const LONG left = std::clamp(base.x - width / 2, 0L, f.side - width);
        const LONG top = base.y + m.gap;
        f.caption = {left, top, left + width, std::min<LONG>(f.side, top + m.height)};
        f.caption_em = m.em;
    }
}
float radius(const Frame& f, int index) {
    const auto i = index & 127;
    return f.custom ? f.contour[i] : std::lerp(water::rest[i], water::open[i], water::spread(f.progress));
}
float reference_radius(const Frame& f) {
    return std::lerp(145.17f, 384.f, water::spread(f.progress)) * f.zoom * f.side / 800.f;
}
const std::array<ShapePoint, 128>& water::directions() {
    static const auto rays = [] {
        std::array<ShapePoint, 128> result{};
        for (int i = 0; i < 128; ++i) {
            const auto angle = i * std::numbers::pi_v<float> / 64.f;
            result[i] = {std::cos(angle), std::sin(angle)};
        }
        return result;
    }();
    return rays;
}
POINT bottom_point(const Frame& f) {
    const auto& rays = water::directions();
    float bottom = -1.f, first = 0, last = 0;
    int previous = -1;
    for (int i = 0; i <= 64; ++i) {
        const float k = radius(f, i) * f.zoom * f.side / 800.f;
        const float y = k * rays[i].y;
        // Preset edges are sampled across many rays. Allow for float round-off.
        if (y > bottom + .002f) {
            bottom = y;
            first = last = k * rays[i].x;
            previous = i;
        } else if (previous == i - 1 && std::abs(y - bottom) <= .002f) {
            // Separate tips of equal height do not form a horizontal edge.
            last = k * rays[i].x;
            previous = i;
        }
    }
    return {std::lround((f.side + first + last) * .5f), std::lround(f.side * .5f + bottom)};
}
POINT snap_center(const Frame& f, RECT work, POINT rest, DesktopGrid grid) {
    const POINT base = bottom_point(f);
    const auto low = fit_center(f, work, {work.left, work.top});
    const auto high = fit_center(f, work, {work.right, work.bottom});
    auto snap = [](LONG value, LONG start, LONG end, LONG origin, LONG step) {
        if (step > 0) {
            const auto first = std::ceil((start - origin) / static_cast<double>(step));
            const auto last = std::floor((end - origin) / static_cast<double>(step));
            if (first <= last) {
                const auto index = std::round((value - origin) / static_cast<double>(step));
                return origin + step * static_cast<LONG>(std::clamp(index, first, last));
            }
        }
        return std::clamp(value, start, end);
    };
    return {snap(rest.x, low.x, high.x, grid.origin.x - base.x + f.side / 2, grid.step.x),
            snap(rest.y, low.y, high.y, grid.origin.y - base.y + f.side / 2, grid.step.y)};
}
POINT fit_center(const Frame& f, RECT work, POINT rest) {
    // Use the visible silhouette, not the transparent margins of the shared surface.
    const auto& rays = water::directions();
    const float r = reference_radius(f);
    const bool caption = f.progress == 0 && !IsRectEmpty(&f.caption);
    if (!caption && rest.x - r >= work.left && rest.x + r <= work.right && rest.y - r >= work.top &&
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
    if (caption) {
        left = std::min(left, f.caption.left - f.side * .5f);
        right = std::max(right, f.caption.right - f.side * .5f);
        bottom = std::max(bottom, f.caption.bottom - f.side * .5f);
    }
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

bool toggle_target(const Space& space, const Frame& f, POINT p, bool expanded) {
    if (!space.open_on_click || !inside(f, p))
        return false;
    if (!expanded)
        return true;
    if (f.progress < .99f || p.y >= f.side / 2)
        return false;
    // Measure the upper quarter of the silhouette, excluding transparent canvas margins.
    const auto& rays = water::directions();
    const auto& contour = f.custom ? f.contour : water::open;
    float top = 0, bottom = 0;
    for (int i = 0; i < 128; ++i) {
        const float y = contour[i] * rays[i].y;
        top = std::min(top, y);
        bottom = std::max(bottom, y);
    }
    const float limit = f.side * (.5f + std::lerp(top, bottom, .25f) * f.zoom / 800.f);
    return p.y <= limit && item_at(space, f, p) < 0;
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
            if (std::abs(dx) < f.grid.width * .49f && std::abs(dy - f.grid.lift()) < f.grid.height * .49f)
                return i;
        } else if (std::abs(dx) < 83 * k && dy >= -54 * k && dy <= 98 * k)
            return i;
    }
    return -1;
}
} // namespace studio
