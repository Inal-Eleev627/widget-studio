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
int restored = 0;
std::vector<Screen> screens() {
    return desktop;
}
bool capture(std::vector<Entry>& result, bool& arranged) {
    arranged = false;
    result = icons;
    return true;
}
bool reveal() {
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
} // namespace studio::monitors
using namespace studio;
using namespace studio::monitors;
#define CHECK(test)                                                                                          \
    do {                                                                                                     \
        if (!(test)) {                                                                                       \
            std::cerr << "Failed line " << __LINE__ << ": " #test << '\n';                                   \
            return 1;                                                                                        \
        }                                                                                                    \
    } while (false)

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
    const auto host = CreateWindowW(L"STATIC", L"", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr,
                                    GetModuleHandleW(nullptr), nullptr);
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
        CHECK(loaded[0].items.size() == 2);
        session.published(true);
        CHECK(loaded[0].items.front().path == icons[1].path);
    }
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
    // Real same-volume moves with a delayed Explorer stand-in.
    namespace fs = std::filesystem;
    const auto test = dir / "transfer";
    const Desktops roots{test / "personal", test / "shared"};
    CHECK(fs::create_directories(roots.personal) && fs::create_directory(roots.shared));
    const auto file = roots.personal / "Memo.txt";
    std::ofstream(file) << "a";
    settings.automatic = true;
    CHECK(save_settings(settings, test / "monitor-settings.bin"));
    desktop = {main, side};
    icons.resize(1);
    icons.push_back({file_identity(file), L"Memo.txt", file, {3000, 350}, {80, 90}});
    {
        Session session(test, roots);
        auto reload = [&](bool topology) {
            loaded.clear();
            session.schedule(topology);
            session.refresh(host, loaded);
        };
        reload(true);
        desktop.pop_back();
        icons[1].point = {700, 300};
        reload(true);
        CHECK(loaded.size() == 1 && fs::exists(file));
        session.published(false);
        CHECK(fs::exists(file));
        reload(false);
        const auto journal = test / "monitor-layout.bin";
        auto lock =
            CreateFileW(journal.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        CHECK(lock != INVALID_HANDLE_VALUE);
        session.published(true);
        CHECK(fs::exists(file));
        CloseHandle(lock);
        reload(true);
        session.published(true);
        CHECK(!fs::exists(file));
        auto held = icons.back();
        icons.pop_back();
        reload(false);
        CHECK(loaded.size() == 1 && loaded[0].items.size() == 1);
        auto path = loaded[0].items.front().path;
        CHECK(file_identity(path) == held.id);
        auto temp = test / "saved";
        std::ofstream(temp) << "updated";
        CHECK(ReplaceFileW(path.c_str(), temp.c_str(), nullptr, 0, nullptr, nullptr));
        reload(false);
        auto next = file_identity(path);
        CHECK(!next.empty() && next != held.id);
        held.id = next;
        const auto stamp = fs::last_write_time(journal);
        for (int i = 0; i < 10; ++i)
            reload(false);
        CHECK(fs::last_write_time(journal) == stamp);
        desktop.push_back(side);
        reload(true);
        CHECK(file_identity(file) == next && !fs::exists(path));
        reload(false); // Explorer has not enumerated the returned icon yet.
        CHECK(loaded.size() == 1 && loaded[0].items[0].path == file);
        icons.push_back(held);
        reload(false);
        CHECK(loaded.empty() && icons.back().point.x == 3000 && icons.back().point.y == 350);
        desktop.pop_back();
        icons.back().point = {700, 300};
        reload(true);
        session.published(true);
        CHECK(!fs::exists(file));
        settings.enabled = false;
        CHECK(save_settings(settings, test / "monitor-settings.bin"));
        reload(false);
        CHECK(file_identity(file) == next && loaded.empty());
    }
    // Leave a write-ahead snapshot midway through a batch, then start a new session.
    settings.enabled = true;
    settings.automatic = false;
    CHECK(save_settings(settings, test / "monitor-settings.bin"));
    State interrupted;
    Profile offline{side, {}, {icons.back()}, true};
    offline.entries[0].point = {3000, 350};
    MonitorFiles transfer(test / "monitor-layout.bin", roots);
    CHECK(transfer.prepare(offline.entries[0]));
    interrupted.profiles.push_back(offline);
    CHECK(save_state(interrupted, test / "monitor-layout.bin"));
    CHECK(transfer.park(offline.entries[0]));
    auto returning = icons.back();
    icons.pop_back();
    {
        Session restarted(test, roots);
        auto reload = [&] {
            loaded.clear();
            restarted.refresh(host, loaded);
            restarted.published(true);
        };
        reload();
        CHECK(loaded.size() == 1 && loaded[0].items.front().path == offline.entries[0].path);
        desktop.push_back(side);
        restarted.schedule(true);
        reload();
        CHECK(!fs::exists(file));
        std::ofstream(file) << "occupied";
        CHECK(restarted.enqueue({Action::Once, side.id, side.id}));
        reload();
        CHECK(fs::file_size(file) == 8 && fs::exists(offline.entries[0].path));
        fs::rename(file, test / "occupied");
        CHECK(restarted.enqueue({Action::Once, side.id, side.id}));
        reload();
        CHECK(file_identity(file) == returning.id);
        icons.push_back(returning);
        reload();
        CHECK(loaded.empty() && icons.back().point.x == 3000);
        desktop.pop_back();
        restarted.schedule(true);
        reload();
        CHECK(!fs::exists(file));
    }
    CHECK(file_identity(file) == returning.id); // Normal exit releases the files.
    fs::remove_all(test);
    DestroyWindow(host);
    std::filesystem::remove(dir / L"monitor-settings.bin");
    std::filesystem::remove(dir / L"monitor-layout.bin");
    CHECK(std::filesystem::remove(dir));
}
