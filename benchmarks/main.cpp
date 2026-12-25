#include "metrics.hpp"
#include "core/spaces.hpp"
#include "runtime/selection.hpp"
#include <fstream>
#include <ctime>
#include <ole2.h>
#include <string_view>

namespace fs = std::filesystem;
namespace bench {
struct Fixture {
    fs::path root = fs::temp_directory_path() / (L"WidgetStudio-bench-" + studio::new_space_id());
    fs::path config = root / L"spaces.ini";
    Fixture() { check(fs::create_directory(root), "temporary directory"); }
    ~Fixture() {
        std::error_code ec;
        fs::remove_all(root, ec);
        if (ec)
            std::cerr << "Temporary fixture cleanup failed\n";
    }
};
#ifdef STUDIO_CACHE_STATS
void icons(const studio::Space& space) {
    studio::Renderer renderer;
    studio::Frame frame{800, 1};
    frame.notify = CreateWindowExW(0, L"STATIC", L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, nullptr, nullptr);
    check(frame.notify != nullptr, "icon receiver");
    const int count = static_cast<int>(space.items.size());
    studio::configure_icons(frame, space, 768, 1, 48);
    size_t peak = 0, requests = 0;
    const int capacity = frame.last(count);
    for (int page = 0; page < 14; ++page) {
        frame.reveal((page + 1) * capacity - 1, count);
        const auto start = GetTickCount64();
        const auto visible = static_cast<size_t>(frame.last(count) - frame.first(count));
        do {
            HBITMAP image = renderer.draw(space, frame);
            check(image != nullptr, "icon frame");
            DeleteObject(image);
            const auto stats = renderer.cache_stats();
            peak = std::max(peak, stats.icons);
            requests = std::max(requests, stats.pending);
            check(stats.pending <= visible, "offscreen extraction");
            if (!stats.pending)
                break;
            check(GetTickCount64() - start < 30000, "icon worker timeout");
            MsgWaitForMultipleObjectsEx(0, nullptr, 100, QS_POSTMESSAGE, MWMO_INPUTAVAILABLE);
            MSG msg{};
            while (PeekMessageW(&msg, frame.notify, studio::icon_ready, studio::icon_ready, PM_REMOVE)) {
            }
        } while (true);
    }
    value("peak_icons", peak);
    value("peak_pending", requests);
    value("icon_evictions", renderer.cache_stats().evictions);
    check(peak <= 512 && renderer.cache_stats().evictions > 0, "bounded icon history");
    renderer.detach(frame.notify);
    DestroyWindow(frame.notify);
    check(renderer.cache_stats().icons == 0 && renderer.cache_stats().pending == 0, "detach");
}
#endif
void storage(bool stress) {
    using namespace studio;
    Fixture fixture;
    Spaces spaces(16);
    auto& s = spaces.front();
    check(ensure_folder(s, fixture.config), "test folder");
    auto folder = space_folder(s, fixture.config);
    const int count = stress ? 10000 : 1024;
    for (int i = 0; i < count; ++i) {
        std::ofstream file(folder / (std::to_wstring(i) + L".txt"));
        check(static_cast<bool>(file << i), "create test file");
    }
    measure("discover", 5, 1, [&] {
        s.items.clear();
        check(refresh_folder(s, fixture.config) && static_cast<int>(s.items.size()) == count,
              "file discovery");
    });
    measure("refresh_unchanged", 21, 1,
            [&] { check(!refresh_folder(s, fixture.config), "unexpected change"); });
    measure("save_managed_16", 11, 1, [&] { check(save_spaces(spaces, fixture.config), "save"); });
    measure("load_managed_16", 5, 1, [&] {
        bool ok = false;
        auto loaded = load_spaces(fixture.config, &ok);
        check(ok && loaded == spaces, "round trip");
    });
    measure("sort_size_refresh", 15, 1, [&] {
        s.sort_by = SortBy::Size;
        refresh_folder(s, fixture.config);
        check(static_cast<int>(s.items.size()) == count, "sorted");
    });
    sort_items(s, SortBy::Manual, false);
    for (auto& item : s.items)
        item.placement.ordered = true;
    measure("save_manual_order", 5, 1, [&] { check(save_spaces(spaces, fixture.config), "manual save"); });
    measure("load_manual_order", 5, 1, [&] {
        bool ok = false;
        auto loaded = load_spaces(fixture.config, &ok);
        check(ok && loaded == spaces, "manual order");
    });
    value("ordered_ini_bytes", fs::file_size(fixture.config));
#ifdef STUDIO_CACHE_STATS
    if (stress)
        icons(s);
#endif
}
void viewport(int count) {
    using namespace studio;
    Space space;
    space.items.resize(count);
    Frame frame{800};
    frame.progress = 1;
    configure_icons(frame, space, 768, 1, 48);
    value("item_count", count);
    value("visible_count", frame.last(count));
    measure("viewport_scroll_hit", 31, 500, [&] {
        configure_icons(frame, space, 768, 1, 48);
        if (!frame.wheel(-WHEEL_DELTA, count))
            frame.row = 0;
        const int first = frame.first(count);
        const auto pos = water::slot(frame, count, first);
        check(item_at(space, frame, {std::lround(pos.x), std::lround(pos.y)}) == first, "hit");
    });
    Selection selection;
    measure("select_all", 31, 25, [&] {
        selection.all(frame, count);
        check(frame.selected.count() == static_cast<size_t>(count), "select all");
    });
}
void publish(const char* workload, bool save) {
    const auto now = std::time(nullptr);
    std::tm utc{};
    check(!gmtime_s(&utc, &now), "UTC timestamp");
    std::ostringstream stream;
    stream << "{\n  \"schemaVersion\":1,\n  \"version\":\"" STUDIO_VERSION
              "\",\n  \"commit\":\"" STUDIO_BENCH_REVISION "\",\n  \"measuredAt\":\""
           << std::put_time(&utc, "%Y-%m-%dT%H:%M:%SZ") << "\",\n  \"" << workload << "\":[" << metrics.str()
           << "\n  ]\n}\n";
    const auto json = stream.str();
    if (save) {
        const fs::path directory(STUDIO_BENCH_RESULTS);
        fs::create_directories(directory);
        const auto output = directory / (STUDIO_VERSION "-" STUDIO_BENCH_REVISION ".json");
        const auto temp = directory / (studio::new_space_id() + L".tmp");
        std::ofstream file(temp, std::ios::binary);
        file << json;
        file.close();
        if (!file ||
            !MoveFileExW(temp.c_str(), output.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            std::error_code ec;
            fs::remove(temp, ec);
            throw std::runtime_error("Cannot save benchmark report");
        }
    }
    std::cout << json;
}
} // namespace bench
int main(int argc, char** argv) {
    bool stress = false, ui = false, save = true;
    for (int i = 1; i < argc; ++i) {
        const std::string_view flag(argv[i]);
        if (flag == "--stdout")
            save = false;
        else if (!stress && !ui && flag == "--stress")
            stress = true;
        else if (!stress && !ui && flag == "--ui-only")
            ui = true;
        else
            return 2;
    }
    constexpr std::string_view revision(STUDIO_BENCH_REVISION);
    if ((revision.size() != 40 && revision.size() != 64) ||
        revision.find_first_not_of("0123456789abcdef") != std::string_view::npos) {
        std::cerr << "Build in a Git checkout or set STUDIO_BENCH_REVISION to the full commit ID.\n";
        return 2;
    }
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (FAILED(OleInitialize(nullptr)))
        return 3;
    int result = 0;
    try {
        if (!ui)
            bench::storage(stress);
        bench::viewport(stress ? 100000 : 1024);
        bench::editor();
        bench::runtime(stress);
        bench::publish(stress ? "stress" : ui ? "ui" : "standard", save);
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        result = 1;
    }
    OleUninitialize();
    return result;
}
