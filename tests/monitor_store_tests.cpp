#include "core/monitor_profiles.hpp"
#include <windows.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

namespace {
int failures = 0;
void check(bool value, const char* text) {
    if (!value) { std::cerr << text << '\n'; ++failures; }
}
std::string bytes(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}
void write(const std::filesystem::path& path, const std::string& data) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(data.data(), static_cast<std::streamsize>(data.size()));
}
}
int main() {
    namespace m = studio::monitors;
    const auto directory = std::filesystem::temp_directory_path() /
        (L"WidgetStudioMonitorStore-" + std::to_wstring(GetCurrentProcessId()) + L"-" +
         std::to_wstring(GetTickCount64()));
    std::filesystem::create_directories(directory);
    const auto settings_file = directory / L"settings.dat";
    const auto state_file = directory / L"state.dat";
    m::Settings settings;
    settings.enabled = true;
    check(m::load_settings(settings, settings_file) && !settings.enabled, "missing settings use defaults");
    settings.enabled = true;
    settings.combined = true;
    settings.tint = 3;
    settings.bindings.push_back({L"display-A", L"\u041c\u043e\u043d\u0438\u0442\u043e\u0440", L"display-B", {L"display-B"}});
    check(m::save_settings(settings, settings_file), "save settings");
    m::Settings restored;
    check(m::load_settings(restored, settings_file) && restored.enabled && restored.combined &&
          restored.tint == 3 && restored.bindings.size() == 1 &&
          restored.bindings[0].name == settings.bindings[0].name &&
          restored.bindings[0].devices == settings.bindings[0].devices, "settings round trip");
    m::State state;
    check(m::load_state(state, state_file) && state.profiles.empty(), "missing state uses defaults");
    m::Profile profile;
    profile.source = {L"display-A", L"Display A", 2, false, {-1920, 0, 0, 1040}, 144, {-1920, 0, 0, 1080}};
    profile.active = L"display-B";
    profile.pending = true;
    profile.entries.push_back({L"file-1", L"File", L"C:\\work\\file.txt", {-20, 40}, {80, 90}, false});
    profile.entries.push_back({L"space-1", L"Space", L"", {180, 240}, {100, 120}, true});
    profile.entries[0].observed = {-150, 500};
    profile.entries[1].placed = true;
    profile.active_work = {0, 0, 1600, 900};
    profile.active_dpi = 120;
    state.profiles.push_back(profile);
    const auto settings_before = bytes(settings_file);
    check(m::save_state(state, state_file), "save state");
    check(bytes(settings_file) == settings_before, "runtime save preserves editor settings");
    m::State loaded;
    check(m::load_state(loaded, state_file) && loaded.profiles.size() == 1 &&
          loaded.profiles[0].entries.size() == 2 && loaded.profiles[0].entries[0].point.x == -20 &&
          loaded.profiles[0].source.work.left == -1920 && loaded.profiles[0].source.dpi == 144 &&
          loaded.profiles[0].pending && loaded.profiles[0].entries[0].observed.x == -150 &&
          loaded.profiles[0].entries[1].placed && loaded.profiles[0].active_work.right == 1600 &&
          loaded.profiles[0].active_dpi == 120, "state round trip");
    const auto valid = bytes(state_file);
    for (const auto& corrupt : {valid.substr(0, valid.size() / 2), valid + "garbage", std::string("garbage")}) {
        write(state_file, corrupt);
        check(!m::load_state(loaded, state_file) && loaded.profiles.size() == 1,
              "invalid state rejects without replacing live snapshot");
    }
    auto damaged = valid;
    damaged.back() ^= 1;
    write(state_file, damaged);
    check(!m::load_state(loaded, state_file), "checksum rejects modified payload");
    auto future = valid;
    future[4] = static_cast<char>(99);
    write(state_file, future);
    check(!m::load_state(loaded, state_file), "unknown version rejects");
    write(state_file, settings_before);
    check(!m::load_state(loaded, state_file), "settings cannot be mistaken for state");
    write(state_file, std::string(16 * 1024 * 1024 + 1, 'x'));
    check(!m::load_state(loaded, state_file), "oversized file rejects");
    write(state_file, valid);
    state.profiles[0].entries[0].name.assign(32769, L'x');
    check(!m::save_state(state, state_file) && bytes(state_file) == valid,
          "invalid save preserves last complete snapshot");
    check(m::save_settings(settings, settings_file) && bytes(state_file) == valid,
          "editor save preserves runtime state");
    const HANDLE locked = CreateFileW(state_file.c_str(), GENERIC_READ, FILE_SHARE_READ,
                                      nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    check(locked != INVALID_HANDLE_VALUE, "lock prior snapshot against replacement");
    state.profiles[0].entries[0].name = L"valid";
    check(!m::save_state(state, state_file) && bytes(state_file) == valid,
          "failed replacement preserves prior snapshot");
    if (locked != INVALID_HANDLE_VALUE) CloseHandle(locked);
    const auto blocked = directory / L"blocked";
    std::filesystem::create_directory(blocked);
    check(!m::save_settings(settings, blocked), "failed atomic replacement reports failure");
    std::error_code error;
    std::filesystem::remove_all(directory, error);
    return failures ? 1 : 0;
}
