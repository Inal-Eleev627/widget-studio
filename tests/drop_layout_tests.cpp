#include "graphics/layout.hpp"
#include <cstdio>
#include <cmath>
#include <cstdlib>

static void expect(bool ok, const char* message) {
    if (!ok) {
        std::fprintf(stderr, "%s\n", message);
        std::exit(1);
    }
}
int main() {
    using namespace studio;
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
    expect(!sizes.grid.columns, "adaptive layout keeps reference spacing");
    fixed.icon_mode = IconMode::Medium;
    fixed.items.resize(85);
    set_diameters(sizes, 180, 392, &fixed);
    configure_icons(sizes, fixed, 392, 1, 48);
    expect(sizes.grid.columns == 3 && sizes.grid.rows == 2, "six visible cells");
    expect(!sizes.wheel(-60, 85) && sizes.wheel(-60, 85) && sizes.first(85) == 3, "high resolution wheel");
    sizes.reveal(84, 85);
    expect(sizes.last(85) == 85 && sizes.first(85) == 81 && !sizes.wheel(-120, 85), "partial last row");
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
        bool seen[max_items] = {};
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
}
