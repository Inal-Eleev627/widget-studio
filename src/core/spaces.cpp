#include "desktop_folder.hpp"
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <exdisp.h>
#include <shlguid.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <cerrno>
#include <climits>
#include <cwchar>
#include <limits>

namespace studio {
static Microsoft::WRL::ComPtr<IFolderView2> desktop_view() {
    using Microsoft::WRL::ComPtr;
    ComPtr<IShellWindows> windows;
    ComPtr<IDispatch> dispatch;
    ComPtr<IServiceProvider> provider;
    ComPtr<IShellBrowser> browser;
    ComPtr<IShellView> view;
    ComPtr<IFolderView2> folder;
    VARIANT location{}, empty{};
    location.vt = VT_I4;
    location.lVal = CSIDL_DESKTOP;
    long handle = 0;
    if (SUCCEEDED(
            CoCreateInstance(CLSID_ShellWindows, nullptr, CLSCTX_LOCAL_SERVER, IID_PPV_ARGS(&windows))) &&
        windows->FindWindowSW(&location, &empty, SWC_DESKTOP, &handle, SWFO_NEEDDISPATCH, &dispatch) ==
            S_OK &&
        dispatch && SUCCEEDED(dispatch.As(&provider)) &&
        SUCCEEDED(provider->QueryService(SID_STopLevelBrowser, IID_PPV_ARGS(&browser))) &&
        SUCCEEDED(browser->QueryActiveShellView(&view)) && view && SUCCEEDED(view.As(&folder)))
        return folder;
    return {};
}
void refresh_desktop_view() {
    auto folder = desktop_view();
    Microsoft::WRL::ComPtr<IShellView> view;
    if (folder && SUCCEEDED(folder.As(&view)))
        view->Refresh();
}
int desktop_icon_size() {
    auto folder = desktop_view();
    int size = 0;
    FOLDERVIEWMODE mode{};
    if (folder && SUCCEEDED(folder->GetViewModeAndIconSize(&mode, &size)) && size > 0)
        return size;
    return 48;
}
void locate_desktop_icon(Space& space) {
    auto folder = desktop_view();
    if (!folder)
        return;
    Microsoft::WRL::ComPtr<IShellView> view;
    HWND window{};
    if (FAILED(folder.As(&view)) || FAILED(view->GetWindow(&window)))
        return;
    int count = 0;
    folder->ItemCount(SVGIO_ALLVIEW, &count);
    for (int i = 0; i < count; ++i) {
        PITEMID_CHILD item = nullptr;
        if (FAILED(folder->Item(i, &item)) || !item)
            continue;
        wchar_t path[MAX_PATH]{};
        POINT point{};
        const bool found = SHGetPathFromIDListW(item, path) &&
                           !_wcsicmp(path, space.desktop_folder.c_str()) &&
                           SUCCEEDED(folder->GetItemPosition(item, &point));
        CoTaskMemFree(item);
        if (found && ClientToScreen(window, &point)) {
            POINT spacing{};
            folder->GetSpacing(&spacing);
            space.x = point.x + spacing.x / 2;
            space.y = point.y + spacing.y / 2;
            break;
        }
    }
}
namespace {
constexpr DWORD max_config_bytes = 1024 * 1024;
bool text_valid(const std::wstring& value, std::size_t limit) {
    return !value.empty() && value.size() <= limit &&
           std::none_of(value.begin(), value.end(), [](wchar_t c) { return c < L' '; });
}
bool target_valid(const std::wstring& path) {
    return text_valid(path, 32700) && std::filesystem::path(path).is_absolute();
}
bool valid_id(const std::wstring& id) {
    return !id.empty() && id.size() <= 64 &&
           id.find_first_not_of(L"0123456789abcdefghijklmnopqrstuvwxyz-") == std::wstring::npos;
}
bool valid(const Spaces& spaces) {
    if (spaces.size() > max_spaces)
        return false;
    std::vector<std::wstring> ids;
    for (const auto& space : spaces) {
        if (!valid_id(space.id) || std::find(ids.begin(), ids.end(), space.id) != ids.end())
            return false;
        ids.push_back(space.id);
        if (space.icon_mode < IconMode::Desktop || space.icon_mode > IconMode::Adaptive)
            return false;
        if (space.sort_by < SortBy::Manual || space.sort_by > SortBy::Modified ||
            (!space.storage_volume.empty() &&
             (!target_valid(space.storage_volume.wstring()) ||
              space.storage_volume != space.storage_volume.lexically_normal())) ||
            (!space.restore_path.empty() &&
             (!target_valid(space.restore_path.wstring()) || !space.desktop_folder.empty())) ||
            (!space.desktop_folder.empty() && !target_valid(space.desktop_folder.wstring())))
            return false;
        if (space.custom_rgb < -1 || space.custom_rgb > 0xffffff || !text_valid(space.name, 255) ||
            space.items.size() > max_items || space.size < 1 || space.expanded_size < 1 || space.tint < 0 ||
            space.tint > 4 || space.transparency < 0 || space.transparency > 100 || space.blur < 0 ||
            space.blur > 36 || space.duration < 300 || space.duration > 1600)
            return false;
        for (const auto& item : space.items) {
            if (!text_valid(item.name, 260))
                return false;
            if (item.sample >= 0) {
                if (item.sample > 8 || !item.path.empty())
                    return false;
            } else if (item.sample != -1 || !target_valid(item.path))
                return false;
        }
    }
    return true;
}
std::wstring section(std::size_t index) { return L"space." + std::to_wstring(index); }
std::wstring read(const std::filesystem::path& path, const std::wstring& group, const wchar_t* key) {
    std::array<wchar_t, 32768> buffer{};
    const DWORD length = GetPrivateProfileStringW(group.c_str(), key, L"", buffer.data(),
                                                  static_cast<DWORD>(buffer.size()), path.c_str());
    if (length >= buffer.size() - 1)
        return {};
    return std::wstring(buffer.data(), length);
}
bool number(const std::filesystem::path& path, const std::wstring& group, const wchar_t* key, int& result) {
    const auto value = read(path, group, key);
    if (value.empty())
        return false;
    wchar_t* end = nullptr;
    errno = 0;
    const auto parsed = std::wcstol(value.c_str(), &end, 10);
    if (errno == ERANGE || end != value.c_str() + value.size() || parsed < INT_MIN || parsed > INT_MAX)
        return false;
    result = static_cast<int>(parsed);
    return true;
}
bool write(const std::filesystem::path& path, const std::wstring& group, const wchar_t* key,
           const std::wstring& value) {
    return WritePrivateProfileStringW(group.c_str(), key, value.c_str(), path.c_str()) != FALSE;
}
bool write_number(const std::filesystem::path& path, const std::wstring& group, const wchar_t* key,
                  int value) {
    return write(path, group, key, std::to_wstring(value));
}
bool write_text(const std::filesystem::path& path, const std::wstring& group, const wchar_t* key,
                const std::wstring& value) {
    return write(path, group, key, L"\"" + value + L"\"");
}
} // namespace
std::wstring new_space_id() {
    GUID id{};
    if (FAILED(CoCreateGuid(&id)))
        return {};
    wchar_t buffer[40]{};
    if (!StringFromGUID2(id, buffer, 40))
        return {};
    std::wstring result(buffer + 1, 36);
    CharLowerBuffW(result.data(), static_cast<DWORD>(result.size()));
    return result;
}
std::filesystem::path space_folder(const Space& space, const std::filesystem::path& config) {
    if (!config.is_absolute() || !valid_id(space.id))
        return {};
    if (!space.desktop_folder.empty())
        return space.desktop_folder;
    if (!space.storage_volume.empty())
        return space.storage_volume / L"WidgetStudio" / L"Spaces" / space.id;
    return config.parent_path() / L"Spaces" / space.id;
}
bool ensure_folder(const Space& space, const std::filesystem::path& config) {
    const auto folder = space_folder(space, config);
    if (folder.empty())
        return false;
    std::error_code ec;
    if (!space.converted())
        std::filesystem::create_directories(folder, ec);
    return !ec && std::filesystem::is_directory(folder, ec);
}
bool managed_item(const Space& space, const Item& item, const std::filesystem::path& config) {
    return !item.path.empty() && !_wcsicmp(std::filesystem::path(item.path).parent_path().c_str(),
                                           space_folder(space, config).c_str());
}
std::wstring display_name(const std::filesystem::path& path) {
    SHFILEINFOW info{};
    std::wstring name = path.filename().wstring();
    if (SHGetFileInfoW(path.c_str(), 0, &info, sizeof(info), SHGFI_DISPLAYNAME) && info.szDisplayName[0])
        name = info.szDisplayName;
    const auto ext = path.extension().wstring();
    if ((!_wcsicmp(ext.c_str(), L".lnk") || !_wcsicmp(ext.c_str(), L".url")) &&
        !_wcsicmp(name.c_str(), path.filename().c_str()))
        name = path.stem().wstring();
    return name.empty() ? path.wstring() : name;
}
bool refresh_folder(Space& space, const std::filesystem::path& config) {
    const auto folder = space_folder(space, config);
    if (folder.empty())
        return false;
    std::error_code ec;
    std::filesystem::directory_iterator files(folder, ec), end;
    if (ec && ec != std::errc::no_such_file_or_directory)
        return false;
    std::vector<std::filesystem::path> paths;
    for (; files != end; files.increment(ec)) {
        if (ec)
            return false;
        const auto& path = files->path();
        const DWORD attrs = GetFileAttributesW(path.c_str());
        if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_HIDDEN))
            continue;
        paths.push_back(path);
    }
    if (ec && ec != std::errc::no_such_file_or_directory)
        return false;
    std::sort(paths.begin(), paths.end());
    auto next = space.items;
    // Keep the existing order stable when unrelated files arrive.
    std::erase_if(next, [&](const Item& item) {
        if (item.sample >= 0)
            return !paths.empty();
        if (!managed_item(space, item, config))
            return false;
        return !std::binary_search(paths.begin(), paths.end(), std::filesystem::path(item.path));
    });
    for (const auto& path : paths) {
        if (next.size() >= max_items)
            break;
        if (std::none_of(next.begin(), next.end(),
                         [&](const Item& item) { return !_wcsicmp(item.path.c_str(), path.c_str()); }))
            next.push_back({display_name(path), path.wstring(), -1});
    }
    if (space.sort_by == SortBy::Manual && next == space.items)
        return false;
    space.items.swap(next);
    sort_items(space, space.sort_by, space.descending);
    return next != space.items;
}
const std::wstring& sample_name(int index) {
    static const std::array<std::wstring, 9> ru{L"Figma",     ui::brief.russian,  ui::mountains.russian,
                                                L"Blender",   ui::house.russian,  ui::estimate.russian,
                                                L"Photoshop", ui::sketch.russian, ui::sea.russian};
    static const std::array<std::wstring, 9> en{
        L"Figma",     ui::brief.english_text,  ui::mountains.english_text,
        L"Blender",   ui::house.english_text,  ui::estimate.english_text,
        L"Photoshop", ui::sketch.english_text, ui::sea.english_text};
    return (ui::english ? en : ru).at(index);
}
Spaces defaults() {
    Spaces spaces(3);
    for (size_t i = 0; i < spaces.size(); ++i)
        spaces[i].id = L"default-" + std::to_wstring(i);
    spaces[1].name = studio::ui::personal();
    spaces[1].tint = 2;
    spaces[2].name = studio::ui::projects();
    spaces[2].tint = 3;
    for (int i = 0; i < 9; ++i)
        spaces[0].items.push_back({sample_name(i), {}, i});
    return spaces;
}
std::filesystem::path config_path() {
    PWSTR local = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_DEFAULT, nullptr, &local)))
        return {};
    const auto result = std::filesystem::path(local) / L"WidgetStudio" / L"spaces.ini";
    CoTaskMemFree(local);
    return result;
}
bool same_item(const Item& a, const Item& b) {
    return a.sample == b.sample && (a.sample >= 0 || !_wcsicmp(a.path.c_str(), b.path.c_str()));
}
namespace {
std::wstring placement_id(const Space& s, const Item& item, const std::filesystem::path& path) {
    if (item.sample >= 0)
        return L"demo:" + std::to_wstring(item.sample);
    if (managed_item(s, item, path))
        return L"file:" + std::filesystem::path(item.path).filename().wstring();
    return L"link:" + item.path;
}
void restore_layout(Space& s, const std::filesystem::path& path, const std::wstring& group) {
    int count = 0;
    if (!number(path, group, L"placements", count) || count <= 0 || count > max_items)
        return;
    // Older builds stored positions relative to the shape's inscribed circle.
    const float inset = s.open_shape.custom() && read(path, group, L"contourLayout") != L"1"
                            ? *std::min_element(s.open_shape.radii.begin(), s.open_shape.radii.end())
                            : 1.f;
    std::vector<std::wstring> ids;
    for (const auto& item : s.items)
        ids.push_back(placement_id(s, item, path));
    for (int i = 0; i < count; ++i) {
        const auto key = group + L".placement." + std::to_wstring(i);
        const auto id = read(path, key, L"item");
        const auto found = std::find_if(
            ids.begin(), ids.end(), [&](const auto& value) { return !_wcsicmp(value.c_str(), id.c_str()); });
        if (found == ids.end())
            continue;
        const size_t index = static_cast<size_t>(found - ids.begin());
        int x = -1, y = -1, slot = -1;
        auto& placement = s.items[index].placement;
        if (number(path, key, L"x", x) && number(path, key, L"y", y) && x >= 0 && x <= 800 && y >= 0 &&
            y <= 800) {
            placement.x = static_cast<int>(std::lround(400 + (x - 400) * inset));
            placement.y = static_cast<int>(std::lround(400 + (y - 400) * inset));
        }
        if (number(path, key, L"slot", slot) && slot >= 0 && static_cast<size_t>(slot) < s.items.size()) {
            placement.ordered = true;
            std::swap(s.items[index], s.items[slot]);
            std::swap(ids[index], ids[slot]);
        }
    }
}
} // namespace
Spaces load_spaces(const std::filesystem::path& input, bool* loaded) {
    if (loaded)
        *loaded = false;
    try {
        if (input.empty())
            return defaults();
        const auto path = std::filesystem::absolute(input);
        std::error_code error;
        const auto bytes = std::filesystem::file_size(path, error);
        if (error || bytes > max_config_bytes)
            return defaults();
        int version = 0, count = 0;
        if (!number(path, L"WidgetStudio", L"version", version) || version != 1 ||
            !number(path, L"WidgetStudio", L"count", count) || count < 0 || count > max_spaces)
            return defaults();
        Spaces spaces;
        for (int i = 0; i < count; ++i) {
            Space space;
            const auto group = section(static_cast<std::size_t>(i));
            int icons = 0;
            if (number(path, group, L"iconMode", icons) && icons >= 0 &&
                icons <= static_cast<int>(IconMode::Adaptive))
                space.icon_mode = static_cast<IconMode>(icons);
            space.name = read(path, group, L"name");
            space.desktop_folder = read(path, group, L"desktopFolder");
            space.restore_path = read(path, group, L"restorePath");
            space.storage_volume = read(path, group, L"storageVolume");
            int sort = 0;
            if (number(path, group, L"sortBy", sort) && sort >= 0 &&
                sort <= static_cast<int>(SortBy::Modified))
                space.sort_by = static_cast<SortBy>(sort);
            space.descending = read(path, group, L"descending") == L"1";
            space.originally_hidden = read(path, group, L"originallyHidden") == L"1";
            number(path, group, L"waterRGB", space.custom_rgb);
            if (!number(path, group, L"expandedSize", space.expanded_size)) {
                int previous = 144;
                number(path, group, L"size", previous);
                space.expanded_size = MulDiv(previous, 95, 35);
            }
            space.closed_shape = Shape::decode(read(path, group, L"closedShape"));
            space.open_shape = Shape::decode(read(path, group, L"openShape"));
            space.closed_title = TitleStyle::decode(read(path, group, L"closedTitle"), TitleStyle::closed());
            space.open_title = TitleStyle::decode(read(path, group, L"openTitle"), TitleStyle{});
            space.id = read(path, group, L"id");
            if (space.id.empty())
                space.id = L"legacy-" + std::to_wstring(i);
            int items = 0, ripple = 0, visible = 0;
            if (!number(path, group, L"x", space.x) || !number(path, group, L"y", space.y) ||
                !number(path, group, L"size", space.size) || !number(path, group, L"tint", space.tint) ||
                !number(path, group, L"transparency", space.transparency) ||
                !number(path, group, L"blur", space.blur) ||
                !number(path, group, L"duration", space.duration) ||
                !number(path, group, L"ripple", ripple) || !number(path, group, L"visible", visible) ||
                !number(path, group, L"items", items) || items < 0 || items > max_items || ripple < 0 ||
                ripple > 1 || visible < 0 || visible > 1)
                return defaults();
            space.ripple = ripple != 0;
            space.visible = visible != 0;
            for (int j = 0; j < items; ++j) {
                const auto item_group = group + L".item." + std::to_wstring(j);
                Item item{read(path, item_group, L"name"), read(path, item_group, L"path"), -1};
                if (!number(path, item_group, L"sample", item.sample))
                    return defaults();
                if (item.sample < 0 && target_valid(item.path))
                    item.name = display_name(item.path);
                space.items.push_back(std::move(item));
            }
            spaces.push_back(std::move(space));
        }
        if (!valid(spaces))
            return defaults();
        for (size_t i = 0; i < spaces.size(); ++i) {
            refresh_folder(spaces[i], path);
            if (spaces[i].sort_by == SortBy::Manual)
                restore_layout(spaces[i], path, section(i));
        }
        if (loaded)
            *loaded = true;
        return spaces;
    } catch (const std::filesystem::filesystem_error&) {
        return defaults();
    }
}
bool save_spaces(const Spaces& spaces, const std::filesystem::path& input) {
    if (input.empty() || !valid(spaces))
        return false;
    std::filesystem::path temporary;
    try {
        const auto path = std::filesystem::absolute(input);
        std::filesystem::create_directories(path.parent_path());
        std::array<wchar_t, MAX_PATH> filename{};
        if (!GetTempFileNameW(path.parent_path().c_str(), L"wst", 0, filename.data()))
            return false;
        temporary = filename.data();
        HANDLE file = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, TRUNCATE_EXISTING,
                                  FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) {
            DeleteFileW(temporary.c_str());
            return false;
        }
        const WORD bom = 0xfeff;
        DWORD written = 0;
        bool ok = WriteFile(file, &bom, sizeof(bom), &written, nullptr) && written == sizeof(bom);
        CloseHandle(file);
        ok = ok && write_number(temporary, L"WidgetStudio", L"version", 1) &&
             write_number(temporary, L"WidgetStudio", L"count", static_cast<int>(spaces.size()));
        for (std::size_t i = 0; ok && i < spaces.size(); ++i) {
            const auto& s = spaces[i];
            const auto group = section(i);
            // Folder contents are discovered on load. Persist samples and external references only.
            std::vector<const Item*> links;
            for (const auto& item : s.items)
                if (!managed_item(s, item, path))
                    links.push_back(&item);
            ok = write_text(temporary, group, L"id", s.id) && write_text(temporary, group, L"name", s.name) &&
                 write_number(temporary, group, L"x", s.x) && write_number(temporary, group, L"y", s.y) &&
                 write_number(temporary, group, L"size", s.size) &&
                 write_text(temporary, group, L"closedShape", s.closed_shape.encode()) &&
                 write_text(temporary, group, L"openShape", s.open_shape.encode()) &&
                 write_text(temporary, group, L"closedTitle", s.closed_title.encode()) &&
                 write_text(temporary, group, L"openTitle", s.open_title.encode()) &&
                 write_number(temporary, group, L"expandedSize", s.expanded_size) &&
                 write_number(temporary, group, L"iconMode", static_cast<int>(s.icon_mode)) &&
                 write_number(temporary, group, L"waterRGB", s.custom_rgb) &&
                 write_number(temporary, group, L"tint", s.tint) &&
                 write_number(temporary, group, L"transparency", s.transparency) &&
                 write_number(temporary, group, L"blur", s.blur) &&
                 write_number(temporary, group, L"duration", s.duration) &&
                 write_number(temporary, group, L"ripple", s.ripple) &&
                 write_number(temporary, group, L"visible", s.visible) &&
                 write_number(temporary, group, L"items", static_cast<int>(links.size()));
            int placed = 0;
            if (!s.restore_path.empty())
                ok = ok && write_text(temporary, group, L"restorePath", s.restore_path.wstring());
            if (!s.storage_volume.empty())
                ok = ok && write_text(temporary, group, L"storageVolume", s.storage_volume.wstring());
            if (s.sort_by != SortBy::Manual)
                ok = ok && write_number(temporary, group, L"sortBy", static_cast<int>(s.sort_by)) &&
                     write_number(temporary, group, L"descending", s.descending);
            if (!s.desktop_folder.empty())
                ok = ok && write_text(temporary, group, L"desktopFolder", s.desktop_folder.wstring()) &&
                     write_number(temporary, group, L"originallyHidden", s.originally_hidden);
            for (size_t j = 0; ok && j < s.items.size(); ++j) {
                const auto& item = s.items[j];
                const auto& p = item.placement;
                if (p == Placement{})
                    continue;
                const auto key = group + L".placement." + std::to_wstring(placed++);
                ok = write_text(temporary, key, L"item", placement_id(s, item, path)) &&
                     write_number(temporary, key, L"x", p.x) && write_number(temporary, key, L"y", p.y) &&
                     write_number(temporary, key, L"slot", p.ordered ? static_cast<int>(j) : -1);
            }
            if (placed)
                ok = ok && write_number(temporary, group, L"placements", placed) &&
                     write_number(temporary, group, L"contourLayout", 1);
            for (std::size_t j = 0; ok && j < links.size(); ++j) {
                const auto item_group = group + L".item." + std::to_wstring(j);
                const auto& item = *links[j];
                ok = write_text(temporary, item_group, L"name", item.name) &&
                     write_text(temporary, item_group, L"path", item.path) &&
                     write_number(temporary, item_group, L"sample", item.sample);
            }
        }
        // Profile cache flush returns zero even on success; verify the file handle below.
        WritePrivateProfileStringW(nullptr, nullptr, nullptr, temporary.c_str());
        file = CreateFileW(temporary.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE)
            ok = false;
        else {
            LARGE_INTEGER bytes{};
            ok = FlushFileBuffers(file) && ok;
            ok = GetFileSizeEx(file, &bytes) && bytes.QuadPart <= max_config_bytes && ok;
            CloseHandle(file);
        }
        if (ok)
            ok = MoveFileExW(temporary.c_str(), path.c_str(),
                             MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != FALSE;
        if (!ok)
            DeleteFileW(temporary.c_str());
        return ok;
    } catch (const std::filesystem::filesystem_error&) {
        if (!temporary.empty())
            DeleteFileW(temporary.c_str());
        return false;
    }
}
bool add_file(Space& space, const std::wstring& input) {
    if (!target_valid(input))
        return false;
    std::error_code error;
    const auto path = std::filesystem::path(input).lexically_normal();
    if (!std::filesystem::exists(path, error) || error)
        return false;
    const auto normalized = path.wstring();
    for (const auto& item : space.items)
        if (!item.path.empty() && _wcsicmp(item.path.c_str(), normalized.c_str()) == 0)
            return false;
    const auto real_count = std::count_if(space.items.begin(), space.items.end(),
                                          [](const Item& item) { return item.sample < 0; });
    if (real_count >= max_items)
        return false;
    auto name = display_name(path);
    if (name.empty())
        name = normalized;
    if (!text_valid(name, 260))
        return false;
    std::erase_if(space.items, [](const Item& item) { return item.sample >= 0; });
    space.items.push_back({std::move(name), normalized, -1});
    return true;
}
bool open_item(const Item& item) {
    if (item.sample != -1 || !target_valid(item.path))
        return false;
    std::error_code error;
    if (!std::filesystem::exists(item.path, error) || error)
        return false;
    SHELLEXECUTEINFOW info{sizeof(info)};
    info.fMask = SEE_MASK_FLAG_NO_UI | SEE_MASK_ASYNCOK;
    info.lpVerb = L"open";
    info.lpFile = item.path.c_str();
    info.nShow = SW_SHOWNORMAL;
    return ShellExecuteExW(&info) != FALSE;
}
bool launch_peer(bool runtime) {
    if (const HWND window = FindWindowW(runtime ? runtime_class : studio_class, nullptr))
        return PostMessageW(window, runtime ? reload_message : raise_message, 0, 0) != FALSE;
    std::array<wchar_t, 32768> module{};
    const DWORD length = GetModuleFileNameW(nullptr, module.data(), static_cast<DWORD>(module.size()));
    if (!length || length >= module.size())
        return false;
    const auto path = std::filesystem::path(module.data()).parent_path() /
                      (runtime ? L"WidgetRuntime.exe" : L"WidgetStudio.exe");
    std::wstring command = L"\"" + path.wstring() + L"\"";
    STARTUPINFOW startup{sizeof(startup)};
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(path.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr,
                        path.parent_path().c_str(), &startup, &process))
        return false;
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return true;
}
} // namespace studio
