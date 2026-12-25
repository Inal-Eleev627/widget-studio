#include "explorer_menu.hpp"
#include "core/language.hpp"
#include <windows.h>
#include <shlobj.h>
#include <propkey.h>
#include <wrl/client.h>
#include <wrl/implements.h>
#include <filesystem>
#include <string>
#include <vector>

namespace studio {
namespace {
namespace fs = std::filesystem;
constexpr auto menu_root = L"Software\\Classes\\Directory\\shell\\";
constexpr auto convert_verb = L"WidgetStudio.ConvertToSpace";
constexpr auto move_verb = L"WidgetStudio.MoveToDesktopAndConvertToSpace";

struct RegistryKey {
    HKEY value = nullptr;
    ~RegistryKey() {
        if (value)
            RegCloseKey(value);
    }
    RegistryKey() = default;
    RegistryKey(const RegistryKey&) = delete;
    RegistryKey& operator=(const RegistryKey&) = delete;
};
bool set_text(HKEY key, const wchar_t* name, const std::wstring& text) {
    return RegSetValueExW(key, name, 0, REG_SZ, reinterpret_cast<const BYTE*>(text.c_str()),
                          static_cast<DWORD>((text.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS;
}
bool remove_at(HKEY root) {
    bool result = true;
    for (const auto* verb : {convert_verb, move_verb}) {
        const auto key = std::wstring(menu_root) + verb;
        const LSTATUS status = RegDeleteTreeW(root, key.c_str());
        result =
            (status == ERROR_SUCCESS || status == ERROR_FILE_NOT_FOUND || status == ERROR_PATH_NOT_FOUND) &&
            result;
    }
    return result;
}
class FindData final
    : public Microsoft::WRL::RuntimeClass<Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>,
                                          IFileSystemBindData> {
    WIN32_FIND_DATAW data_{};

  public:
    FindData() { data_.dwFileAttributes = FILE_ATTRIBUTE_NORMAL; }
    IFACEMETHODIMP SetFindData(const WIN32_FIND_DATAW* data) override {
        if (!data)
            return E_POINTER;
        data_ = *data;
        return S_OK;
    }
    IFACEMETHODIMP GetFindData(WIN32_FIND_DATAW* data) override {
        if (!data)
            return E_POINTER;
        *data = data_;
        return S_OK;
    }
};
std::wstring display_path(const fs::path& path) {
    // Ask a synthetic child's parent property. Desktop's own ItemPathDisplay
    // can use an unlocalized path while its children's parent paths are localized.
    // Bind metadata avoids creating a file, and also supports empty desktops.
    Microsoft::WRL::ComPtr<IBindCtx> context;
    if (FAILED(CreateBindCtx(0, &context)))
        return {};
    const auto data = Microsoft::WRL::Make<FindData>();
    wchar_t parameter[] = STR_FILE_SYS_BIND_DATA;
    if (!data || FAILED(context->RegisterObjectParam(parameter, data.Get())))
        return {};
    Microsoft::WRL::ComPtr<IShellItem2> item;
    Microsoft::WRL::ComPtr<IShellItem> parent;
    if (FAILED(SHCreateItemFromParsingName(path.c_str(), nullptr, IID_PPV_ARGS(&parent))) ||
        FAILED(SHCreateItemFromRelativeName(parent.Get(), L"WidgetStudio.ParentDisplayProbe", context.Get(),
                                            IID_PPV_ARGS(&item))))
        return {};
    PWSTR text = nullptr;
    if (FAILED(item->GetString(PKEY_ItemFolderPathDisplay, &text)))
        return {};
    std::wstring result(text);
    CoTaskMemFree(text);
    return result;
}
bool install_at(HKEY root, const fs::path& executable, const std::vector<std::wstring>& desktops,
                bool english) {
    if (executable.empty() || desktops.empty())
        return false;
    std::wstring condition;
    for (const auto& desktop : desktops) {
        if (desktop.empty() || desktop.find(L'"') != std::wstring::npos)
            return false;
        if (!condition.empty())
            condition += L" OR ";
        // ItemFolderPathDisplay describes the selected item's parent, so equality
        // matches immediate children only. Canonical property names avoid UI locale.
        condition += L"System.ItemFolderPathDisplay:=\"" + desktop + L"\"";
    }
    condition = L"(" + condition + L")";
    const auto quoted_executable = L"\"" + executable.wstring() + L"\"";
    const auto command = quoted_executable + L" --convert-folder \"%1\"";
    for (const bool move : {false, true}) {
        RegistryKey key;
        const auto path = std::wstring(menu_root) + (move ? move_verb : convert_verb);
        if (RegCreateKeyExW(root, path.c_str(), 0, nullptr, 0, KEY_SET_VALUE | KEY_CREATE_SUB_KEY, nullptr,
                            &key.value, nullptr) != ERROR_SUCCESS)
            return false;
        const wchar_t* label = move ? (english ? L"Move to Desktop and convert to space"
                                               : L"Перенести на рабочий стол и преобразовать в пространство")
                                    : (english ? L"Convert to space" : L"Преобразовать в пространство");
        RegistryKey invocation;
        if (!set_text(key.value, L"MUIVerb", label) ||
            !set_text(key.value, L"Icon", quoted_executable + L",-101") ||
            !set_text(key.value, L"MultiSelectModel", L"Single") ||
            !set_text(key.value, L"AppliesTo", move ? L"NOT " + condition : condition) ||
            RegCreateKeyExW(key.value, L"command", 0, nullptr, 0, KEY_SET_VALUE, nullptr, &invocation.value,
                            nullptr) != ERROR_SUCCESS ||
            !set_text(invocation.value, nullptr, command))
            return false;
    }
    return true;
}
std::wstring known_folder(REFKNOWNFOLDERID id) {
    PWSTR path = nullptr;
    if (FAILED(SHGetKnownFolderPath(id, KF_FLAG_DONT_VERIFY, nullptr, &path)))
        return {};
    const std::wstring result = display_path(path);
    CoTaskMemFree(path);
    return result;
}
} // namespace
bool install_explorer_menu() {
    struct Apartment {
        HRESULT status = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        ~Apartment() {
            if (SUCCEEDED(status))
                CoUninitialize();
        }
    } apartment;
    if (FAILED(apartment.status) && apartment.status != RPC_E_CHANGED_MODE)
        return false;
    std::wstring executable(32768, L'\0');
    const DWORD length =
        GetModuleFileNameW(nullptr, executable.data(), static_cast<DWORD>(executable.size()));
    if (!length || length >= executable.size())
        return false;
    executable.resize(length);
    const auto desktop = known_folder(FOLDERID_Desktop);
    const auto common = known_folder(FOLDERID_PublicDesktop);
    if (desktop.empty())
        return false;
    std::vector<std::wstring> desktops{desktop};
    if (!common.empty() && common != desktop)
        desktops.push_back(common);
    const bool installed = install_at(HKEY_CURRENT_USER, fs::path(executable), desktops, ui::english);
    if (installed)
        SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    return installed;
}
bool remove_explorer_menu() {
    const bool removed = remove_at(HKEY_CURRENT_USER);
    if (removed)
        SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    return removed;
}
} // namespace studio
