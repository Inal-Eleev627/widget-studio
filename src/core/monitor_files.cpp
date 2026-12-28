#include "monitor_files.hpp"
#include <algorithm>
#include <cstring>

namespace studio::monitors {
namespace fs = std::filesystem;
namespace {
struct Handle {
    HANDLE value;
    ~Handle() {
        if (value != INVALID_HANDLE_VALUE)
            CloseHandle(value);
    }
};
constexpr auto sharing = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;
constexpr auto flags = FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT;

std::wstring identity(HANDLE file) {
    FILE_ID_INFO info{};
    const bool found = GetFileInformationByHandleEx(file, FileIdInfo, &info, sizeof(info)) != FALSE;
    if (!found)
        return {};
    constexpr wchar_t digits[] = L"0123456789abcdef";
    std::wstring result = L"file:";
    for (int bit = 60; bit >= 0; bit -= 4)
        result += digits[(info.VolumeSerialNumber >> bit) & 15];
    result += L':';
    for (const auto byte : info.FileId.Identifier) {
        result += digits[byte >> 4];
        result += digits[byte & 15];
    }
    return result;
}

bool directory(const fs::path& path) {
    const auto attr = GetFileAttributesW(path.c_str());
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) &&
           !(attr & FILE_ATTRIBUTE_REPARSE_POINT);
}
bool simple(const fs::path& path) {
    const auto name = path.filename().wstring();
    return path.is_absolute() && !name.empty() && name != L"." && name != L".." &&
           name.find_first_of(L":/\\") == name.npos && path == path.lexically_normal();
}
bool safe_object(const fs::path& path) {
    const auto attr = GetFileAttributesW(path.c_str());
    return attr != INVALID_FILE_ATTRIBUTES &&
           !(attr & (FILE_ATTRIBUTE_SYSTEM | FILE_ATTRIBUTE_REPARSE_POINT));
}
// Operate on the verified object itself. No fallback to copying or replacing the destination.
bool relocate(Entry& e, const fs::path& destination) {
    if (!simple(destination) || !safe_object(e.path))
        return false;
    Handle file{CreateFileW(e.path.c_str(), DELETE | FILE_READ_ATTRIBUTES, sharing, nullptr, OPEN_EXISTING,
                            flags, nullptr)};
    if (file.value == INVALID_HANDLE_VALUE || identity(file.value) != e.id)
        return false;
    const auto length = destination.native().size() * sizeof(wchar_t);
    if (length > 65534)
        return false;
    std::vector<unsigned char> data(sizeof(FILE_RENAME_INFO) + length);
    auto* rename = reinterpret_cast<FILE_RENAME_INFO*>(data.data());
    rename->FileNameLength = static_cast<DWORD>(length);
    std::memcpy(rename->FileName, destination.c_str(), length);
    if (!SetFileInformationByHandle(file.value, FileRenameInfo, rename, static_cast<DWORD>(data.size())))
        return false;
    e.path = destination.wstring();
    return true;
}
void clear(Entry& e) {
    e.original.clear();
    e.slot.clear();
}
} // namespace

