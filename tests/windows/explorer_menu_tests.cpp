// Include the implementation to exercise its private registry-root seam without
// changing the current user's production Explorer registration.
#include "../../src/platform/explorer_menu.cpp"
#include <wrl/client.h>
#include <propkey.h>
#include <cstdio>
#include <stdexcept>

namespace {
using Microsoft::WRL::ComPtr;
namespace fs = std::filesystem;
void require(bool condition, const char* message) {
    if (!condition)
        throw std::runtime_error(message);
}
struct Fixture {
    std::wstring name = L"Software\\WidgetStudio.ExplorerMenuTests." + std::to_wstring(GetCurrentProcessId());
    HKEY root = nullptr;
    fs::path folder =
        fs::temp_directory_path() / (L"Widget Studio menu test " + std::to_wstring(GetCurrentProcessId()));
    Fixture() {
        require(RegCreateKeyExW(HKEY_CURRENT_USER, name.c_str(), 0, nullptr, 0, KEY_ALL_ACCESS, nullptr,
                                &root, nullptr) == ERROR_SUCCESS,
                "create isolated registry root");
        fs::create_directories(folder / L"Desktop & русский" / L"Direct child");
        fs::create_directories(folder / L"Desktop & русский" / L"Direct child" / L"Nested");
        fs::create_directories(folder / L"Public Desktop" / L"Public child");
        fs::create_directories(folder / L"Elsewhere" / L"Other child");
        fs::create_directories(folder / L"Desktop & русский suffix" / L"Sibling");
    }
    ~Fixture() {
        if (root)
            RegCloseKey(root);
        RegDeleteTreeW(HKEY_CURRENT_USER, name.c_str());
        std::error_code error;
        fs::remove_all(folder, error);
    }
};
std::wstring value(HKEY root, const std::wstring& subkey, const wchar_t* name) {
    DWORD bytes = 0;
    require(RegGetValueW(root, subkey.c_str(), name, RRF_RT_REG_SZ, nullptr, nullptr, &bytes) ==
                ERROR_SUCCESS,
            "registry value exists");
    std::wstring result(bytes / sizeof(wchar_t), L'\0');
    require(RegGetValueW(root, subkey.c_str(), name, RRF_RT_REG_SZ, nullptr, result.data(), &bytes) ==
                ERROR_SUCCESS,
            "registry value readable");
    result.resize(bytes / sizeof(wchar_t) - 1);
    return result;
}
std::vector<std::wstring> menu(HKEY root, const fs::path& item, bool multiple = false) {
    PIDLIST_ABSOLUTE absolute = nullptr;
    require(SUCCEEDED(SHParseDisplayName(item.c_str(), nullptr, &absolute, 0, nullptr)), "parse shell item");
    ComPtr<IShellFolder> parent;
    PCUITEMID_CHILD child = nullptr;
    require(SUCCEEDED(SHBindToParent(absolute, IID_PPV_ARGS(&parent), &child)), "bind shell parent");
    auto parent_id = ILCloneFull(absolute);
    ILRemoveLastID(parent_id);
    HKEY key = nullptr;
    require(RegOpenKeyExW(root, L"Software\\Classes\\Directory", 0, KEY_READ, &key) == ERROR_SUCCESS,
            "open isolated class");
    PCUITEMID_CHILD children[] = {child, child};
    DEFCONTEXTMENU definition{};
    definition.pidlFolder = parent_id;
    definition.psf = parent.Get();
    definition.cidl = multiple ? 2U : 1U;
    definition.apidl = children;
    definition.cKeys = 1;
    definition.aKeys = &key;
    ComPtr<IContextMenu> context;
    const HRESULT created = SHCreateDefaultContextMenu(&definition, IID_PPV_ARGS(&context));
    RegCloseKey(key);
    CoTaskMemFree(parent_id);
    require(SUCCEEDED(created), "create classic shell context menu");
    HMENU popup = CreatePopupMenu();
    const HRESULT queried = context->QueryContextMenu(popup, 0, 1, 0x7fff, CMF_NORMAL);
    require(SUCCEEDED(queried), "query classic shell context menu");
    std::vector<std::wstring> labels;
    for (int index = 0; index < GetMenuItemCount(popup); ++index) {
        wchar_t label[512]{};
        GetMenuStringW(popup, static_cast<UINT>(index), label, 512, MF_BYPOSITION);
        if (std::wstring(label).find(L"space") != std::wstring::npos ||
            std::wstring(label).find(L"пространство") != std::wstring::npos)
            labels.emplace_back(label);
    }
    DestroyMenu(popup);
    CoTaskMemFree(absolute);
    return labels;
}
void verify_known_folder_display(REFKNOWNFOLDERID id) {
    PWSTR path = nullptr;
    if (FAILED(SHGetKnownFolderPath(id, KF_FLAG_DONT_VERIFY, nullptr, &path)))
        return;
    const fs::path directory(path);
    CoTaskMemFree(path);
    std::error_code error;
    // Read metadata only. An existing item catches Desktop's special alias; the
    // synthetic parent resolver also works when the actual desktop is empty.
    for (const auto& entry : fs::directory_iterator(directory, error)) {
        ComPtr<IShellItem2> item;
        PWSTR parent = nullptr;
        if (SUCCEEDED(SHCreateItemFromParsingName(entry.path().c_str(), nullptr, IID_PPV_ARGS(&item))) &&
            SUCCEEDED(item->GetString(PKEY_ItemFolderPathDisplay, &parent))) {
            const bool equal = studio::known_folder(id) == parent;
            CoTaskMemFree(parent);
            require(equal, "known-folder condition matches actual localized child parent property");
            return;
        }
    }
}
void run() {
    verify_known_folder_display(FOLDERID_Desktop);
    verify_known_folder_display(FOLDERID_PublicDesktop);
    Fixture fixture;
    const auto desktop = fixture.folder / L"Desktop & русский";
    const auto common = fixture.folder / L"Public Desktop";
    const fs::path executable = fixture.folder / L"Application folder" / L"WidgetStudio.exe";
    require(studio::install_at(fixture.root, executable,
                               {studio::display_path(desktop), studio::display_path(common)}, true),
            "install commands");
    const auto convert_key = std::wstring(studio::menu_root) + studio::convert_verb;
    require(value(fixture.root, convert_key + L"\\command", nullptr) ==
                L"\"" + executable.wstring() + L"\" --convert-folder \"%1\"",
            "quoted command and selected folder");
    require(value(fixture.root, convert_key, L"MultiSelectModel") == L"Single",
            "single selection registration");
    require(value(fixture.root, convert_key, L"Icon") == L"\"" + executable.wstring() + L"\",-101",
            "drop resource icon");
    const auto expect = [&](const fs::path& item, const wchar_t* label) {
        const auto labels = menu(fixture.root, item);
        if (labels.size() != 1 || labels[0] != label) {
            for (const auto& text : labels)
                std::fwprintf(stderr, L"Observed: %ls\n", text.c_str());
            std::fwprintf(stderr, L"Target: %ls\n", item.c_str());
            throw std::runtime_error("exactly one correct conditional menu label");
        }
    };
    expect(desktop / L"Direct child", L"Convert to space");
    expect(common / L"Public child", L"Convert to space");
    expect(desktop / L"Direct child" / L"Nested", L"Move to Desktop and convert to space");
    expect(fixture.folder / L"Elsewhere" / L"Other child", L"Move to Desktop and convert to space");
    expect(fixture.folder / L"Desktop & русский suffix" / L"Sibling",
           L"Move to Desktop and convert to space");
    expect(desktop, L"Move to Desktop and convert to space");
    require(menu(fixture.root, desktop / L"Direct child", true).empty(), "hide for multiple selection");
    require(studio::install_at(fixture.root, executable,
                               {studio::display_path(desktop), studio::display_path(common)}, false),
            "refresh Russian language");
    expect(desktop / L"Direct child", L"Преобразовать в пространство");
    expect(fixture.folder / L"Elsewhere" / L"Other child",
           L"Перенести на рабочий стол и преобразовать в пространство");
    HKEY unrelated = nullptr;
    const auto unrelated_key = std::wstring(studio::menu_root) + L"UnrelatedApplication";
    require(RegCreateKeyExW(fixture.root, unrelated_key.c_str(), 0, nullptr, 0, KEY_READ, nullptr, &unrelated,
                            nullptr) == ERROR_SUCCESS,
            "create unrelated verb");
    RegCloseKey(unrelated);
    require(studio::remove_at(fixture.root), "remove owned commands");
    require(studio::remove_at(fixture.root), "removal is idempotent");
    HKEY removed = nullptr;
    require(RegOpenKeyExW(fixture.root, convert_key.c_str(), 0, KEY_READ, &removed) == ERROR_FILE_NOT_FOUND,
            "convert command removed");
    require(RegOpenKeyExW(fixture.root, (std::wstring(studio::menu_root) + studio::move_verb).c_str(), 0,
                          KEY_READ, &removed) == ERROR_FILE_NOT_FOUND,
            "move command removed");
    require(RegOpenKeyExW(fixture.root, unrelated_key.c_str(), 0, KEY_READ, &unrelated) == ERROR_SUCCESS,
            "unrelated application unchanged");
    RegCloseKey(unrelated);
}
} // namespace
int main() {
    const HRESULT initialized = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (FAILED(initialized))
        return 1;
    int result = 0;
    try {
        run();
        std::puts("Explorer menu integration passed.");
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        result = 1;
    }
    CoUninitialize();
    return result;
}
