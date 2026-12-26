#include "graphics/layout.hpp"
#include "graphics/icon_plan.hpp"
#include "core/shape_presets.hpp"
#include "runtime/selection.hpp"
#include <cstdio>
#include <cmath>
#include <cstdlib>

static void expect(bool ok, const char* message) {
    if (!ok) {
        std::fprintf(stderr, "%s\n", message);
        std::exit(1);
    }
}
static void check_contour(studio::Space& space) {
    using namespace studio;
    constexpr int n = 85;
    Frame frame{956, 1};
    set_diameters(frame, 144, 953, &space);
    configure_icons(frame, space, 953, 1.5f, 48);
    const auto& g = frame.grid;
    const auto plan = g.plan;
    expect(plan && g.rows > 0 && g.columns > 0, "at least one row and column");
    const int visible = frame.last(n);
    expect(visible > 0 && !plan->track.empty(), "overflow has a track");
    Frame preview{478, 1};
    set_diameters(preview, 72, 476.5f, &space);
    configure_icons(preview, space, 476.5f, .75f, 48);
    expect(preview.last(n) == visible, "same capacity in scaled preview");
    for (int i = 0; i < visible; ++i) {
        const auto v = water::slot(frame, n, i);
        const auto small = water::slot(preview, n, i);
        expect(std::abs(small.x - v.x) < .01f && std::abs(small.y - v.y) < .01f,
               "preview centers match desktop");
        const float y = v.y + g.lift();
        const auto& t = plan->title;
        expect(t.empty() || v.x + g.width * .48f < t.left || v.x - g.width * .48f > t.right ||
                   y + g.height * .48f < t.top || y - g.height * .48f > t.bottom,
               "clear the visible title");
        for (int a = -4; a <= 4; ++a)
            for (int b = -4; b <= 4; ++b) {
                const POINT p{std::lround(frame.position(v.x + g.width * .12f * a)),
                              std::lround(frame.position(y + g.height * .12f * b))};
                expect(inside(frame, p), "entire selection and caption within contour");
            }
        for (int j = 0; j < i; ++j) {
            const auto prior = water::slot(frame, n, j);
            expect(std::abs(v.x - prior.x) >= g.width * .96f || std::abs(v.y - prior.y) >= g.height * .96f,
                   "cells do not overlap");
        }
    }
    configure_icons(frame, space, 953, 1.5f, 48);
    expect(g.plan == plan, "unchanged animation frame reuses plan");
    int previous = -1;
    do {
        expect(frame.first(n) > previous && frame.first(n) <= previous + visible &&
                   frame.last(n) - frame.first(n) == visible,
               "scroll visits consecutive ranges");
        previous = frame.first(n);
        for (int i = frame.first(n); i < frame.last(n); ++i) {
            const auto v = water::slot(frame, n, i);
            expect(item_at(space, frame,
                           {std::lround(frame.position(v.x)), std::lround(frame.position(v.y))}) == i,
                   "scrolled target agrees with drawing");
        }
    } while (frame.wheel(-120, n));
    expect(frame.last(n) == n, "scroll to final item");
    for (int direction : {-1, 1})
        for (int k = 0; k < n; ++k) {
            const int index = direction < 0 ? n - 1 - k : k;
            frame.reveal(index, n);
            expect(frame.first(n) <= index && index < frame.last(n), "keyboard reveal reaches each item");
        }
    const int cap = visible;
    space.items.resize(cap);
    configure_icons(frame, space, 953, 1.5f, 48);
    expect(!frame.overflow(cap) && frame.grid.plan->track.empty(), "exact fit needs no scrollbar");
    space.items.resize(cap + 1);
    configure_icons(frame, space, 953, 1.5f, 48);
    expect(frame.overflow(cap + 1) == 1 && frame.wheel(-120, cap + 1) && frame.first(cap + 1) == 1,
           "one extra file needs only one step");
    space.items.resize(n);
}
int main() {
    using namespace studio;
    for (auto style : {SpaceStyle::Drop, SpaceStyle::Nebula, SpaceStyle::Nova, SpaceStyle::Eclipse}) {
        Space s;
        s.style = style;
        s.open_on_click = true;
        Frame f{800};
        set_diameters(f, 140, 600, &s);
        expect(toggle_target(s, f, {400, 400}, false), "click collapsed body to open");
        expect(!toggle_target(s, f, {0, 0}, false), "ignore outside click");
        f.progress = 1;
        set_diameters(f, 140, 600, &s);
        expect(toggle_target(s, f, {400, 215}, true), "top quarter of expanded shape closes");
        expect(!toggle_target(s, f, {400, 400}, true) && !toggle_target(s, f, {400, 95}, true),
               "center and transparent padding do not close");
        s.items.resize(1);
        // Put a file directly under the same point in the collapse zone.
        f.centers = {{400, 163}};
        expect(item_at(s, f, {400, 215}) == 0 && !toggle_target(s, f, {400, 215}, true),
               "file clicks never close");
    }
    {
        auto s = defaults().front();
        Frame f{800, 1};
        configure_icons(f, s, 392, 1, 48);
        const auto water_plan = f.grid.plan;
        s.style = SpaceStyle::Nebula;
        set_diameters(f, 290, 768, &s);
        configure_icons(f, s, 392, 1, 48);
        expect(f.custom && f.grid.plan != water_plan, "Nebula has its own cloud and content boundaries");
        expect(f.grid.columns == 3 && f.grid.rows == 2 && f.grid.plan->capacity() == 6,
               "Default nebula keeps two balanced three-file rows");
        for (auto p : f.grid.plan->slots) {
            const POINT hit{std::lround(p.x), std::lround(p.y)};
            expect(inside(f, hit), "Nebula grid remains clickable");
        }
        for (auto style : {SpaceStyle::Nova, SpaceStyle::Eclipse}) {
            const auto prior = f.grid.plan;
            s.style = style;
            set_diameters(f, 290, 768, &s);
            configure_icons(f, s, 392, 1, 48);
            expect(f.custom && f.grid.plan != prior, "Style change invalidates the solar icon plan");
            expect(f.grid.columns == 3 && f.grid.rows == 2, "Solar files fit in two centered rows");
            auto shaped = s;
            shaped.open_shape = Shape::infinity();
            shaped.closed_shape = make_shape_preset(ShapePreset::Triangle);
            Frame test = f;
            set_diameters(test, 290, 768, &shaped);
            configure_icons(test, shaped, 392, 1, 48);
            expect(test.contour == f.contour && test.grid.plan == f.grid.plan,
                   "Solar geometry and file layout ignore stored outlines");
            for (float progress : {0.f, .5f}) {
                Frame base{800, progress}, other{800, progress};
                set_diameters(base, 290, 768, &s);
                set_diameters(other, 290, 768, &shaped);
                expect(base.contour == other.contour && base.content_zoom == other.content_zoom,
                       "Solar states ignore shape presets throughout expansion");
            }
            for (auto p : f.grid.plan->slots)
                expect(std::hypot(p.x - 400, p.y - 400) < 260 && f.grid.plan->fits(f.grid, p),
                       "Icons clear the corona");
        }
        s.style = SpaceStyle::Nebula;
        for (size_t i = 1; i < nebula_preset_ids.size(); ++i) {
            s.open_nebula = static_cast<NebulaPreset>(i);
            Frame frame{800, 1};
            set_diameters(frame, 290, 768, &s);
            const auto& saved = s.effective_open_shape();
            expect(saved.custom() && !s.effective_closed_shape().custom(), "Independent nebula states");
            for (size_t j = 0; j < frame.contour.size(); ++j)
                expect(std::abs(frame.contour[j] - 384 * saved.radii[j]) < .01f, "Nebula bounds follow the plate");
            configure_icons(frame, s, 560, 1, 48);
            expect(frame.grid.plan->capacity() >= 6, "Each preset fits the six starter files");
        }
        s.open_nebula = NebulaPreset::Classic;
        s.open_shape = Shape::infinity();
        s.items.resize(85);
        check_contour(s);
    }
    {
        Space s;
        s.closed_shape = make_shape_preset(ShapePreset::Square);
        Frame f{400};
        set_diameters(f, 156, 390, &s);
        auto base = bottom_point(f);
        expect(base.x == 200 && base.y == 255, "midpoint of the flat square base");
        const DesktopGrid grid{{-943, 74}, {115, 151}};
        const RECT work{-1000, 0, 0, 710};
        const auto p = snap_center(f, work, {-840, 172}, grid);
        expect(p.x == -828 && p.y == 170, "align the base to the nearest icon bottom");
        s.closed_shape.radii.fill(.4f);
        s.closed_shape.radii[19] = 1.f;
        set_diameters(f, 156, 390, &s);
        base = bottom_point(f);
        const auto q = snap_center(f, work, {-865, 170}, grid);
        expect(base.x > 230 && q.x + base.x - 200 == -828 && q.y + base.y - 200 == 225,
               "off-center lowest point anchors an asymmetric contour");
        s.closed_shape.radii[45] = 1.f;
        set_diameters(f, 156, 390, &s);
        expect(bottom_point(f).x == base.x, "two low tips do not anchor in empty space");
        s.closed_title.visible = s.title_below = true;
        s.closed_shape = make_shape_preset(ShapePreset::Circle);
        set_diameters(f, 156, 390, &s, 1.5f);
        const auto edge = snap_center(f, work, {-2, 710}, grid);
        expect(f.caption.top > bottom_point(f).y && edge.y + f.caption.bottom - 200 <= work.bottom &&
                   (edge.y + 78 - grid.origin.y) % grid.step.y == 0 && edge.x + 78 <= work.right,
               "choose a fitting grid cell with space for the label");
        s.closed_title.visible = false;
        set_diameters(f, 156, 390, &s);
        expect(IsRectEmpty(&f.caption), "hidden caption leaves no margin");
        const auto tight = snap_center(f, {0, 0, 156, 156}, {3, 5}, grid);
        expect(tight.x == 78 && tight.y == 78, "fit when a grid point would clip the shape");
    }
    Space stash;
    stash.name = L"stash";
    stash.items.resize(85);
    auto capacity = [&](ShapePreset preset, int title_y) {
        stash.open_shape = make_shape_preset(preset);
        stash.open_title.y = title_y;
        Frame frame{956, 1};
        set_diameters(frame, 144, 953, &stash);
        configure_icons(frame, stash, 953, 1.5f, 48);
        std::printf("Rows:");
        for (int i = 0; i < frame.grid.rows; ++i)
            std::printf(" %d", frame.grid.plan->offset(i + 1) - frame.grid.plan->offset(i));
        std::puts("");
        return frame.last(85);
    };
    const int square = capacity(ShapePreset::Square, 19);
    const int triangle = capacity(ShapePreset::Triangle, 15);
    std::printf("Visible cells at 953 px and 150%% DPI, 48 DIP icons: square %d, triangle %d\n", square,
                triangle);
    expect(square >= 20 && triangle >= 14, "use the available rows in the square and triangle examples");
    Frame arrows{956, 1};
    set_diameters(arrows, 144, 953, &stash);
    configure_icons(arrows, stash, 953, 1.5f, 48);
    const auto& offsets = arrows.grid.plan->starts;
    expect(offsets.size() >= 4 && offsets[1] < triangle - offsets.back(), "tapered shape widens toward base");
    Selection selection;
    selection.select(arrows, 0);
    selection.navigate(arrows, VK_DOWN, 85, false, false);
    expect(selection.focus >= offsets[1] && selection.focus < offsets[2],
           "down enters the next physical row");
    selection.navigate(arrows, VK_UP, 85, false, false);
    expect(selection.focus == 0, "up returns to triangle tip");
    stash.icon_mode = IconMode::Small;
    const int small_capacity = capacity(ShapePreset::Square, 19);
    stash.icon_mode = IconMode::Large;
    const int large_capacity = capacity(ShapePreset::Square, 19);
    expect(small_capacity > square && square > large_capacity, "larger icons reduce physical capacity");
    stash.icon_mode = IconMode::Desktop;
    for (auto preset : shape_presets) {
        stash.open_shape = make_shape_preset(preset);
        check_contour(stash);
    }
    stash.open_title.y = 53;
    stash.open_title.x = 39;
    stash.open_title.size = 70;
    stash.open_shape.radii.fill(1);
    for (int i = 0; i < 128; ++i)
        if (i % 32 < 4)
            stash.open_shape.radii[i] = .43f;
    check_contour(stash);
    stash.open_title.visible = false;
    check_contour(stash);
    stash.open_title.visible = true;
    stash.open_title.size = 160;
    stash.open_shape.radii.fill(.25f);
    stash.icon_mode = IconMode::Large;
    Frame tiny{64, 1};
    set_diameters(tiny, 16, 30, &stash);
    configure_icons(tiny, stash, 30, 1, 48);
    expect(tiny.last(85) >= 1 && tiny.grid.icon > 0, "tiny outlines still provide access");
    stash.icon_mode = IconMode::Adaptive;
    configure_icons(tiny, stash, 30, 1, 48);
    expect(tiny.last(85) >= 36, "adaptive layout uses the contour and preserves its target count");
    const RECT desktop{-1920, -80, 0, 1000};
    Space circle;
    circle.closed_shape.radii.fill(1);
    circle.open_shape.radii.fill(1);
    Frame edge{1002};
    for (int tick = 0; tick <= 100; ++tick) {
        edge.progress = tick * .01f;
        set_diameters(edge, 140, 1000, &circle);
        const auto center = fit_center(edge, desktop, {-960, 460});
        expect(center.x == -960 && center.y == 460, "unconstrained center");
        for (LONG x : {-1850L, -960L, -70L})
            for (LONG y : {-10L, 460L, 930L}) {
                const auto p = fit_center(edge, desktop, {x, y});
                const int r = std::lround(reference_radius(edge));
                expect(r <= 500 &&
                           p.x == (x == -960    ? x
                                   : x == -1850 ? -1920 + r
                                                : -r) &&
                           p.y == (y == 460   ? y
                                   : y == -10 ? -80 + r
                                              : 1000 - r),
                       "grow along the available axes");
            }
    }
    edge.progress = 0;
    set_diameters(edge, 140, 1000, &circle);
    expect(fit_center(edge, desktop, {-1850, -10}).y == -10, "return to the collapsed anchor");
    circle.closed_shape.radii.fill(.5f);
    set_diameters(edge, 140, 1000, &circle);
    expect(fit_center(edge, desktop, {0, -80}).y == -45, "fit the actual custom boundary");
    Space fixed;
    expect(fixed.icon_mode == IconMode::Desktop, "default never scales with the water");
    fixed.items.resize(9);
    Frame sizes{1200, 1.f};
    for (float width : {600.f, 1100.f}) {
        set_diameters(sizes, 180, width, &fixed);
        configure_icons(sizes, fixed, width, 1.5f, 42);
        expect(std::abs(sizes.grid.icon * sizes.content_zoom * sizes.side / 800 - 63) < .01f,
               "native desktop icon size");
        fixed.icon_mode = IconMode::Large;
        configure_icons(sizes, fixed, width, 1.5f, 42);
        expect(std::abs(sizes.grid.icon * sizes.content_zoom * sizes.side / 800 - 144) < .01f,
               "fixed large icon");
        fixed.icon_mode = IconMode::Desktop;
    }
    fixed.icon_mode = IconMode::Adaptive;
    configure_icons(sizes, fixed, 1100, 1.5f, 42);
    expect(sizes.grid.plan && sizes.last(9) == 9, "adaptive layout fits the collection");
    fixed.icon_mode = IconMode::Medium;
    fixed.items.resize(85);
    set_diameters(sizes, 180, 392, &fixed);
    configure_icons(sizes, fixed, 392, 1, 48);
    const int visible = sizes.last(85);
    expect(visible > 6 && visible < 85, "use the wider contour before scrolling");
    expect(!sizes.wheel(-60, 85) && sizes.wheel(-60, 85) && sizes.first(85) == sizes.grid.plan->starts[1],
           "high resolution wheel");
    sizes.reveal(84, 85);
    expect(sizes.last(85) == 85 && sizes.first(85) == 85 - visible && !sizes.wheel(-120, 85),
           "partial last row");
    for (int i = sizes.first(85); i < sizes.last(85); ++i) {
        auto slot = water::slot(sizes, 85, i);
        expect(item_at(fixed, sizes,
                       {std::lround(sizes.position(slot.x)), std::lround(sizes.position(slot.y))}) == i,
               "scrolled hit");
    }
    sizes.reveal(0, 85);
    expect(sizes.first(85) == 0 && !sizes.wheel(120, 85), "clamp at top");
    Space games;
    games.items.resize(7);
    games.items[0] = {L"Game", L"C:\\Sample\\Game.url", -1};
    Frame drop{956, 1};
    set_diameters(drop, 124, 954, &games);
    configure_icons(drop, games, 954, 1.5f, 48);
    expect(drop.columns(7) == 4, "seven shortcuts, four across");
    const auto first = water::slot(drop, 7, 0);
    const POINT origin{std::lround(drop.position(first.x)), std::lround(drop.position(first.y))};
    const POINT destination{origin.x - 150, origin.y + 40};
    drop.selected.set(0);
    expect(water::place_selection(games, drop, {-150, 40}), "move first shortcut into blank water on left");
    configure_icons(drop, games, 954, 1.5f, 48);
    expect(item_at(games, drop, destination) == 0 && item_at(games, drop, origin) == -1,
           "move both artwork and hit region");
    const auto placed = games.items;
    Frame preview{478, 1};
    set_diameters(preview, 62, 477, &games);
    configure_icons(preview, games, 477, .75f, 48);
    expect(item_at(games, preview, {destination.x / 2, destination.y / 2}) == 0 && games.items == placed,
           "scaled preview uses the same location");
    drop.selected.set(1);
    const auto other = water::slot(drop, 7, 1);
    expect(water::place_selection(games, drop, {0, -75}), "selected icons move together");
    configure_icons(drop, games, 954, 1.5f, 48);
    expect(water::slot(drop, 7, 1).y < other.y &&
               item_at(games, drop, {destination.x, destination.y - 75}) == 0,
           "group location");
    Space water;
    water.items.resize(9);
    Frame shape{800, 1.f};
    water.open_shape.radii.fill(.5f);
    set_diameters(shape, 290, 768, &water);
    expect(!inside(shape, {605, 400}) && inside(shape, {580, 400}), "custom outline hit test");
    expect(item_at(water, shape, {307, 326}) == 0, "icons fit the drawn outline");
    Frame f{800};
    set_diameters(f, 600, 300);
    expect(on_anchor(f, anchor_point(f)) && !on_anchor(f, {400, 400}), "collapsed drag handle");
    expect(!on_anchor(shape, anchor_point(shape)), "no open handle");
    expect(inside(f, {665, 400}), "independent large closed size");
    f.progress = 1;
    set_diameters(f, 600, 300);
    expect(!inside(f, {565, 400}) && item_at(water, f, {327, 342}) == 0, "rescaled icon and contour");
    f = Frame{800};
    expect(inside(f, {400, 400}), "collapsed centre");
    expect(!inside(f, {600, 400}), "transparent margin");
    expect(item_at(water, f, {400, 400}) == -1, "no accidental launch in collapsed state");
    f.progress = 1;
    expect(inside(f, {600, 400}), "expanded surface");
    expect(!inside(f, {15, 15}), "outside silhouette");
    expect(item_at(water, f, {400, 400}) == 4, "middle icon");
    expect(item_at(water, f, {214, 252}) == 0, "top left icon");
    expect(item_at(water, f, {400, 145}) == -1, "title cannot launch files");
    f.progress = .35f;
    expect(item_at(water, f, {400, 400}) == -1, "motion has no clickable targets");
    f.progress = 1;
    water.items.clear();
    expect(item_at(water, f, {400, 400}) == -1, "empty");
    for (int count = 1; count <= 36; ++count) {
        water.items.resize(count);
        std::vector<bool> seen(count);
        for (long y = 0; y < 800; y += 9)
            for (long x = 0; x < 800; x += 9) {
                int hit = item_at(water, f, {x, y});
                if (hit >= 0) {
                    expect(hit < count && inside(f, {x, y}), "hit outside bounds");
                    seen[hit] = true;
                }
            }
        for (int i = 0; i < count; ++i)
            expect(seen[i], "every item must be reachable");
    }
    constexpr int many = 100003;
    water.items.resize(many);
    configure_icons(f, water, 768, 1, 48);
    selection.navigate(f, VK_END, many, false, false);
    expect(selection.focus == many - 1 && f.selected.count() == 1 && f.last(many) == many,
           "select and reveal the final item");
    expect(f.overflow(many - 500) < f.overflow(many) && f.last(many - 500) == many - 500,
           "count changes before grid rebuild still clamp to the new last page");
    selection.select(f, 1019, false, true);
    expect(f.selected[1024] && f.selected[many - 1] && f.selected.count() == many - 1019,
           "shift selection spans viewports");
    f.cut = f.selected;
    selection.all(f, many);
    selection.select(f, 1024, true);
    expect(f.selected.count() == many - 1 && !f.selected[1024] && f.cut[1024] && !f.cut[0],
           "cut snapshot survives Ctrl+A and Ctrl+click");
    selection.reset(f);
    expect(!f.selected.any() && !f.selected[many - 1], "clear large selection");
    for (int n : {0, 1, 63, 64, 65, 1024, 1025}) {
        selection.all(f, n);
        expect(f.selected.count() == static_cast<size_t>(n) && !f.selected[n] &&
                   (n == 0 || f.selected[n - 1]),
               "word-aligned selection boundaries");
    }
}
