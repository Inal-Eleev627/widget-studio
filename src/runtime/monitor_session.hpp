#pragma once
#include "core/monitor_shell.hpp"
#include "core/monitor_files.hpp"
#include <map>
#include <optional>
#include <unordered_set>

namespace studio::monitors {
inline constexpr UINT shell_change = WM_APP + 22;
inline constexpr UINT item_moved = WM_APP + 23;
inline constexpr UINT_PTR reconcile_timer = 6;
struct Command {
    Action action{};
    std::wstring profile, target;
};
std::optional<Command> decode(const COPYDATASTRUCT& data);

class Session {
    std::filesystem::path folder;
    auto marker() const { return folder / L"monitor-view.pending"; }
    auto settings_file() const { return folder / L"monitor-settings.bin"; }
    auto state_file() const { return folder / L"monitor-layout.bin"; }
    HWND owner = nullptr;
    ULONG personal = 0, shared = 0;
    bool started = false, recovering = false, can_park = false, warned = false;
    bool interactive = false;
    MonitorFiles files;
    std::map<std::filesystem::path, ULONG> watches;
    std::unordered_set<std::wstring> deferred;
    std::vector<unsigned char> last_write;
    bool topology = false, moved = false;
    std::optional<Command> command;
    Settings settings;
    State state;
    std::vector<Screen> devices;
    void subscribe(bool enable);
    void update_watches();
    void notice(const wchar_t*) const;
    void warn();
    bool checkpoint() { return save_state(state, state_file(), &last_write); }
    void release_files();
    bool apply(Profile&, const Screen&, std::vector<Entry>&, bool manual, bool arranged, Action operation);
    void project(Spaces&, std::vector<Entry>&, const Screen&);

public:
    Session() : Session(config_path().parent_path(), desktop_paths()) { interactive = true; }
    explicit Session(std::filesystem::path root, Desktops roots = {})
        : folder(std::move(root)), files(state_file(), std::move(roots)) {}
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;
    ~Session();
    Spaces parked;
    bool enabled() const { return settings.enabled; }
    void schedule(bool display, bool gesture = false);
    bool enqueue(Command value);
    void menu(HWND window, const Space& drop, POINT point);
    void refresh(HWND control, Spaces& spaces);
    void published(bool ready);
    void reposition(const Space& drop);
    void forget(const std::wstring& widget);
};
} // namespace studio::monitors
