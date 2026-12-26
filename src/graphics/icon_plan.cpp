#include "icon_plan.hpp"
#include "contour.hpp"
#include "nebula_contour.hpp"
#include <dwrite.h>
#include <wrl/client.h>
#include <algorithm>
#include <cmath>
#include <numbers>

namespace studio {
namespace {
constexpr float rim = 14.f;
struct Span {
    float left, right;
};

// Project every piece of boundary crossing the strip onto X. Only gaps between
// those projections can contain a whole cell, including the two caption lines.
struct Outline {
    std::array<ShapePoint, 128> edge;
    float top = 800, bottom = 0;
    explicit Outline(const Shape& shape, SpaceStyle material) {
        const bool custom = shape.custom();
        const bool cloud = material == SpaceStyle::Nebula;
        // Keep text and hit cells on the disk, away from the luminous loops.
        const float inset = cloud && shape.stroke.empty() ? .86f : title_radius_scale(material);
        for (int i = 0; i < 128; ++i) {
            const auto theta = i * std::numbers::pi_v<float> / 64;
            const auto boundary = cloud ? 384.f * nebula::open[i] / nebula::open_extent :
                                  material == SpaceStyle::Drop ? water::open[i] : 384.f;
            const auto r = (custom ? 384.f * shape.radii[i] : boundary) * inset;
            edge[i] = {400.f + r * std::cos(theta), 400.f + r * std::sin(theta)};
            top = std::min(top, edge[i].y);
            bottom = std::max(bottom, edge[i].y);
        }
    }
    bool inside(float x, float y) const {
        bool in = false;
        auto a = edge.back();
        for (auto b : edge) {
            if ((a.y > y) != (b.y > y) && x < a.x + (b.x - a.x) * (y - a.y) / (b.y - a.y))
                in = !in;
            a = b;
        }
        return in;
    }
    template <class Emit> void spans(float y0, float y1, float pad, const Box& title, Emit emit) const {
        std::array<Span, 130> blocked;
        int n = 0;
        const float low = y0 - pad, high = y1 + pad;
        auto prev = edge.back();
        for (auto next : edge) {
            auto a = prev, b = next;
            prev = next;
            if (a.y > b.y)
                std::swap(a, b);
            if (b.y < low || a.y > high)
                continue;
            const float dx = b.x - a.x, dy = b.y - a.y;
            float left = a.x, right = b.x;
            if (dy > 0) {
                if (a.y < low)
                    left += dx * (low - a.y) / dy;
                if (b.y > high)
                    right -= dx * (b.y - high) / dy;
            }
            blocked[n++] = {std::min(left, right) - pad, std::max(left, right) + pad};
        }
        if (!title.empty() && title.bottom > y0 && title.top < y1)
            blocked[n++] = {title.left, title.right};
        std::sort(blocked.begin(), blocked.begin() + n, [](Span a, Span b) { return a.left < b.left; });
        float last = 0;
        for (int i = 0; i < n; ++i) {
            const auto gap = blocked[i].left;
            if (gap > last && inside((gap + last) * .5f, (y0 + y1) * .5f))
                emit(last, gap);
            last = std::max(last, blocked[i].right);
        }
    }
    bool contains(Box box, float pad, Box title = {}) const {
        bool fits = false;
        spans(box.top, box.bottom, pad, title, [&](float l, float r) {
            if (l <= box.left && box.right <= r)
                fits = true;
        });
        return fits;
    }
};

ShapePoint measure(const std::wstring& name, const TitleStyle& style) {
    using Microsoft::WRL::ComPtr;
    ComPtr<IDWriteFactory> factory;
    ComPtr<IDWriteTextFormat> format;
    ComPtr<IDWriteTextLayout> layout;
    DWRITE_TEXT_METRICS metrics{};
    if (SUCCEEDED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                      reinterpret_cast<IUnknown**>(factory.GetAddressOf()))) &&
        SUCCEEDED(factory->CreateTextFormat(
            style.font.c_str(), nullptr, style.bold ? DWRITE_FONT_WEIGHT_BOLD : DWRITE_FONT_WEIGHT_NORMAL,
            style.italic ? DWRITE_FONT_STYLE_ITALIC : DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
            static_cast<float>(style.size), L"ru-RU", &format)) &&
        SUCCEEDED(format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP)) &&
        SUCCEEDED(factory->CreateTextLayout(name.c_str(), static_cast<UINT32>(name.size()), format.Get(),
                                            16384, 512, &layout)) &&
        SUCCEEDED(layout->GetMetrics(&metrics)))
        return {std::max(1.f, metrics.width), metrics.height};
    return {static_cast<float>(name.size()) * style.size, style.size * 1.5f};
}
Box title_box(const IconPlan& plan, const Outline& outline) {
    const auto& style = plan.style;
    if (!style.visible || plan.name.empty())
        return {};
    const auto [width, height] = measure(plan.name, style);
    if (plan.material == SpaceStyle::Drop && !plan.shape.custom() && style == TitleStyle{}) {
        const float half = std::min(width * .55f, 178.f);
        return {398 - half, 116, 398 + half, 180};
    }
    // Even on the smallest hand-drawn shape, keep a strip for a selectable item.
    const float minimum = plan.shape.custom()
                              ? 384.f * *std::min_element(plan.shape.radii.begin(), plan.shape.radii.end())
                              : 330.f;
    float scale = std::min({1.f, 633.6f / width, minimum * .8f / height});
    const float span = 7.68f * title_radius_scale(plan.material);
    auto box = [&](float t) {
        const float x = 400 + (style.x - 50) * span * t, y = 400 + (style.y - 50) * span * t;
        return Box{x - width * scale * .5f, y - height * scale * .5f, x + width * scale * .5f,
                   y + height * scale * .5f};
    };
    while (!outline.contains(box(0), 3) && scale > .01f)
        scale *= .9f;
    if (outline.contains(box(1), 3))
        return box(1);
    float lo = 0, hi = 1;
    for (int i = 0; i < 12; ++i) {
        const float mid = (lo + hi) * .5f;
        (outline.contains(box(mid), 3) ? lo : hi) = mid;
    }
    return box(lo);
}
Box reserve(Box title) {
    if (title.empty())
        return {};
    return {title.left - 5, title.top - 4, title.right + 5, title.bottom + 4};
}
Box cell(const IconGrid& g, ShapePoint p) {
    const float y = p.y + g.lift();
    return {p.x - g.width * .48f, y - g.height * .48f, p.x + g.width * .48f, y + g.height * .48f};
}
struct Rows {
    std::vector<ShapePoint> slots;
    std::vector<int> starts;
    int widest = 0;
    void append(int begin) {
        const int length = static_cast<int>(slots.size()) - begin;
        if (!length)
            return;
        starts.push_back(begin);
        widest = std::max(widest, length);
    }
};
Rows pack(const Outline& outline, const IconGrid& g, Box title) {
    Rows best;
    const bool header = !title.empty() && title.right - title.left >= 800;
    const float start = header ? std::max(outline.top + rim, title.bottom) : outline.top + rim;
    const float available = outline.bottom - rim - start - .1f;
    if (g.height <= 0 || available < g.height)
        return best;
    const float spare = std::fmod(available, g.height);
    const float middle = start + available * .5f;
    float score = 1e9f;
    // Shift the row lattice, not individual icons. Include both edge-aligned
    // phases and the centered phase, even when the remaining strip is tiny.
    for (int phase = 0; phase <= 26; ++phase) {
        const float offset = phase == 0 ? spare * .5f : phase == 1 ? spare : g.height * (phase - 2) / 25.f;
        Rows candidate;
        for (float y = start + offset; y + g.height <= outline.bottom - rim + .001f; y += g.height) {
            const int begin = static_cast<int>(candidate.slots.size());
            outline.spans(y, y + g.height, rim, title, [&](float left, float right) {
                const int cells = static_cast<int>((right - left) / g.width);
                if (!cells)
                    return;
                const float spacing = std::min(g.width * 1.14f, (right - left) / cells);
                for (int i = 0; i < cells; ++i)
                    candidate.slots.push_back({(left + right) * .5f + (i - (cells - 1) * .5f) * spacing,
                                               y + g.height * .5f - g.lift()});
            });
            candidate.append(begin);
        }
        if (candidate.slots.empty())
            continue;
        const float bias =
            std::abs((candidate.slots.front().y + candidate.slots.back().y) * .5f + g.lift() - middle);
        if (candidate.slots.size() > best.slots.size() ||
            (candidate.slots.size() == best.slots.size() && bias < score)) {
            score = bias;
            best = std::move(candidate);
        }
    }
    return best;
}

