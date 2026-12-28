#include "core/monitor_profiles.hpp"
#include <windows.h>
#include <atomic>
#include <cstdint>
#include <limits>
#include <set>
#include <stdexcept>
#include <vector>

namespace studio::monitors {
namespace {
constexpr std::size_t maximum_bytes = 16 * 1024 * 1024;
constexpr std::uint32_t maximum_string = 32768;
constexpr std::uint32_t maximum_profiles = 256;
constexpr std::uint32_t maximum_entries = 100000;
constexpr std::uint32_t settings_magic = 0x534d5357;
constexpr std::uint32_t state_magic = 0x544d5357;
struct Invalid {};
struct Codec {
    std::vector<unsigned char> data;
    std::size_t position = 0;
    bool reading = false;
    void number(std::uint32_t& value) {
        if (reading) {
            if (data.size() - position < 4) throw Invalid{};
            value = 0;
            for (unsigned shift = 0; shift < 32; shift += 8)
                value |= static_cast<std::uint32_t>(data[position++]) << shift;
        } else {
            if (data.size() > maximum_bytes - 4) throw Invalid{};
            for (unsigned shift = 0; shift < 32; shift += 8)
                data.push_back(static_cast<unsigned char>(value >> shift));
        }
    }
    template<class T> void integer(T& value) {
        auto raw = static_cast<std::uint32_t>(value);
        number(raw);
        if (reading) value = static_cast<T>(static_cast<std::int32_t>(raw));
    }
    void boolean(bool& value) {
        std::uint32_t raw = value ? 1u : 0u;
        number(raw);
        if (raw > 1) throw Invalid{};
        value = raw != 0;
    }
    void string(std::wstring& value) {
        if (!reading && value.size() > maximum_string) throw Invalid{};
        auto size = static_cast<std::uint32_t>(value.size());
        number(size);
        if (size > maximum_string) throw Invalid{};
        if (reading) {
            if (size > (data.size() - position) / 4) throw Invalid{};
            value.resize(size);
        }
        for (auto& character : value) {
            auto raw = static_cast<std::uint32_t>(character);
            number(raw);
            if (raw == 0 || raw > 0xffff) throw Invalid{};
            character = static_cast<wchar_t>(raw);
        }
    }
    template<class T, class F> void list(std::vector<T>& values, std::uint32_t maximum, F element) {
        if (!reading && values.size() > maximum) throw Invalid{};
        auto count = static_cast<std::uint32_t>(values.size());
        number(count);
        if (count > maximum || (reading && count > (data.size() - position) / 4)) throw Invalid{};
        if (reading) values.resize(count);
        for (auto& value : values) element(value);
    }
    void coordinate(LONG& value) {
        integer(value);
        if (value < -1000000 || value > 1000000) throw Invalid{};
    }
    void point(POINT& value) { coordinate(value.x); coordinate(value.y); }
    void rectangle(RECT& value) {
        coordinate(value.left); coordinate(value.top); coordinate(value.right); coordinate(value.bottom);
    }
};
void nonempty_unique(std::set<std::wstring>& ids, const std::wstring& id) {
    if (id.empty() || !ids.insert(id).second) throw Invalid{};
}
void encode(Codec& codec, Settings& settings) {
    codec.boolean(settings.enabled); codec.boolean(settings.temporary);
    codec.boolean(settings.automatic); codec.boolean(settings.combined);
    codec.integer(settings.tint);
    if (settings.tint < 0 || settings.tint > 4) throw Invalid{};
    std::set<std::wstring> ids;
    codec.list(settings.bindings, maximum_profiles, [&](Binding& binding) {
        codec.string(binding.id); codec.string(binding.name); codec.string(binding.preferred);
        nonempty_unique(ids, binding.id);
        std::set<std::wstring> devices;
        codec.list(binding.devices, maximum_profiles, [&](std::wstring& device) {
            codec.string(device); nonempty_unique(devices, device);
        });
    });
}
void encode(Codec& codec, State& state) {
    std::set<std::wstring> ids;
    codec.list(state.profiles, maximum_profiles, [&](Profile& profile) {
        auto& screen = profile.source;
        codec.string(screen.id); codec.string(screen.name); codec.integer(screen.number);
        codec.boolean(screen.primary); codec.rectangle(screen.work); codec.integer(screen.dpi);
        codec.rectangle(screen.bounds);
        nonempty_unique(ids, screen.id);
        if (!screen.dpi || screen.dpi > 9600) throw Invalid{};
        codec.string(profile.active); codec.boolean(profile.pending);
        codec.rectangle(profile.active_work); codec.integer(profile.active_dpi);
        if (!profile.active_dpi || profile.active_dpi > 9600) throw Invalid{};
        std::set<std::wstring> entries;
        codec.list(profile.entries, maximum_entries, [&](Entry& entry) {
            codec.string(entry.id); codec.string(entry.name); codec.string(entry.path);
            nonempty_unique(entries, entry.id);
            codec.point(entry.point); codec.coordinate(entry.size.cx); codec.coordinate(entry.size.cy);
            if (entry.size.cx < 0 || entry.size.cy < 0) throw Invalid{};
            codec.boolean(entry.widget); codec.point(entry.observed); codec.boolean(entry.placed);
        });
    });
    // Legacy snapshots end after profiles. Keep their exact format when no transfer is pending.
    if (codec.reading && codec.position == codec.data.size()) return;
    if (!codec.reading) {
        bool journal = false;
        for (const auto& p : state.profiles) {
            journal |= !p.deployment.empty();
            for (const auto& e : p.entries) journal |= !e.slot.empty();
        }
        if (!journal) return;
    }
    std::set<std::wstring> slots;
    for (auto& p : state.profiles) {
        codec.string(p.deployment);
        codec.integer(p.operation);
        if (p.operation < Action::Restore || p.operation > Action::Prefer) throw Invalid{};
        for (auto& e : p.entries) {
            codec.string(e.slot);
            if (e.slot.empty()) continue;
            nonempty_unique(slots, e.slot);
            codec.string(e.original);
            if (e.widget || e.original.empty() || e.path.empty() || !e.id.starts_with(L"file:") ||
                e.slot.size() != 36 || e.slot.find_first_not_of(L"0123456789abcdef-") != e.slot.npos)
                throw Invalid{};
        }
    }
}
std::uint32_t checksum(const std::vector<unsigned char>& bytes, std::size_t start) {
    std::uint32_t value = 2166136261u;
    for (std::size_t i = start; i < bytes.size(); ++i) value = (value ^ bytes[i]) * 16777619u;
    return value;
}
struct Handle {
    HANDLE value = INVALID_HANDLE_VALUE;
    ~Handle() { if (value != INVALID_HANDLE_VALUE) CloseHandle(value); }
    bool close() {
        const auto old = value;
        value = INVALID_HANDLE_VALUE;
        return CloseHandle(old) != FALSE;
    }
};
template<class T> bool load(T& output, const std::filesystem::path& file, std::uint32_t magic) {
    try {
        Handle handle{CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                  nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr)};
        if (handle.value == INVALID_HANDLE_VALUE) {
            const auto error = GetLastError();
            if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND) { output = T{}; return true; }
            return false;
        }
        LARGE_INTEGER size{};
        if (!GetFileSizeEx(handle.value, &size) || size.QuadPart < 16 ||
            size.QuadPart > static_cast<LONGLONG>(maximum_bytes)) return false;
        Codec codec;
        codec.reading = true;
        codec.data.resize(static_cast<std::size_t>(size.QuadPart));
        DWORD read = 0;
        if (!ReadFile(handle.value, codec.data.data(), static_cast<DWORD>(codec.data.size()), &read, nullptr) ||
            read != codec.data.size()) return false;
        std::uint32_t actual_magic = 0, version = 0, length = 0, digest = 0;
        codec.number(actual_magic); codec.number(version); codec.number(length); codec.number(digest);
        if (actual_magic != magic || version != 1 || length != codec.data.size() - 16 ||
            digest != checksum(codec.data, 16)) return false;
        T candidate{};
        encode(codec, candidate);
        if (codec.position != codec.data.size()) return false;
        output = std::move(candidate);
        return true;
    } catch (...) { return false; }
}
bool atomic_write(const std::filesystem::path& file, const std::vector<unsigned char>& data) {
    std::error_code error;
    if (!file.parent_path().empty()) {
        std::filesystem::create_directories(file.parent_path(), error);
        if (error) return false;
    }
    static std::atomic<unsigned long long> sequence{0};
    auto temporary = file;
    temporary += L".tmp-" + std::to_wstring(GetCurrentProcessId()) + L"-" +
                 std::to_wstring(GetTickCount64()) + L"-" + std::to_wstring(sequence.fetch_add(1));
    Handle handle{CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                             FILE_ATTRIBUTE_NORMAL, nullptr)};
    if (handle.value == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    const bool complete = WriteFile(handle.value, data.data(), static_cast<DWORD>(data.size()), &written, nullptr) &&
                          written == data.size() && FlushFileBuffers(handle.value);
    const bool closed = handle.close();
    if (complete && closed && MoveFileExW(temporary.c_str(), file.c_str(),
                                        MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return true;
    DeleteFileW(temporary.c_str());
    return false;
}
template<class T> bool save(const T& input, const std::filesystem::path& file, std::uint32_t magic,
                            std::vector<unsigned char>* last_write = nullptr) {
    try {
        Codec payload;
        T copy = input;
        encode(payload, copy);
        if (payload.data.size() > maximum_bytes - 16) return false;
        if (last_write && payload.data == *last_write && GetFileAttributesW(file.c_str()) != INVALID_FILE_ATTRIBUTES)
            return true;
        Codec output;
        std::uint32_t version = 1, length = static_cast<std::uint32_t>(payload.data.size());
        auto digest = checksum(payload.data, 0);
        output.number(magic); output.number(version); output.number(length); output.number(digest);
        output.data.insert(output.data.end(), payload.data.begin(), payload.data.end());
        if (!atomic_write(file, output.data)) return false;
        if (last_write) {
            // Keep the equality check exact, with a bounded resident cache.
            if (payload.data.capacity() <= 1024 * 1024) *last_write = std::move(payload.data);
            else last_write->clear();
        }
        return true;
    } catch (...) { return false; }
}
} // namespace
bool load_settings(Settings& out, const std::filesystem::path& file) { return load(out, file, settings_magic); }
bool save_settings(const Settings& settings, const std::filesystem::path& file) { return save(settings, file, settings_magic); }
bool load_state(State& out, const std::filesystem::path& file) { return load(out, file, state_magic); }
bool save_state(const State& state, const std::filesystem::path& file, std::vector<unsigned char>* last_write) {
    return save(state, file, state_magic, last_write);
}
} // namespace studio::monitors
