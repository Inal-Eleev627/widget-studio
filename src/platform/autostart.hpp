#pragma once
#include <windows.h>
#include <filesystem>
#include <optional>
#include <string>

namespace studio {
struct Autostart {
    HKEY root;
    std::filesystem::path runtime;

    // After first registration, a missing Run value means the user opted out.
    std::optional<bool> initialize() const {
        wchar_t current[MAX_PATH + 1]{};
        DWORD bytes = sizeof(current);
        const auto status = RegGetValueW(root, run, name, RRF_RT_REG_SZ, nullptr, current, &bytes);
        if (status == ERROR_SUCCESS) {
            if (current != command() && !set(true))
                return std::nullopt;
            return true;
        }
        if (!missing(status))
            return std::nullopt;

        const auto marker = RegGetValueW(root, settings, initialized, RRF_RT_REG_DWORD, nullptr,
                                         nullptr, nullptr);
        if (marker == ERROR_SUCCESS)
            return false;
        if (!missing(marker) || !set(true))
            return std::nullopt;
        if (!mark_initialized()) {
            RegDeleteKeyValueW(root, run, name);
            return std::nullopt;
        }
        return true;
    }

    bool set(bool enabled) const {
        if (!enabled) {
            if (!mark_initialized())
                return false;
            const auto status = RegDeleteKeyValueW(root, run, name);
            return status == ERROR_SUCCESS || missing(status);
        }
        const auto text = command();
        if (!runtime.is_absolute() || text.size() > MAX_PATH)
            return false;
        const auto bytes = static_cast<DWORD>((text.size() + 1) * sizeof(wchar_t));
        return RegSetKeyValueW(root, run, name, REG_SZ, text.c_str(), bytes) == ERROR_SUCCESS;
    }

  private:
    static constexpr auto run = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
    static constexpr auto name = L"WidgetStudio";
    static constexpr auto settings = L"Software\\WidgetStudio";
    static constexpr auto initialized = L"StartupInitialized";

    bool mark_initialized() const {
        const DWORD done = 1;
        return RegSetKeyValueW(root, settings, initialized, REG_DWORD, &done, sizeof(done)) == ERROR_SUCCESS;
    }
    static bool missing(LSTATUS status) {
        return status == ERROR_FILE_NOT_FOUND || status == ERROR_PATH_NOT_FOUND;
    }
    std::wstring command() const { return L"\"" + runtime.native() + L"\""; }
};
} // namespace studio
