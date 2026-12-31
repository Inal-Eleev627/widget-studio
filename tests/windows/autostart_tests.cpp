#include "platform/autostart.hpp"
#include <cstdio>
#include <string>

namespace {
constexpr auto run = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr auto name = L"WidgetStudio";

bool registered(HKEY root, const wchar_t* expected) {
    wchar_t command[MAX_PATH + 1]{};
    DWORD bytes = sizeof(command);
    const auto status = RegGetValueW(root, run, name, RRF_RT_REG_SZ, nullptr, command, &bytes);
    return expected ? status == ERROR_SUCCESS && !wcscmp(command, expected) : status == ERROR_FILE_NOT_FOUND;
}

int check(HKEY root) {
    const studio::Autostart original{root, LR"(C:\Мои программы\WidgetRuntime.exe)"};
    const studio::Autostart moved{root, LR"(D:\New folder\WidgetRuntime.exe)"};
    if (original.initialize() != true ||
        !registered(root, LR"("C:\Мои программы\WidgetRuntime.exe")"))
        return 1;
    if (moved.initialize() != true || !registered(root, LR"("D:\New folder\WidgetRuntime.exe")"))
        return 2;
    if (!moved.set(false) || !registered(root, nullptr) || original.initialize() != false ||
        !registered(root, nullptr))
        return 3;
    if (!original.set(true) || original.initialize() != true ||
        !registered(root, LR"("C:\Мои программы\WidgetRuntime.exe")"))
        return 4;
    if (RegDeleteKeyValueW(root, run, name) != ERROR_SUCCESS || moved.initialize() != false)
        return 5;
    const studio::Autostart invalid{root, L"WidgetRuntime.exe"};
    if (invalid.set(true) || !registered(root, nullptr))
        return 6;
    // A pre-existing command can predate the first-run marker.
    if (!original.set(true) ||
        RegDeleteTreeW(root, L"Software\\WidgetStudio") != ERROR_SUCCESS ||
        original.initialize() != true || !original.set(false) || original.initialize() != false)
        return 7;
    // A volatile parent rejects creation of nonvolatile registry subkeys.
    HKEY blocked = nullptr;
    if (RegCreateKeyExW(root, L"Blocked", 0, nullptr, REG_OPTION_VOLATILE, KEY_ALL_ACCESS, nullptr,
                        &blocked, nullptr) != ERROR_SUCCESS)
        return 8;
    const studio::Autostart denied{blocked, original.runtime};
    const bool failed = !denied.initialize().has_value() && !denied.set(true);
    RegCloseKey(blocked);
    return failed ? 0 : 9;
}
} // namespace

int main() {
    const auto key = L"Software\\WidgetStudio.AutostartTests." + std::to_wstring(GetCurrentProcessId());
    HKEY root = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, key.c_str(), 0, nullptr, REG_OPTION_NON_VOLATILE, KEY_ALL_ACCESS,
                        nullptr, &root, nullptr) != ERROR_SUCCESS)
        return 10;
    const int result = check(root);
    RegCloseKey(root);
    RegDeleteTreeW(HKEY_CURRENT_USER, key.c_str());
    if (result)
        std::fprintf(stderr, "Autostart scenario failed at step %d\n", result);
    return result;
}
