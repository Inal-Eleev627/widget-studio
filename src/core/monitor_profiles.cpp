#include "monitor_profiles.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <unordered_set>

namespace studio::monitors {
namespace {
const Binding* binding(const Settings& settings, const std::wstring& id) {
    for (const auto& b : settings.bindings)
        if (b.id == id)
            return &b;
    return nullptr;
}

RECT footprint(POINT p, SIZE size) {
    const LONG x = p.x - size.cx / 2, y = p.y - size.cy / 2;
    return {x, y, x + size.cx, y + size.cy};
}

bool available(RECT box, RECT work, const std::vector<RECT>& occupied) {
    if (box.left < work.left || box.top < work.top || box.right > work.right || box.bottom > work.bottom)
        return false;
    return std::none_of(occupied.begin(), occupied.end(), [&](RECT r) {
        return r.left < box.right && box.left < r.right && r.top < box.bottom && box.top < r.bottom;
    });
}

// Try the desired coordinates first. Obstacle edges supply candidate rows and columns
// when a scaled position falls between occupied desktop cells.
bool fit(Entry& e, RECT work, const std::vector<RECT>& occupied) {
    const auto [width, height] = e.size;
    if (width > work.right - work.left || height > work.bottom - work.top)
        return false;
    const auto x = std::clamp(e.point.x - width / 2, work.left, work.right - width);
    const auto y = std::clamp(e.point.y - height / 2, work.top, work.bottom - height);
    std::vector<LONG> rows{y, work.top, work.bottom - height};
    for (const auto& box : occupied) {
        rows.push_back(box.top - height);
        rows.push_back(box.bottom);
    }
    std::sort(rows.begin(), rows.end(), [y](LONG a, LONG b) {
        return std::pair{std::abs(a - y), a} < std::pair{std::abs(b - y), b};
    });
    rows.erase(std::unique(rows.begin(), rows.end()), rows.end());
    LONG best = LONG_MAX;
    for (auto row : rows) {
        if (row < work.top || row + height > work.bottom || std::abs(row - y) >= best)
            continue;
        std::vector<std::pair<LONG, LONG>> spans;
        for (auto r : occupied)
            if (r.top < row + height && r.bottom > row)
                spans.emplace_back(r.left, r.right);
        std::sort(spans.begin(), spans.end());
        LONG left = work.left;
        auto try_gap = [&](LONG right) {
            if (left + width > right)
                return;
            LONG col = std::clamp(x, left, right - width);
            LONG distance = std::abs(row - y) + std::abs(col - x);
            if (distance < best) {
                best = distance;
                e.point = {col + width / 2, row + height / 2};
            }
        };
        for (const auto& [start, end] : spans) {
            try_gap(std::min(start, work.right));
            left = std::max(left, end);
        }
        try_gap(work.right);
    }
    return best != LONG_MAX;
}

Shape monitor_shape(RECT r) {
    // Smooth superellipse with the long axis aligned to the physical monitor.
    const double aspect = std::clamp(double(r.right - r.left) / std::max(1L, r.bottom - r.top), .36, 2.8);
    const double a = std::min(1., aspect), b = std::min(1., 1. / aspect);
    Shape shape;
    for (size_t i = 0; i < shape.radii.size(); ++i) {
        const double t = i * (2 * std::numbers::pi / shape.radii.size());
        const double x = std::cos(t) / a, y = std::sin(t) / b;
        shape.radii[i] = static_cast<float>(std::pow(std::pow(x, 6) + std::pow(y, 6), -1. / 6));
    }
    const auto peak = *std::max_element(shape.radii.begin(), shape.radii.end());
    for (auto& radius : shape.radii)
        radius = std::clamp(radius / peak, .25f, 1.f);
    return shape;
}
} // namespace

std::wstring profile_name(const Settings& settings, const Profile& p) {
    const auto* b = binding(settings, p.source.id);
    if (b && !b->name.empty())
        return b->name;
    return (ui::english ? L"Monitor " : L"Монитор ") + std::to_wstring(p.source.number);
}

const Screen* select(const Settings& settings, const Profile& p, std::span<const Screen> devices) {
    const auto* b = binding(settings, p.source.id);
    const Screen* candidate = nullptr;
    int count = 0;
    for (const auto& d : devices) {
        if (d.id == p.active)
            return &d;
        if (d.id == p.source.id || (b && std::ranges::find(b->devices, d.id) != b->devices.end())) {
            if (!candidate || (b && b->preferred == d.id))
                candidate = &d;
            ++count;
        }
    }
    if (!settings.automatic || (count > 1 && (!b || candidate->id != b->preferred)))
        return nullptr;
    return candidate;
}

Plan plan(const Profile& p, const Screen& screen, std::span<const Entry> occupied) {
    const RECT from = p.source.work, to = screen.work;
    if (IsRectEmpty(&from) || IsRectEmpty(&to) || !p.source.dpi || !screen.dpi)
        return {Fit::Insufficient};
    std::unordered_set<std::wstring_view> moving;
    for (auto& e : p.entries)
        if (!e.placed)
            moving.insert(e.id);
    std::vector<RECT> boxes;
    for (auto& e : occupied) {
        RECT clipped{};
        auto box = footprint(e.point, e.size);
        if (!moving.contains(e.id) && IntersectRect(&clipped, &box, &to))
            boxes.push_back(clipped);
    }
    Plan result;
    std::vector<Entry> displaced;
    auto scale = [&](LONG v) { return MulDiv(v, screen.dpi, p.source.dpi); };
    for (auto e : p.entries) {
        if (e.placed)
            continue;
        const LONG x = e.point.x - from.left, y = e.point.y - from.top;
        e.point = {to.left + scale(x), to.top + scale(y)};
        e.size = {std::max(1, scale(e.size.cx)), std::max(1, scale(e.size.cy))};
        const auto box = footprint(e.point, e.size);
        if (available(box, to, boxes)) {
            boxes.push_back(box);
            result.items.push_back(std::move(e));
        } else {
            e.point = {to.left + MulDiv(x, to.right - to.left, from.right - from.left),
                       to.top + MulDiv(y, to.bottom - to.top, from.bottom - from.top)};
            displaced.push_back(std::move(e));
        }
    }
    for (auto& e : displaced) {
        if (!fit(e, to, boxes))
            return {Fit::Insufficient};
        result.fit = Fit::Partial;
        boxes.push_back(footprint(e.point, e.size));
        result.items.push_back(std::move(e));
    }
    return result;
}

Spaces temporary_spaces(const Settings& settings, const State& state, const Screen& primary,
                        std::span<const Entry> occupied) {
    Spaces result;
    if (!settings.enabled || !settings.temporary)
        return result;
    std::vector<RECT> boxes;
    for (auto& e : occupied)
        boxes.push_back(footprint(e.point, e.size));
    const auto work = primary.work;
    const LONG gap = std::max(8, MulDiv(10, primary.dpi, 96));
    const LONG width = std::max(180, MulDiv(100, primary.dpi, 96)) + gap;
    const LONG margin = std::max(gap, (work.bottom - work.top) / 12);
    for (const auto& p : state.profiles) {
        if (!p.pending || std::ranges::none_of(p.entries, [](const auto& e) { return !e.placed; }))
            continue;
        if (result.empty() || !settings.combined) {
            auto& drop = result.emplace_back();
            drop.monitor_profile = settings.combined ? L"*" : p.source.id;
            drop.id = L"monitor:" + drop.monitor_profile;
            drop.name = settings.combined ? (ui::english ? L"Monitors" : L"Мониторы") : profile_name(settings, p);
            drop.size = 180;
            drop.expanded_size = 1200;
            drop.tint = settings.tint;
            drop.closed_title.visible = drop.title_below = true;
            const auto r = IsRectEmpty(&p.source.bounds) ? p.source.work : p.source.bounds;
            drop.closed_shape = drop.open_shape = monitor_shape(r);
            const LONG half = std::lround(90.f * drop.closed_shape.radii[32]);
            const LONG height = half * 2 + MulDiv(26, primary.dpi, 96) + gap;
            const LONG right = work.right - width / 2 - gap;
            const auto fallback = static_cast<LONG>(result.size() - 1);
            const LONG rows = std::max(1L, (work.bottom - work.top - margin) / height);
            POINT best{right - (fallback / rows) * width, work.top + margin + half + (fallback % rows) * height};
            bool found = false;
            for (LONG x = right; x >= work.left + width / 2 && !found; x -= width)
                for (LONG y = work.top + margin; y + height <= work.bottom; y += gap) {
                    const RECT box{x - width / 2, y, x - width / 2 + width, y + height};
                    if (available(box, work, boxes)) {
                        boxes.push_back(box);
                        best = {x, y + half};
                        found = true;
                        break;
                    }
                }
            drop.x = best.x;
            drop.y = best.y;
        }
        auto& drop = result.back();
        const auto area = p.source.work;
        const float span = 570.f / std::max({1L, area.right - area.left, area.bottom - area.top});
        for (const auto& e : p.entries) {
            if (e.placed)
                continue;
            Item item{e.name, e.path.empty() ? e.id : e.path, -1};
            if (!settings.combined) {
                item.placement.x = std::lround(400 + (e.point.x - (area.left + area.right) * .5f) * span);
                item.placement.y = std::lround(400 + (e.point.y - (area.top + area.bottom) * .5f) * span);
            }
            drop.items.push_back(std::move(item));
        }
    }
    return result;
}


// Reconcile identities before assigning new objects by position. Explorer may have
// already moved every missing display's icons into the primary work area.
void observe(State& state, std::span<const Screen> devices, std::span<const Entry> live, bool explicit_move) {
    std::unordered_map<std::wstring_view, const Entry*> current;
    for (auto& e : live)
        current.emplace(e.id, &e);
    std::unordered_set<std::wstring> retained;
    for (auto& p : state.profiles) {
        auto screen = std::ranges::find(devices, p.active, &Screen::id);
        const bool lost = !p.active.empty() && screen == devices.end();
        if (lost) {
            p.pending = true;
            p.active.clear();
        }
        const bool stable = !lost && (screen == devices.end() ||
            (EqualRect(&p.active_work, &screen->work) && p.active_dpi == screen->dpi));
        std::erase_if(p.entries, [&](Entry& entry) {
            // A parked entry is reconciled against its own directory, outside Explorer.
            if (!entry.slot.empty()) {
                retained.insert(entry.id);
                return false;
            }
            auto found = current.find(entry.id);
            if (found == current.end())
                return p.deployment.empty() || entry.widget;
            const auto& actual = *found->second;
            entry.name = actual.name;
            entry.path = actual.path;
            if (lost)
                entry.placed = false;
            const bool moved = actual.point.x != entry.observed.x || actual.point.y != entry.observed.y;
            if (stable && explicit_move && moved && p.deployment.empty()) {
                if (screen == devices.end() || !PtInRect(&screen->work, actual.point))
                    return true;
                entry.point = {p.source.work.left + MulDiv(actual.point.x - screen->work.left, p.source.dpi, screen->dpi),
                               p.source.work.top + MulDiv(actual.point.y - screen->work.top, p.source.dpi, screen->dpi)};
            }
            entry.observed = actual.point;
            retained.insert(entry.id);
            return false;
        });
        if (screen != devices.end()) {
            p.active_work = screen->work;
            p.active_dpi = screen->dpi;
        }
        if (p.pending && std::ranges::all_of(p.entries, [](const auto& e) { return e.placed; })) {
            p.pending = false;
            for (auto& e : p.entries)
                e.placed = false;
        }
    }
    for (const auto& screen : devices) {
        auto profile = std::ranges::find_if(state.profiles, [&](const auto& p) {
            return p.source.id == screen.id && !p.pending;
        });
        if (profile == state.profiles.end()) {
            if (std::ranges::any_of(state.profiles, [&](const auto& p) { return p.source.id == screen.id; }))
                continue;
            state.profiles.push_back({screen, screen.id, {}, false, screen.work, screen.dpi});
            profile = state.profiles.end() - 1;
        }
        if (profile->entries.empty()) {
            profile->source = screen;
            profile->active = screen.id;
            profile->active_work = screen.work;
            profile->active_dpi = screen.dpi;
        }
        if (profile->active != screen.id)
            continue;
        for (auto& actual : live) {
            if (retained.contains(actual.id) || !PtInRect(&screen.work, actual.point))
                continue;
            Entry e = actual;
            e.observed = actual.point;
            e.point = {profile->source.work.left + MulDiv(actual.point.x - screen.work.left, profile->source.dpi, screen.dpi),
                       profile->source.work.top + MulDiv(actual.point.y - screen.work.top, profile->source.dpi, screen.dpi)};
            profile->entries.push_back(std::move(e));
            retained.insert(actual.id);
        }
    }
}

void confirm(Profile& p, const Screen& target, const Plan& applied, std::span<const std::wstring> verified) {
    if (applied.fit == Fit::Insufficient)
        return;
    if (verified.empty())
        return;
    if (p.active != target.id)
        for (auto& e : p.entries)
            e.placed = false;
    bool any = false;
    for (auto& e : p.entries) {
        const auto item = std::ranges::find(applied.items, e.id, &Entry::id);
        if (item != applied.items.end() && std::ranges::find(verified, e.id) != verified.end()) {
            e.placed = true;
            e.observed = item->point;
            any = true;
        }
    }
    if (!any)
        return;
    p.active = target.id;
    p.active_work = target.work;
    p.active_dpi = target.dpi;
    p.pending = std::ranges::any_of(p.entries, [](const auto& e) { return !e.placed; });
    if (!p.pending)
        for (auto& e : p.entries)
            e.placed = false;
}

bool request(Action action, const std::wstring& profile, const std::wstring& target) {
    const HWND host = FindWindowW(runtime_class, nullptr);
    if (!host)
        return false;
    std::wstring payload(1, static_cast<wchar_t>(action));
    payload += profile;
    payload += L'\0';
    payload += target;
    COPYDATASTRUCT data{command_tag, static_cast<DWORD>((payload.size() + 1) * sizeof(wchar_t)), payload.data()};
    DWORD_PTR accepted = 0;
    return SendMessageTimeoutW(host, WM_COPYDATA, 0, reinterpret_cast<LPARAM>(&data),
                               SMTO_ABORTIFHUNG | SMTO_BLOCK, 3000, &accepted) && accepted;
}
} // namespace studio::monitors