// Keep sparse collections together if the complete centered block fits.
Rows compact(const Outline& outline, const IconGrid& g, Box title, int count, bool nebula) {
    Rows result;
    const float aspect = nebula ? 1.4f : 1.6f;
    const int columns = std::min(count, static_cast<int>(std::ceil(std::sqrt(aspect * count))));
    const int rows = (count + columns - 1) / columns;
    for (int row = 0; row < rows; ++row) {
        const int cells = std::min(columns, count - row * columns);
        for (int i = 0; i < cells; ++i) {
            const ShapePoint p{400.f + (i - (cells - 1) * .5f) * g.width,
                               426.f + (row - (rows - 1) * .5f) * g.height - g.lift()};
            if (!outline.contains(cell(g, p), rim, title))
                return {};
            result.slots.push_back(p);
        }
        result.append(row * columns);
    }
    return result;
}
// The glass indicator lives in the reserved rim. Follow the actual right
// edge, including the slope of a triangle, without taking a column away.
void scroll_track(IconPlan& plan, const Outline& outline, Box title) {
    const float mid = (outline.top + outline.bottom) * .5f;
    const float half = std::min(95.f, (outline.bottom - outline.top) * .15f);
    std::vector<ShapePoint> run;
    for (int i = 0; i <= 64; ++i) {
        const float y = mid - half + 2 * half * i / 64;
        float x = 0;
        outline.spans(y, y, 8.f, {}, [&](float, float end) { x = end; });
        const bool overlap =
            !title.empty() && y > title.top && y < title.bottom && x > title.left && x < title.right;
        if (!x || overlap || (!run.empty() && std::abs(run.back().x - x) > 18)) {
            if (run.size() > plan.track.size())
                plan.track = run;
            run.clear();
        }
        if (x && !overlap)
            run.push_back({x, y});
    }
    if (run.size() > plan.track.size())
        plan.track = std::move(run);
}
} // namespace
int IconPlan::offset(int row) const {
    const int rows = static_cast<int>(starts.size());
    return (row / rows) * capacity() + starts[row % rows];
}
int IconPlan::stop(int offset) const {
    return offset / capacity() * static_cast<int>(starts.size()) +
           static_cast<int>(std::lower_bound(starts.begin(), starts.end(), offset % capacity()) -
                            starts.begin());
}
bool IconPlan::fits(const IconGrid& g, ShapePoint center) const {
    return Outline(shape, material).contains(cell(g, center), rim, reserve(title));
}

