#include "desktop_folder.hpp"
#include "desktop_grid.hpp"
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <exdisp.h>
#include <shlguid.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include "profile.hpp"
#include "folder_index.hpp"
#include <map>
#include <unordered_set>
#include <memory>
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
DesktopGrid desktop_grid(RECT work, UINT dpi) {
    // Explorer gives the top left of the icon image, not the selection rectangle.
    auto folder = desktop_view();
    Microsoft::WRL::ComPtr<IShellView> view;
    HWND window{};
    POINT step{};
    const bool live = folder && SUCCEEDED(folder.As(&view)) && SUCCEEDED(view->GetWindow(&window)) &&
                      window && SUCCEEDED(folder->GetSpacing(&step)) && step.x > 0 && step.y > 0;
    if (!live)
        step = {GetSystemMetricsForDpi(SM_CXICONSPACING, dpi), GetSystemMetricsForDpi(SM_CYICONSPACING, dpi)};
    FOLDERVIEWMODE mode{};
    int size = 0;
    if (!folder || FAILED(folder->GetViewModeAndIconSize(&mode, &size)) || size <= 0)
        size = 48;
    const int pixels = MulDiv(size, live ? GetDpiForWindow(window) : dpi, 96);
    DesktopGrid grid{{work.left + step.x / 2, work.top + 2 + pixels}, step};
    int count = 0;
    if (!live || FAILED(folder->ItemCount(SVGIO_ALLVIEW, &count)))
        return grid;
    // A few samples reject isolated manually positioned icons. Never scan an entire large desktop.
    std::array<POINT, 5> samples{};
    int used = 0, best = 0;
    for (int i = 0; i < std::min(count, 32) && used < static_cast<int>(samples.size()); ++i) {
        PITEMID_CHILD item = nullptr;
        if (FAILED(folder->Item(i, &item)) || !item)
            continue;
        POINT p{};
        const auto hr = folder->GetItemPosition(item, &p);
        CoTaskMemFree(item);
        if (FAILED(hr) || !ClientToScreen(window, &p) || !PtInRect(&work, p))
            continue;
        int votes = 1;
        for (int j = 0; j < used; ++j)
            if ((p.x - samples[j].x) % step.x == 0 && (p.y - samples[j].y) % step.y == 0)
                ++votes;
        samples[used++] = p;
        if (votes > best) {
            grid.origin = {p.x + pixels / 2, p.y + pixels};
            best = votes;
        }
        if (best >= 3)
            break;
    }
    return grid;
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
constexpr std::array style_names{L"drop", L"nebula", L"nova", L"eclipse"};
NebulaPreset read_nebula_preset(const std::wstring& id) {
    const auto found = std::find(nebula_preset_ids.begin(), nebula_preset_ids.end(), id);
    return found == nebula_preset_ids.end()
               ? NebulaPreset::Classic
               : static_cast<NebulaPreset>(found - nebula_preset_ids.begin());
}
bool valid(const Spaces& spaces) {
    if (!std::in_range<int>(spaces.size()))
        return false;
    std::unordered_set<std::wstring_view> ids;
    for (const auto& space : spaces) {
        if (!valid_id(space.id) || !ids.insert(space.id).second)
            return false;
        if (space.icon_mode < IconMode::Desktop || space.icon_mode > IconMode::Adaptive)
            return false;
        if (space.style < SpaceStyle::Drop || space.style > SpaceStyle::Eclipse)
            return false;
        if (space.closed_nebula < NebulaPreset::Classic || space.closed_nebula > NebulaPreset::Crab ||
            space.open_nebula < NebulaPreset::Classic || space.open_nebula > NebulaPreset::Crab)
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
            !std::in_range<int>(space.items.size()) || space.size < 1 || space.expanded_size < 1 ||
            space.tint < 0 || space.tint > 4 || space.transparency < 0 || space.transparency > 100 ||
            space.blur < 0 || space.blur > 36 || space.duration < 300 || space.duration > 1600)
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
std::filesystem::path space_folder(const SpaceSettings& space, const std::filesystem::path& config) {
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
namespace {
using Names = std::unordered_map<std::wstring_view, std::wstring_view>;
bool in_folder(const Item& item, const std::filesystem::path& folder) {
    if (item.path.empty())
        return false;
    const auto parent = item.path.find_last_of(L"\\/");
    return parent == folder.native().size() && !_wcsnicmp(item.path.c_str(), folder.c_str(), parent);
}

// Keep Shell naming for shortcuts, folders, special files and registered extension policies.
// Within one enumeration ordinary files with the same extension share the same hide/show rule.
class DisplayNames {
    std::unordered_map<std::wstring, bool> hide_extension;

  public:
    std::wstring resolve(const std::filesystem::path& path, DWORD attributes, const Names& cache) {
        if (const auto found = cache.find(path.native()); found != cache.end())
            return std::wstring(found->second);
        const auto ext = path.extension().wstring();
        if ((attributes &
             (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_SYSTEM | FILE_ATTRIBUTE_REPARSE_POINT)) ||
            ext.empty() || !_wcsicmp(ext.c_str(), L".lnk") || !_wcsicmp(ext.c_str(), L".url"))
            return display_name(path);
        if (const auto rule = hide_extension.find(ext); rule != hide_extension.end())
            return (rule->second ? path.stem() : path.filename()).wstring();
        auto name = display_name(path);
        if (name == path.filename().native() || name == path.stem().native())
            hide_extension.emplace(ext, name == path.stem().native());
        return name;
    }
};
bool scan(const std::filesystem::path& folder, FolderIndex& files) {
    WIN32_FIND_DATAW entry{};
    const auto search = FindFirstFileExW((folder / L"*").c_str(), FindExInfoBasic, &entry,
                                         FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
    if (search == INVALID_HANDLE_VALUE) {
        const auto error = GetLastError();
        return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND;
    }
    const std::unique_ptr<void, decltype(&FindClose)> guard(search, FindClose);
    do {
        const std::wstring_view name(entry.cFileName);
        if (name == L"." || name == L".." || (entry.dwFileAttributes & FILE_ATTRIBUTE_HIDDEN))
            continue;
        const auto size = (uint64_t(entry.nFileSizeHigh) << 32) | entry.nFileSizeLow;
        const auto modified =
            (uint64_t(entry.ftLastWriteTime.dwHighDateTime) << 32) | entry.ftLastWriteTime.dwLowDateTime;
        files.emplace((folder / entry.cFileName).wstring(),
                      FileStats{entry.dwFileAttributes, size, modified});
    } while (FindNextFileW(search, &entry));
    return GetLastError() == ERROR_NO_MORE_FILES;
}
bool refresh(Space& space, const std::filesystem::path& config, const Names& cache) {
    const auto folder = space_folder(space, config);
    FolderIndex files;
    if (folder.empty() || !scan(folder, files))
        return false;
    const auto remove = [&](const Item& item) {
        return item.sample >= 0 ? !files.empty() : in_folder(item, folder) && !files.contains(item.path);
    };
    bool stale = false;
    for (const auto& item : space.items) {
        const auto existing = files.find(item.path);
        if (existing != files.end())
            existing->second.known = true;
        else if (remove(item))
            stale = true;
    }
    std::vector<const FolderIndex::value_type*> added;
    for (const auto& entry : files)
        if (!entry.second.known)
            added.push_back(&entry);
    const bool changed = stale || !added.empty();
    if (!changed && space.sort_by == SortBy::Manual)
        return false;
    if (stale)
        std::erase_if(space.items, remove);
    std::sort(added.begin(), added.end(), [](auto a, auto b) { return a->first < b->first; });
    space.items.reserve(space.items.size() + added.size());
    DisplayNames names;
    for (const auto* entry : added)
        space.items.push_back(
            {names.resolve(entry->first, entry->second.attributes, cache), entry->first, -1});
    const bool reordered = sort_indexed(space, space.sort_by, space.descending, files);
    return changed || reordered;
}
} // namespace
bool refresh_folder(Space& space, const std::filesystem::path& config) { return refresh(space, config, {}); }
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
namespace {
std::wstring placement_id(const std::filesystem::path& folder, const Item& item) {
    if (item.sample >= 0)
        return L"demo:" + std::to_wstring(item.sample);
    if (in_folder(item, folder))
        return L"file:" + std::filesystem::path(item.path).filename().wstring();
    return L"link:" + item.path;
}
struct IgnoreCase {
    bool operator()(const std::wstring& left, const std::wstring& right) const {
        return _wcsicmp(left.c_str(), right.c_str()) < 0;
    }
};
class ItemIndex {
    std::map<std::wstring, size_t, IgnoreCase> slots;
    std::vector<decltype(slots)::iterator> keys;
    Space& space;
    std::filesystem::path folder;

  public:
    ItemIndex(Space& s, std::filesystem::path base) : space(s), folder(std::move(base)) {
        keys.reserve(s.items.size());
        for (const auto& item : s.items)
            keys.push_back(slots.emplace(placement_id(folder, item), keys.size()).first);
    }
    void apply(const std::wstring& id, Placement placement, size_t slot) {
        const auto found = slots.find(id);
        if (found == slots.end())
            return;
        const auto index = found->second;
        space.items[index].placement = placement;
        if (placement.ordered && slot < space.items.size() && slot != index) {
            std::swap(space.items[index], space.items[slot]);
            std::swap(keys[index], keys[slot]);
            keys[index]->second = index;
            keys[slot]->second = slot;
        }
    }
};
bool restore_layout(Space& s, const std::filesystem::path& path, const Profile& profile,
                    const std::wstring& group) {
    int count = 0;
    if (profile.read(group, L"placements").empty())
        return true;
    if (!profile.number(group, L"placements", count) || !profile.plausible(count))
        return false;
    // Older builds stored positions relative to the shape's inscribed circle.
    const float inset = s.open_shape.custom() && profile.read(group, L"contourLayout") != L"1"
                            ? *std::min_element(s.open_shape.radii.begin(), s.open_shape.radii.end())
                            : 1.f;
    ItemIndex index(s, space_folder(s, path));
    for (int i = 0; i < count; ++i) {
        const auto key = group + L".placement." + std::to_wstring(i);
        int x = -1, y = -1, slot = -1;
        Placement p;
        if (profile.number(key, L"x", x) && profile.number(key, L"y", y) && x >= 0 && x <= 800 && y >= 0 &&
            y <= 800) {
            p.x = static_cast<int>(std::lround(400 + (x - 400) * inset));
            p.y = static_cast<int>(std::lround(400 + (y - 400) * inset));
        }
        p.ordered =
            profile.number(key, L"slot", slot) && slot >= 0 && static_cast<size_t>(slot) < s.items.size();
        const auto id = profile.read(key, L"item");
        if (id.empty())
            return false;
        index.apply(id, p, static_cast<size_t>(slot));
    }
    return true;
}
} // namespace
void merge_layout(Space& current, const Space& edited) {
    // Match absolute paths here, even if a concurrent operation changed the storage location.
    ItemIndex index(current, {});
    for (size_t i = 0; i < edited.items.size(); ++i) {
        const auto& item = edited.items[i];
        if (item.placement != Placement{})
            index.apply(placement_id({}, item), item.placement, i);
    }
}
void LoadOptions::remember(const Space& space) {
    for (const auto& item : space.items)
        if (!item.path.empty())
            names.emplace(item.path, item.name);
}
Spaces load_spaces(const std::filesystem::path& input, bool* loaded, const LoadOptions& options) {
    if (loaded)
        *loaded = false;
    try {
        if (input.empty())
            return defaults();
        const auto path = std::filesystem::absolute(input);
        Profile profile;
        if (!profile.load(path))
            return defaults();
        int version = 0, count = 0;
        if (!profile.number(L"WidgetStudio", L"version", version) || version != 1 ||
            !profile.number(L"WidgetStudio", L"count", count) || !profile.plausible(count))
            return defaults();
        Spaces spaces;
        const auto& names = options.names;
        DisplayNames references;
        for (int i = 0; i < count; ++i) {
            Space space;
            const auto group = section(static_cast<std::size_t>(i));
            int icons = 0;
            if (profile.number(group, L"iconMode", icons) && icons >= 0 &&
                icons <= static_cast<int>(IconMode::Adaptive))
                space.icon_mode = static_cast<IconMode>(icons);
            space.name = profile.read(group, L"name");
            space.desktop_folder = profile.read(group, L"desktopFolder");
            space.restore_path = profile.read(group, L"restorePath");
            space.storage_volume = profile.read(group, L"storageVolume");
            int sort = 0;
            if (profile.number(group, L"sortBy", sort) && sort >= 0 &&
                sort <= static_cast<int>(SortBy::Modified))
                space.sort_by = static_cast<SortBy>(sort);
            space.descending = profile.read(group, L"descending") == L"1";
            space.originally_hidden = profile.read(group, L"originallyHidden") == L"1";
            profile.number(group, L"waterRGB", space.custom_rgb);
            if (!profile.number(group, L"expandedSize", space.expanded_size)) {
                int previous = 144;
                profile.number(group, L"size", previous);
                space.expanded_size = MulDiv(previous, 95, 35);
            }
            space.closed_shape = Shape::decode(profile.read(group, L"closedShape"));
            space.open_shape = Shape::decode(profile.read(group, L"openShape"));
            space.closed_nebula = read_nebula_preset(profile.read(group, L"closedNebula"));
            space.open_nebula = read_nebula_preset(profile.read(group, L"openNebula"));
            space.closed_title =
                TitleStyle::decode(profile.read(group, L"closedTitle"), TitleStyle::closed());
            space.open_title = TitleStyle::decode(profile.read(group, L"openTitle"), TitleStyle{});
            space.title_below = profile.read(group, L"titleBelow") == L"1";
            space.snap_to_grid = profile.read(group, L"snapToGrid") == L"1";
            space.position_locked = profile.read(group, L"positionLocked") == L"1";
            space.open_on_click = profile.read(group, L"openOnClick") == L"1";
            const auto style = profile.read(group, L"style");
            if (style.empty())
                space.style = profile.read(group, L"nebula") == L"1" ? SpaceStyle::Nebula : SpaceStyle::Drop;
            else {
                const auto found = std::find(style_names.begin(), style_names.end(), style);
                if (found == style_names.end())
                    return defaults();
                space.style = static_cast<SpaceStyle>(found - style_names.begin());
            }
            space.id = profile.read(group, L"id");
            if (space.id.empty())
                space.id = L"legacy-" + std::to_wstring(i);
            int items = 0, ripple = 0, visible = 0;
            if (!profile.number(group, L"x", space.x) || !profile.number(group, L"y", space.y) ||
                !profile.number(group, L"size", space.size) || !profile.number(group, L"tint", space.tint) ||
                !profile.number(group, L"transparency", space.transparency) ||
                !profile.number(group, L"blur", space.blur) ||
                !profile.number(group, L"duration", space.duration) ||
                !profile.number(group, L"ripple", ripple) || !profile.number(group, L"visible", visible) ||
                !profile.number(group, L"items", items) || !profile.plausible(items) || ripple < 0 ||
                ripple > 1 || visible < 0 || visible > 1)
                return defaults();
            space.ripple = ripple != 0;
            space.visible = visible != 0;
            for (int j = 0; j < items; ++j) {
                const auto item_group = group + L".item." + std::to_wstring(j);
                Item item{profile.read(item_group, L"name"), profile.read(item_group, L"path"), -1};
                if (!profile.number(item_group, L"sample", item.sample))
                    return defaults();
                if ((!options.visible_only || space.visible) && item.sample < 0 && target_valid(item.path)) {
                    if (const auto cached = names.find(item.path); cached != names.end())
                        item.name = cached->second;
                    else
                        item.name =
                            references.resolve(item.path, GetFileAttributesW(item.path.c_str()), names);
                }
                space.items.push_back(std::move(item));
            }
            spaces.push_back(std::move(space));
        }
        if (!valid(spaces))
            return defaults();
        for (size_t i = 0; i < spaces.size(); ++i) {
            if (options.visible_only && !spaces[i].visible) {
                spaces[i].items = {};
                continue;
            }
            refresh(spaces[i], path, names);
            if (spaces[i].sort_by == SortBy::Manual && !restore_layout(spaces[i], path, profile, section(i)))
                return defaults();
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
    try {
        const auto path = std::filesystem::absolute(input);
        ProfileWriter out;
        out.section(L"WidgetStudio");
        out.number(L"version", 1);
        out.number(L"count", static_cast<int>(spaces.size()));
        for (size_t i = 0; i < spaces.size(); ++i) {
            const auto& s = spaces[i];
            const auto group = section(i);
            const auto folder = space_folder(s, path);
            // Managed contents are rediscovered on load. Save only references and manual placements.
            std::vector<const Item*> links;
            std::vector<size_t> placed;
            for (size_t j = 0; j < s.items.size(); ++j) {
                const auto& item = s.items[j];
                if (!in_folder(item, folder))
                    links.push_back(&item);
                if (item.placement != Placement{})
                    placed.push_back(j);
            }
            out.section(group);
            out.text(L"id", s.id);
            out.text(L"name", s.name);
            out.number(L"x", s.x);
            out.number(L"y", s.y);
            out.number(L"size", s.size);
            out.text(L"closedShape", s.closed_shape.encode());
            out.text(L"openShape", s.open_shape.encode());
            out.text(L"closedNebula", nebula_preset_ids[static_cast<std::size_t>(s.closed_nebula)]);
            out.text(L"openNebula", nebula_preset_ids[static_cast<std::size_t>(s.open_nebula)]);
            out.text(L"closedTitle", s.closed_title.encode());
            out.text(L"openTitle", s.open_title.encode());
            out.number(L"titleBelow", s.title_below);
            out.number(L"snapToGrid", s.snap_to_grid);
            out.number(L"positionLocked", s.position_locked);
            out.number(L"openOnClick", s.open_on_click);
            out.number(L"expandedSize", s.expanded_size);
            out.number(L"iconMode", static_cast<int>(s.icon_mode));
            out.number(L"waterRGB", s.custom_rgb);
            out.number(L"tint", s.tint);
            out.number(L"transparency", s.transparency);
            out.number(L"blur", s.blur);
            out.number(L"duration", s.duration);
            out.text(L"style", style_names[static_cast<std::size_t>(s.style)]);
            out.number(L"nebula", s.cosmic());
            out.number(L"ripple", s.ripple);
            out.number(L"visible", s.visible);
            out.number(L"items", static_cast<int>(links.size()));
            if (!s.restore_path.empty())
                out.text(L"restorePath", s.restore_path.wstring());
            if (!s.storage_volume.empty())
                out.text(L"storageVolume", s.storage_volume.wstring());
            if (s.sort_by != SortBy::Manual) {
                out.number(L"sortBy", static_cast<int>(s.sort_by));
                out.number(L"descending", s.descending);
            }
            if (!s.desktop_folder.empty()) {
                out.text(L"desktopFolder", s.desktop_folder.wstring());
                out.number(L"originallyHidden", s.originally_hidden);
            }
            if (!placed.empty()) {
                out.number(L"placements", static_cast<int>(placed.size()));
                out.number(L"contourLayout", 1);
            }
            for (size_t j = 0; j < placed.size(); ++j) {
                const auto& item = s.items[placed[j]];
                const auto& p = item.placement;
                out.section(group + L".placement." + std::to_wstring(j));
                out.text(L"item", placement_id(folder, item));
                out.number(L"x", p.x);
                out.number(L"y", p.y);
                out.number(L"slot", p.ordered ? static_cast<int>(placed[j]) : -1);
            }
            for (size_t j = 0; j < links.size(); ++j) {
                const auto& item = *links[j];
                out.section(group + L".item." + std::to_wstring(j));
                out.text(L"name", item.name);
                out.text(L"path", item.path);
                out.number(L"sample", item.sample);
            }
        }
        return out.save(path);
    } catch (const std::filesystem::filesystem_error&) {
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