std::wstring file_identity(const fs::path& path) {
    Handle h{
        CreateFileW(path.c_str(), FILE_READ_ATTRIBUTES, sharing, nullptr, OPEN_EXISTING, flags, nullptr)};
    return h.value == INVALID_HANDLE_VALUE ? std::wstring{} : identity(h.value);
}
fs::path MonitorFiles::storage(const Entry& e) const {
    const fs::path source = e.original.empty() ? e.path : e.original;
    if (!simple(source) || !desktops.contains(source))
        return {};
    // There are at most two desktop roots. Resolve mount points once per session.
    auto& cached = !_wcsicmp(source.parent_path().c_str(), desktops.personal.c_str()) ? personal : shared;
    if (cached.empty()) {
        const auto volume = storage_volume(source.parent_path(), snapshot);
        cached = (volume.empty() ? snapshot.parent_path() : volume / L"WidgetStudio") / L"MonitorStorage";
    }
    return cached;
}
fs::path MonitorFiles::slot_path(const Entry& e) const {
    if (e.slot.size() != 36 || e.slot.find_first_not_of(L"0123456789abcdef-") != e.slot.npos)
        return {};
    const auto base = storage(e);
    if (base.empty() || !directory(base.parent_path()) || !directory(base))
        return {};
    return base / e.slot;
}
bool MonitorFiles::prepare(Entry& e) const {
    if (e.widget || !e.slot.empty() || !e.id.starts_with(L"file:") || !e.original.empty())
        return false;
    const auto base = storage(e);
    if (base.empty() || !safe_object(e.path))
        return false;
    for (const auto& dir : {base.parent_path(), base})
        if (!directory(dir) && !CreateDirectoryW(dir.c_str(), nullptr))
            return false;
    auto guid = new_space_id();
    if (guid.empty() || !CreateDirectoryW((base / guid).c_str(), nullptr))
        return false;
    e.slot = std::move(guid);
    e.original = e.path;
    return true;
}
void MonitorFiles::cancel(Entry& e) const {
    const auto dir = slot_path(e);
    if (!dir.empty() && directory(dir))
        RemoveDirectoryW(dir.c_str()); // Only empty slots.
    clear(e);
}
bool MonitorFiles::park(Entry& e) const {
    const auto dir = slot_path(e);
    if (dir.empty() || !directory(dir) || e.path != e.original)
        return false;
    if (relocate(e, dir / fs::path(e.original).filename()))
        return true;
    cancel(e);
    return false;
}
bool MonitorFiles::put_back(Entry& e) const {
    if (e.slot.empty())
        return true;
    const auto dir = slot_path(e);
    if (dir.empty() || !directory(dir) || fs::path(e.path).parent_path() != dir)
        return false;
    // Leave the journal intact while an editor still owns sidecars or a conflicting item.
    std::error_code error;
    fs::directory_iterator it(dir, error), end;
    if (error || it == end || it->path() != fs::path(e.path) || it.increment(error) != end || error)
        return false;
    const auto to = fs::path(e.original).parent_path() / fs::path(e.path).filename();
    if (!relocate(e, to))
        return false;
    RemoveDirectoryW(dir.c_str());
    clear(e);
    return true;
}

// Reconcile both sides before observing Explorer. A slot never owns siblings of the source.
bool MonitorFiles::reconcile(Profile& profile) const {
    bool ok = true;
    std::erase_if(profile.entries, [&](Entry& e) {
        if (e.slot.empty())
            return false;
        const auto dir = slot_path(e);
        const fs::path known = e.path, source = e.original;
        if (dir.empty() || !simple(known) || (known != source && known.parent_path() != dir)) {
            ok = false;
            return false;
        }
        const auto back = source.parent_path() / known.filename();
        const auto expected = dir / known.filename();
        const bool present = directory(dir);
        if (present && file_identity(expected) == e.id) {
            if (known != expected)
                e.path = expected.wstring();
            return false;
        }
        // Interrupted before moving, or after returning but before the next snapshot.
        if (file_identity(back) == e.id) {
            // An empty slot left behind by a user drag is distinct from a completed
            // return (slot removed) or a staged intent that has not moved yet.
            if (present && !RemoveDirectoryW(dir.c_str())) {
                ok = false;
                return false;
            }
            const bool dragged = present && known != source && profile.deployment.empty();
            e.path = back.wstring();
            clear(e);
            return dragged;
        }
        if (!present) {
            ok = false;
            return false;
        }
        std::error_code ec;
        fs::path match, replacement;
        size_t count = 0;
        for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
            const auto& path = it->path();
            ++count;
            if (file_identity(path) == e.id)
                match = path;
            if (path == expected)
                replacement = path;
        }
        if (ec) {
            ok = false;
            return false;
        }
        if (!match.empty()) {
            e.path = match.wstring();
            e.name = match.filename().wstring();
            return false;
        }
        // An editor may save via ReplaceFile. Only adopt an unambiguous exact-name replacement.
        if (count == 1 && !replacement.empty() && !directory(replacement) && safe_object(replacement)) {
            auto id = file_identity(replacement);
            if (!id.empty()) {
                e.id = std::move(id);
                e.path = replacement.wstring();
                return false;
            }
        }
        if (!count && known != source && RemoveDirectoryW(dir.c_str()))
            return true;
        ok = false;
        return false;
    });
    return ok;
}
} // namespace studio::monitors
