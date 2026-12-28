#pragma once
#include "spaces.hpp"
#include <windows.h>
#include <span>

namespace studio::monitors {
struct Screen {
    std::wstring id, name;
    int number = 0;
    bool primary = false;
    RECT work{};
    UINT dpi = 96;
    RECT bounds{};
};
struct Entry {
    std::wstring id, name, path;
    POINT point{};
    SIZE size{};
    bool widget = false;
    POINT observed{};
    bool placed = false;
};
struct Profile {
    Screen source;
    std::wstring active;
    std::vector<Entry> entries;
    bool pending = false;
    RECT active_work{};
    UINT active_dpi = 96;
};
struct State {
    std::vector<Profile> profiles;
};
struct Binding {
    std::wstring id, name, preferred;
    std::vector<std::wstring> devices;
};
struct Settings {
    bool enabled = false, temporary = true, automatic = true, combined = false;
    int tint = 0;
    std::vector<Binding> bindings;
};

inline auto settings_path() { return config_path().parent_path() / L"monitor-settings.bin"; }
inline auto state_path() { return config_path().parent_path() / L"monitor-layout.bin"; }
bool load_settings(Settings& out, const std::filesystem::path& file = settings_path());
bool save_settings(const Settings&, const std::filesystem::path& file = settings_path());
bool load_state(State& out, const std::filesystem::path& file = state_path());
bool save_state(const State&, const std::filesystem::path& file = state_path());
std::wstring profile_name(const Settings&, const Profile&);
enum class Action { Restore, Once, Add, Prefer };
bool request(Action, const std::wstring& profile = {}, const std::wstring& target = {});
inline constexpr ULONG_PTR command_tag = 0x4D4F4E31;
enum class Fit { Full, Partial, Insufficient };
struct Plan {
    Fit fit = Fit::Full;
    std::vector<Entry> items;
};
void observe(State&, std::span<const Screen>, std::span<const Entry>, bool explicit_move);
void confirm(Profile&, const Screen&, const Plan&, std::span<const std::wstring> verified);
Plan plan(const Profile&, const Screen&, std::span<const Entry> occupied);
const Screen* select(const Settings&, const Profile&, std::span<const Screen>);
Spaces temporary_spaces(const Settings&, const State&, const Screen&, std::span<const Entry> occupied);
} // namespace studio::monitors