void prepare_grid(IconGrid& grid, const Space& space, float open_pixels, float pixels_per_dip,
                  int desktop_size) {
    const auto& shape = space.effective_open_shape();
    const int count = static_cast<int>(space.items.size());
    const int dip = space.icon_mode == IconMode::Adaptive ? 0
                    : space.icon_mode == IconMode::Small  ? 32
                    : space.icon_mode == IconMode::Medium ? 48
                    : space.icon_mode == IconMode::Large  ? 96
                                                          : std::clamp(desktop_size, 1, 512);
    const float unit = 768.f / std::max(1.f, std::round(open_pixels / pixels_per_dip * 256.f) / 256.f);
    if (const auto& p = grid.plan; p && p->unit == unit && p->dip == dip && p->count == count &&
                                   p->shape == shape && p->style == space.open_title &&
                                   p->material == space.style && p->name == space.name)
        return;
    auto plan = std::make_shared<IconPlan>();
    plan->unit = unit;
    plan->dip = dip;
    plan->count = count;
    plan->shape = shape;
    plan->material = space.style;
    plan->style = space.open_title;
    plan->name = space.name;
    const Outline outline(plan->shape, plan->material);
    plan->title = title_box(*plan, outline);
    auto title = reserve(plan->title);
    if (!title.empty() &&
        (title.top + title.bottom) * .5f < outline.top + (outline.bottom - outline.top) * .24f) {
        title.left = 0;
        title.right = 800;
    }
    IconGrid g;
    auto metrics = [&](float scale) {
        const float u = dip ? unit * scale : scale;
        g.icon = (dip ? dip : 82.f) * u;
        g.width = (dip ? std::max(60, dip + 16) : 142.f) * u;
        g.height = (dip ? dip + 37.f : 152.f) * u;
        g.font = (dip ? 12.f : 19.f) * u;
    };
    auto build = [&](float scale) {
        metrics(scale);
        return pack(outline, g, title);
    };
    const bool named = space.style == SpaceStyle::Nebula && space.open_nebula != NebulaPreset::Classic;
    const int goal = named && space.icon_mode == IconMode::Desktop ? std::clamp(count, 1, 6)
                      : dip ? 1 : std::clamp(count, 1, 36);
    auto rows = build(1);
    // Keep the default collection clear of the two bright diagonal lobes.
    // Explicit icon sizes and hand-drawn shapes still use the full packing algorithm.
    if (space.cosmic() && (named || !shape.custom()) && space.icon_mode == IconMode::Desktop &&
        count > 0 && rows.slots.size() <= 6) {
        const auto original = g;
        const int visible = std::min(count, 6);
        const int steps = space.style == SpaceStyle::Nebula ? 12 : 20;
        for (int step = 0; step <= steps; ++step) {
            metrics(1.f - step * .025f);
            auto centered = compact(outline, g, title, visible, true);
            if (!centered.slots.empty()) {
                rows = std::move(centered);
                break;
            }
            g = original;
        }
    }
    if (static_cast<int>(rows.slots.size()) < goal) {
        // Even a 1 DIP surface may need more than sixteen halvings.
        float high = 1;
        while (high > 1e-6f && static_cast<int>(build(high * .5f).slots.size()) < goal)
            high *= .5f;
        float low = high * .5f;
        for (int i = 0; i < 16; ++i) {
            const float mid = (low + high) * .5f;
            if (static_cast<int>(build(mid).slots.size()) >= goal)
                low = mid;
            else
                high = mid;
        }
        rows = build(low);
    }
    if (rows.slots.empty()) {
        // Keep indices valid if even the minimum scale fails on a degenerate outline.
        rows.slots.push_back({400, 400});
        rows.append(0);
    }
    if (count > static_cast<int>(rows.slots.size())) {
        scroll_track(*plan, outline, title);
    } else if (count > 0 && (space.cosmic() || count < static_cast<int>(rows.slots.size()))) {
        auto centered = compact(outline, g, title, count, space.cosmic());
        if (!centered.slots.empty())
            rows = std::move(centered);
    }
    g.columns = rows.widest;
    g.rows = static_cast<int>(rows.starts.size());
    plan->slots = std::move(rows.slots);
    plan->starts = std::move(rows.starts);
    plan->last_row = plan->stop(std::max(0, count - plan->capacity()));
    g.plan = std::move(plan);
    grid = std::move(g);
}
} // namespace studio
