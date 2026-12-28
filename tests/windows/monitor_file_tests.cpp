#include "core/monitor_files.hpp"
#include <iostream>
#include <fstream>
#include <chrono>
#include <algorithm>
#include <shlobj.h>
#include <wrl/client.h>

using namespace studio;
using namespace studio::monitors;
namespace fs = std::filesystem;
#define CHECK(test)                                                                                          \
    do {                                                                                                     \
        if (!(test)) {                                                                                       \
            std::cerr << "Failed line " << __LINE__ << ": " #test << '\n';                                   \
            return 1;                                                                                        \
        }                                                                                                    \
    } while (false)

int main() {
    const auto root = fs::temp_directory_path() / new_space_id();
    const Desktops desks{root / L"desktop", root / L"public"};
    CHECK(fs::create_directories(desks.personal) && fs::create_directory(desks.shared));
    const auto snapshot = root / L"studio" / L"monitor-layout.bin";
    MonitorFiles files{snapshot, desks};
    const auto a = desks.personal / L"Notes.txt", b = desks.shared / L"Notes.txt",
               c = desks.personal / L"Project";
    std::ofstream(a) << "personal";
    std::ofstream(b) << "shared";
    CHECK(fs::create_directory(c));
    std::ofstream(c / "data") << "contents";
    State state;
    auto& p = state.profiles.emplace_back();
    p.source = {L"side", L"External", 2, false, {1920, 0, 3840, 1080}, 96};
    p.pending = true;
    for (auto& path : {a, b, c})
        p.entries.push_back({file_identity(path), path.filename(), path, {2000, 200}, {80, 80}});
    const auto first = p.entries[0].id, second = p.entries[1].id;
    CHECK(!first.empty() && first != second);
    Entry outside{file_identity(c / "data"), L"data", c / "data"};
    CHECK(!files.prepare(outside));
    for (auto& e : p.entries)
        CHECK(files.prepare(e));
    CHECK(save_state(state, snapshot));
    CHECK(files.park(p.entries[0]));
    CHECK(!fs::exists(a) && file_identity(p.entries[0].path) == first);
    // Simulate process loss before the second move and before saving the new path.
    State recovered;
    CHECK(load_state(recovered, snapshot));
    auto& profile = recovered.profiles[0];
    auto& items = profile.entries;
    CHECK(files.reconcile(profile));
    CHECK(items[0].path == p.entries[0].path && items[0].slot == p.entries[0].slot);
    CHECK(items[1].path == b && items[2].path == c);
    for (size_t i = 1; i < 3; ++i) {
        if (items[i].slot.empty())
            CHECK(files.prepare(items[i]));
        CHECK(files.park(items[i]));
    }
    CHECK(items[1].path != items[0].path && file_identity(items[1].path) == second);
    CHECK(fs::exists(fs::path(items[2].path) / "data"));
    observe(recovered, {}, {}, false);
    CHECK(items.size() == 3);
    const auto stable = items[0].slot;
    const auto tmp = root / L"saved.tmp";
    std::ofstream(tmp) << "new text";
    CHECK(ReplaceFileW(items[0].path.c_str(), tmp.c_str(), nullptr, 0, nullptr, nullptr));
    auto renamed = fs::path(items[1].path).parent_path() / "renamed.txt";
    fs::rename(items[1].path, renamed);
    CHECK(files.reconcile(profile));
    CHECK(items[0].id != first && items[0].slot == stable && items[0].point.x == 2000);
    CHECK(items[1].id == second && items[1].path == renamed);
    CHECK(save_state(recovered, snapshot));
    std::ofstream(a) << "collision";
    CHECK(!files.put_back(items[0]) && fs::file_size(a) == 9 && fs::file_size(items[0].path) == 8);
    fs::rename(a, root / "collision");
    CHECK(files.put_back(items[0]));
    CHECK(fs::file_size(a) == 8);
    CHECK(files.put_back(items[1]) && file_identity(desks.shared / "renamed.txt") == second);
    CHECK(files.put_back(items[2]) && fs::exists(c / "data"));
    State interrupted;
    CHECK(load_state(interrupted, snapshot) && files.reconcile(interrupted.profiles[0]));
    for (auto& e : interrupted.profiles[0].entries)
        CHECK(desks.contains(e.path) && file_identity(e.path) == e.id);
    auto blocked = interrupted.profiles[0].entries[0];
    CHECK(files.prepare(blocked));
    auto h = CreateFileW(a.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    CHECK(h != INVALID_HANDLE_VALUE && !files.park(blocked) && fs::exists(a));
    CloseHandle(h);
    CHECK(files.prepare(blocked));
    auto impostor = root / "different";
    std::ofstream(impostor) << "different";
    fs::rename(a, root / "mine");
    fs::rename(impostor, a);
    CHECK(!files.park(blocked) && fs::exists(a));
    // A real shell shortcut travels by itself and keeps its target.
    CHECK(SUCCEEDED(OleInitialize(nullptr)));
    {
        const auto link = desks.personal / "Example.lnk";
        const auto target = root / "target.txt";
        std::ofstream(target) << "target";
        Microsoft::WRL::ComPtr<IShellLinkW> shell;
        Microsoft::WRL::ComPtr<IPersistFile> persist;
        CHECK(SUCCEEDED(
            CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&shell))));
        CHECK(SUCCEEDED(shell.As(&persist)) && SUCCEEDED(shell->SetPath(target.c_str())));
        CHECK(SUCCEEDED(persist->Save(link.c_str(), TRUE)));
        Entry e{file_identity(link), L"Example", link};
        const auto id = file_identity(target);
        CHECK(files.prepare(e) && files.park(e) && file_identity(target) == id && !fs::exists(link));
        wchar_t result[MAX_PATH]{};
        CHECK(SUCCEEDED(persist->Load(e.path.c_str(), STGM_READ)));
        CHECK(SUCCEEDED(shell->GetPath(result, MAX_PATH, nullptr, SLGP_RAWPATH)) && target == result);
        CHECK(files.put_back(e) && fs::exists(link) && file_identity(target) == id);
    }
    OleUninitialize();
    Entry item{file_identity(a), L"Notes", a};
    CHECK(files.prepare(item) && files.park(item));
    Profile pending;
    pending.entries = {item};
    auto other = fs::path(item.path).parent_path() / "other";
    fs::rename(item.path, root / "moved");
    std::ofstream(item.path) << "another";
    std::ofstream(other) << "extra";
    CHECK(!files.reconcile(pending) && !files.put_back(pending.entries.front()));
    CHECK(fs::exists(item.path) && fs::exists(other) && !fs::exists(a));
    fs::remove(other);
    fs::remove(item.path);
    CHECK(files.reconcile(pending) && pending.entries.empty());

    // Dragging a parked item back to the remaining desktop explicitly releases its profile.
    fs::rename(root / "moved", a);
    Entry dragged{file_identity(a), L"Notes", a};
    CHECK(files.prepare(dragged) && files.park(dragged));
    pending.entries = {dragged};
    fs::rename(dragged.path, a);
    CHECK(files.reconcile(pending) && pending.entries.empty() && file_identity(a) == dragged.id);

    // Compare the same snapshot with and without the runtime's unchanged-write filter.
    State workload;
    auto& many = workload.profiles.emplace_back();
    many.source.id = L"monitor";
    for (int i = 0; i < 100; ++i) {
        auto name = std::to_wstring(i);
        many.entries.push_back({name, name, (desks.personal / name).wstring(), {i, 100}, {64, 64}});
    }
    const auto benchmark = root / "profile.bin";
    constexpr int loops = 50;
    std::vector<unsigned char> cached;
    CHECK(save_state(workload, benchmark, &cached));
    auto measure = [&](std::vector<unsigned char>* cache) {
        const auto start = std::chrono::steady_clock::now();
        for (int i = 0; i < loops; ++i)
            if (!save_state(workload, benchmark, cache))
                return -1LL;
        return std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - start)
            .count();
    };
    const auto baseline = measure(nullptr);
    const auto modified = fs::last_write_time(benchmark);
    const auto filtered = measure(&cached);
    CHECK(baseline >= 0 && filtered >= 0 && modified == fs::last_write_time(benchmark));
    std::cout << "100 entries, 50 unchanged snapshots: baseline_us=" << baseline
              << " filtered_us=" << filtered << " cache_bytes=" << cached.size() << "\n";
    fs::remove_all(root);
}
