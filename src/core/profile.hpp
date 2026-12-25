#pragma once
#include <windows.h>
#include <algorithm>
#include <array>
#include <utility>
#include <cerrno>
#include <cwchar>
#include <filesystem>
#include <string>
#include <string_view>
#include <unordered_map>

namespace studio {
// Read the version 1 profile once. Views into the immutable buffer stay valid until destruction.
class Profile {
    using View = std::wstring_view;
    std::wstring data;
    // Profile identifiers are ASCII and case-insensitive. Values retain their original case.
    static wchar_t fold(wchar_t c) {
        return c >= L'A' && c <= L'Z' ? static_cast<wchar_t>(c + L'a' - L'A') : c;
    }
    struct Hash {
        size_t operator()(View key) const noexcept {
            size_t hash = 0;
            for (const auto c : key)
                hash = hash * 131 + fold(c);
            return hash;
        }
    };
    struct Equal {
        bool operator()(View a, View b) const noexcept {
            return a.size() == b.size() &&
                   std::equal(a.begin(), a.end(), b.begin(),
                              [](wchar_t x, wchar_t y) { return fold(x) == fold(y); });
        }
    };
    using Fields = std::unordered_map<View, View, Hash, Equal>;
    std::unordered_map<View, Fields, Hash, Equal> sections;

    static View trim(View value) {
        const auto start = value.find_first_not_of(L" \t\r");
        if (start == View::npos)
            return {};
        return value.substr(start, value.find_last_not_of(L" \t\r") - start + 1);
    }
    static bool read_file(HANDLE file, std::wstring& text) {
        // Stream actual bytes rather than allocating from an untrusted file size.
        std::array<wchar_t, 8192> block;
        std::string legacy;
        bool first = true, unicode = false;
        for (;;) {
            DWORD bytes = 0;
            if (!ReadFile(file, block.data(), sizeof(block), &bytes, nullptr))
                return false;
            if (!bytes)
                break;
            if (first) {
                unicode = bytes >= 2 && block[0] == 0xfeff;
                first = false;
            }
            if (unicode) {
                if (bytes % sizeof(wchar_t))
                    return false;
                text.append(block.data(), bytes / sizeof(wchar_t));
            } else {
                legacy.append(reinterpret_cast<const char*>(block.data()), bytes);
            }
        }
        if (unicode)
            return true;
        if (legacy.empty() || !std::in_range<int>(legacy.size()))
            return false;
        const int length = static_cast<int>(legacy.size());
        const int count = MultiByteToWideChar(CP_ACP, 0, legacy.data(), length, nullptr, 0);
        text.resize(count);
        return count && MultiByteToWideChar(CP_ACP, 0, legacy.data(), length, text.data(), count) == count;
    }

  public:
    Profile() = default;
    Profile(const Profile&) = delete;
    Profile& operator=(const Profile&) = delete;
    bool load(const std::filesystem::path& path) {
        HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr,
                                  OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
        if (file == INVALID_HANDLE_VALUE)
            return false;
        bool ok = false;
        try {
            ok = read_file(file, data);
        } catch (...) {
            CloseHandle(file);
            throw;
        }
        CloseHandle(file);
        if (!ok || data.find(L'\0') != View::npos)
            return false;
        View rest(data);
        if (rest.starts_with(L'\ufeff'))
            rest.remove_prefix(1);
        Fields* group = nullptr;
        while (!rest.empty()) {
            const auto end = rest.find(L'\n');
            const View line = trim(rest.substr(0, end));
            rest.remove_prefix(end == View::npos ? rest.size() : end + 1);
            if (line.empty() || line.front() == L';')
                continue;
            if (line.front() == L'[' && line.back() == L']') {
                group = &sections[trim(line.substr(1, line.size() - 2))];
                continue;
            }
            const auto sign = line.find(L'=');
            if (!group || sign == View::npos)
                continue;
            auto value = trim(line.substr(sign + 1));
            if (value.size() >= 2 && (value.front() == L'"' || value.front() == L'\'') &&
                value.back() == value.front())
                value = value.substr(1, value.size() - 2);
            group->try_emplace(trim(line.substr(0, sign)), value);
        }
        return true;
    }
    bool plausible(int count) const { return count >= 0 && static_cast<size_t>(count) <= sections.size(); }
    std::wstring read(View group, View key) const {
        const auto section = sections.find(group);
        if (section == sections.end())
            return {};
        const auto field = section->second.find(key);
        return field == section->second.end() ? std::wstring{} : std::wstring(field->second);
    }
    bool number(View group, View key, int& result) const {
        const auto value = read(group, key);
        if (value.empty())
            return false;
        wchar_t* end = nullptr;
        errno = 0;
        const auto parsed = std::wcstol(value.c_str(), &end, 10);
        if (errno == ERANGE || end != value.c_str() + value.size() || !std::in_range<int>(parsed))
            return false;
        result = static_cast<int>(parsed);
        return true;
    }
};

// Group fields together in memory. Publish only after a complete, flushed temporary file.
class ProfileWriter {
    std::wstring data{L"\ufeff"};

  public:
    void section(const std::wstring& name) { data.append(L"[").append(name).append(L"]\r\n"); }
    void text(const wchar_t* key, const std::wstring& value) {
        data.append(key).append(L"=\"").append(value).append(L"\"\r\n");
    }
    void number(const wchar_t* key, int value) {
        data.append(key).append(L"=").append(std::to_wstring(value)).append(L"\r\n");
    }
    bool save(const std::filesystem::path& path) const {
        std::filesystem::create_directories(path.parent_path());
        std::array<wchar_t, MAX_PATH> temp{};
        if (!GetTempFileNameW(path.parent_path().c_str(), L"wst", 0, temp.data()))
            return false;
        HANDLE file = CreateFileW(temp.data(), GENERIC_WRITE, 0, nullptr, TRUNCATE_EXISTING,
                                  FILE_ATTRIBUTE_NORMAL, nullptr);
        bool ok = file != INVALID_HANDLE_VALUE;
        if (ok) {
            auto* p = reinterpret_cast<const BYTE*>(data.data());
            size_t remaining = data.size() * sizeof(wchar_t);
            while (remaining) {
                const DWORD bytes = static_cast<DWORD>(std::min<size_t>(remaining, 1 << 20));
                DWORD written = 0;
                if (!WriteFile(file, p, bytes, &written, nullptr) || written != bytes) {
                    ok = false;
                    break;
                }
                remaining -= bytes;
                p += bytes;
            }
            ok = ok && FlushFileBuffers(file);
            CloseHandle(file);
        }
        if (ok)
            ok = MoveFileExW(temp.data(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) !=
                 FALSE;
        if (!ok)
            DeleteFileW(temp.data());
        return ok;
    }
};
} // namespace studio
