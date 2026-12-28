#include "runtime/monitor_session.hpp"
#include <iostream>
#include <algorithm>
#include <fstream>

// Link the real session, planner and persistence to an isolated desktop.
// Never call the user's Explorer or change system display configuration.
namespace studio::monitors {
std::vector<Screen> desktop;
std::vector<Entry> icons;
bool allow_restore = true;
int restored = 0, hidden_icons = 0;
std::vector<Screen> screens() { return desktop; }
bool capture(std::vector<Entry>& result, bool& arranged) {
    arranged = false;
    result = icons;
    return true;
}
bool reveal() { hidden_icons = 0; return true; }
bool conceal(const std::vector<Entry>& entries) {
    hidden_icons = static_cast<int>(entries.size());
    return true;
}
std::vector<std::wstring> restore(const std::vector<Entry>& requested) {
    std::vector<std::wstring> done;
    if (allow_restore)
        for (auto& target : requested)
            for (auto& e : icons)
                if (e.id == target.id) {
                    e.point = target.point;
                    done.push_back(e.id);
                    ++restored;
                }
    return done;
}
}
using namespace studio;
using namespace studio::monitors;
#define CHECK(test) do { if (!(test)) { std::cerr << "Failed line " << __LINE__ << ": " #test << '\n'; return 1; } } while (false)

int main() {
    Screen main{L"main", L"Laptop", 1, true, {0, 0, 2560, 1520}, 144};
    Screen side{L"side", L"External", 2, false, {2560, 0, 4480, 1080}, 96};
    desktop = {main, side};
    icons = {{L"1", L"Mine", L"C:\\Fixture\\Mine", {150, 200}, {80, 90}},
             {L"2", L"Test", L"C:\\Fixture\\Test", {3000, 300}, {80, 90}}};
    auto dir = std::filesystem::temp_directory_path() / new_space_id();
    CHECK(std::filesystem::create_directory(dir));
    Settings settings;
    settings.enabled = true;
    CHECK(save_settings(settings, dir / L"monitor-settings.bin"));
    Space original;
    original.x = 3400;
    original.y = 450;
    Spaces loaded{original};
    State snapshot;
    const auto host = CreateWindowW(L"STATIC", L"", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    CHECK(host);
    {
        Session session(dir);
        session.refresh(host, loaded);
        CHECK(load_state(snapshot, dir / L"monitor-layout.bin") && snapshot.profiles.size() == 2);
        CHECK(snapshot.profiles.back().entries.size() == 2);
        desktop.pop_back();
        icons[1].point = {600, 300};
        session.schedule(true);
        session.refresh(host, loaded);
        CHECK(loaded.size() == 1 && loaded[0].monitor_profile == L"side" && session.parked.size() == 1);
        CHECK(loaded[0].items.size() == 2 && hidden_icons == 0);
        session.published(true);
        CHECK(hidden_icons == 1);
    }
    CHECK(!hidden_icons);
    {
        Session session(dir);
        loaded = {original};
        session.refresh(host, loaded);
        CHECK(loaded.size() == 1 && loaded[0].monitor_profile == side.id);
        desktop.push_back(side);
        loaded = {original};
        allow_restore = false;
        session.schedule(true);
        session.refresh(host, loaded);
        CHECK(loaded.size() == 2 && loaded[0].id == original.id && loaded[1].items.size() == 1);
        CHECK(icons[1].point.x == 600);
        allow_restore = true;
        loaded = {original};
        session.schedule(true);
        session.refresh(host, loaded);
        CHECK(loaded.size() == 1 && loaded[0].id == original.id && icons[1].point.x == 3000);
        session.schedule(true);
        session.refresh(host, loaded);
        CHECK(restored == 1 && icons[0].point.x == 150);
        desktop.pop_back();
        settings.automatic = false;
        CHECK(save_settings(settings, dir / L"monitor-settings.bin"));
        icons[1].point = {600, 300};
        session.schedule(true);
        session.refresh(host, loaded);
        auto alternate = side;
        alternate.id = L"alternate";
        alternate.work = {-1920, 0, 0, 1080};
        desktop.push_back(alternate);
        CHECK(session.enqueue({Action::Once, side.id, alternate.id}));
        loaded = {original};
        session.refresh(host, loaded);
        CHECK(icons[1].point.x == -1480 && loaded[0].id == original.id && restored == 2);
        CHECK(loaded[0].x == -1080);
        // Return the source while the replacement is still active, then transfer explicitly.
        side.work = {2560, 140, 4480, 1220};
        desktop.push_back(side);
        loaded = {original};
        session.schedule(true);
        session.refresh(host, loaded);
        CHECK(loaded[0].x == -1080 && icons[1].point.x == -1480);
        CHECK(session.enqueue({Action::Restore, side.id, side.id}));
        loaded = {original};
        session.refresh(host, loaded);
        CHECK(loaded[0].x == 3400 && loaded[0].y == 590 && icons[1].point.y == 440);
        loaded = {original};
        session.refresh(host, loaded);
        CHECK(loaded[0].y == 590);
        CHECK(load_settings(settings, dir / L"monitor-settings.bin") && settings.bindings.empty());
    }
    DestroyWindow(host);
    std::filesystem::remove(dir / L"monitor-settings.bin");
    std::filesystem::remove(dir / L"monitor-layout.bin");
    CHECK(std::filesystem::remove(dir));
}
