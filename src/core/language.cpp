#include "language.hpp"
#include "spaces.hpp"
#include <windows.h>
namespace studio::ui {
std::filesystem::path language_path() {
    auto file = config_path();
    if (file.empty())
        return {};
    return file.parent_path() / L"ui.ini";
}
bool load_language(const std::filesystem::path& file) {
    if (!file.is_absolute())
        return false;
    wchar_t value[16]{};
    GetPrivateProfileStringW(L"Studio", L"language", L"ru", value, 16, file.c_str());
    return !wcscmp(value, L"en");
}
bool save_language(const std::filesystem::path& file, bool use_english) {
    if (!file.is_absolute())
        return false;
    std::error_code error;
    std::filesystem::create_directories(file.parent_path(), error);
    return !error &&
           WritePrivateProfileStringW(L"Studio", L"language", use_english ? L"en" : L"ru", file.c_str());
}
void use_language(bool use_english) {
    english = use_english;
    ULONG count = 0;
    SetThreadPreferredUILanguages(MUI_LANGUAGE_NAME, english ? L"en-US\0" : L"ru-RU\0", &count);
}
} // namespace studio::ui
