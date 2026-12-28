#include "core/monitor_profiles.hpp"
#include <iostream>

using namespace studio;
using namespace studio::monitors;
#define CHECK(test) do { if (!(test)) { std::cerr << "Failed line " << __LINE__ << ": " #test << '\n'; return 1; } } while (false)

int main() {
    Screen primary{L"main", L"A", 1, true, {0, 0, 2560, 1520}, 144};
    Screen side{L"right", L"B", 2, false, {2560, -180, 4480, 900}, 96};
    Profile p{side, {}, {{L"a", L"File", L"a", {2660, -110}, {80, 90}},
                          {L"b", L"Other", L"b", {2820, -110}, {80, 90}}}, true};
    Screen small{L"alt", L"C", 3, false, {-640, 0, 0, 480}, 96};
    Screen scaled = small;
    scaled.dpi = 144;
    auto adjusted = plan(p, scaled, {});
    CHECK(adjusted.fit == Fit::Full && adjusted.items.front().point.x == -490);
    CHECK(adjusted.items.front().point.y == 105 && adjusted.items.front().size.cx == 120);
    auto full = plan(p, small, {});
    CHECK(full.fit == Fit::Full && full.items.size() == 2);
    CHECK(full.items[0].point.x == -540 && full.items[0].point.y == 70);
    Entry obstacle{L"x", L"x", L"x", {-540, 70}, {80, 90}};
    auto partial = plan(p, small, {&obstacle, 1});
    CHECK(partial.fit == Fit::Partial && partial.items.size() == 2);
    CHECK(partial.items[0].point.x != -540 || partial.items[0].point.y != 70);
    small.work = {0, 0, 120, 120};
    CHECK(plan(p, small, {}).fit == Fit::Insufficient);
    Settings opts;
    opts.enabled = true;
    opts.bindings.push_back({side.id, {}, small.id, {small.id}});
    const Screen both[]{side, small};
    CHECK(select(opts, p, both) == &both[1]);
    p.active = side.id;
    CHECK(select(opts, p, both) == &both[0]);
    p.active.clear();
    auto tall = p;
    tall.source = small;
    tall.source.work = {0, 0, 1080, 1920};
    tall.entries.resize(1);
    auto drops = temporary_spaces(opts, State{{p, tall}}, primary, {});
    CHECK(drops.size() == 2);
    CHECK(drops[0].style == SpaceStyle::Drop && drops[0].closed_title.visible && drops[0].title_below);
    CHECK(drops[0].closed_shape.custom() && drops[0].closed_shape.radii[0] > drops[0].closed_shape.radii[32]);
    CHECK(drops[1].open_shape.radii[0] < drops[1].open_shape.radii[32]);
    CHECK(drops[0].x > 2200 && drops[0].y < drops[1].y && drops[0].x == drops[1].x);
    CHECK(drops[0].name == L"\u041c\u043e\u043d\u0438\u0442\u043e\u0440 2");
    CHECK(drops[0].size == 180 && drops[0].expanded_size == 1200 && Space{}.duration == 450);
    // A row of desktop icons leaves room for a landscape drop and caption,
    // but not for its square transparent render surface.
    std::vector<Entry> rows;
    for (LONG y : {370, 700, 1030, 1360})
        rows.push_back({L"x", L"x", {}, {2450, y}, {115, 151}});
    auto along_right = temporary_spaces(opts, State{{p}}, primary, rows);
    CHECK(along_right.front().x > 2390);
    opts.combined = true;
    drops = temporary_spaces(opts, State{{p, tall}}, primary, {});
    CHECK(drops.size() == 1 && drops.front().items.size() == 3);
    // A shell reshuffle must not steal ownership from an unplugged monitor.
    State state;
    Screen connected[]{primary, side};
    auto live = p.entries;
    observe(state, connected, live, false);
    CHECK(state.profiles.size() == 2 && state.profiles[1].entries.size() == 2);
    live[0].point = {100, 200};
    live[1].point = {200, 200};
    observe(state, {&primary, 1}, live, false);
    auto& lost = state.profiles[1];
    CHECK(lost.pending && lost.active.empty() && state.profiles[0].entries.empty());
    CHECK(lost.entries[0].point.x == 2660);
    live[0].name = L"renamed";
    live[1].point.x = 800;
    observe(state, {&primary, 1}, live, true);
    CHECK(lost.entries.size() == 1 && lost.entries[0].name == L"renamed");
    CHECK(state.profiles[0].entries.size() == 1);
    observe(state, connected, live, false);
    CHECK(lost.pending);
    auto recovery = plan(lost, side, live);
    CHECK(recovery.fit == Fit::Full && recovery.items.front().point.x == 2660);
    confirm(lost, side, recovery, {});
    CHECK(lost.pending);
    const std::wstring done[]{L"a"};
    confirm(lost, side, recovery, done);
    CHECK(!lost.pending && lost.active == side.id);
    live.resize(1);
    live[0].point = recovery.items[0].point;
    observe(state, connected, live, false);
    CHECK(state.profiles[0].entries.empty() && lost.entries.size() == 1);
    opts.enabled = false;
    CHECK(temporary_spaces(opts, State{{p}}, primary, {}).empty());
}
