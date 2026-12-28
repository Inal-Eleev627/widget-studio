#include "monitor_shell.hpp"
#include <shlobj.h>
#include <exdisp.h>
#include <shlguid.h>
#include <shellscalingapi.h>
#include <wrl/client.h>
#include <algorithm>
#include <cwchar>
#include <map>
#include <memory>
#include <set>

namespace studio::monitors {
namespace {
using Microsoft::WRL::ComPtr;
struct Apartment {
    HRESULT result = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    ~Apartment() { if (SUCCEEDED(result)) CoUninitialize(); }
};
struct PhysicalPixels {
    DPI_AWARENESS_CONTEXT previous = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    ~PhysicalPixels() { if (previous) SetThreadDpiAwarenessContext(previous); }
};
struct FreePidl { void operator()(ITEMIDLIST* value) const { CoTaskMemFree(value); } };
using Pidl = std::unique_ptr<ITEMIDLIST, FreePidl>;
struct Row { Entry entry; Pidl child; POINT offset{}; };
struct Desktop {
    ComPtr<IFolderView2> folder;
    ComPtr<IShellFolder> shell;
    HWND window{};
    bool open() {
        ComPtr<IShellWindows> windows;
        ComPtr<IDispatch> dispatch;
        ComPtr<IServiceProvider> provider;
        ComPtr<IShellBrowser> browser;
        ComPtr<IShellView> view;
        VARIANT location{}, empty{};
        location.vt = VT_I4;
        location.lVal = CSIDL_DESKTOP;
        long handle = 0;
        return SUCCEEDED(CoCreateInstance(CLSID_ShellWindows, nullptr, CLSCTX_LOCAL_SERVER, IID_PPV_ARGS(&windows))) &&
               windows->FindWindowSW(&location, &empty, SWC_DESKTOP, &handle, SWFO_NEEDDISPATCH, &dispatch) == S_OK &&
               dispatch && SUCCEEDED(dispatch.As(&provider)) &&
               SUCCEEDED(provider->QueryService(SID_STopLevelBrowser, IID_PPV_ARGS(&browser))) &&
               SUCCEEDED(browser->QueryActiveShellView(&view)) && view &&
               SUCCEEDED(view.As(&folder)) && SUCCEEDED(view->GetWindow(&window)) && window &&
               SUCCEEDED(folder->GetFolder(IID_PPV_ARGS(&shell)));
    }
};
std::wstring display_name(IShellItem* item, SIGDN kind) {
    PWSTR raw = nullptr;
    if (FAILED(item->GetDisplayName(kind, &raw))) return {};
    std::wstring result = raw ? raw : L"";
    CoTaskMemFree(raw);
    return result;
}
std::wstring identity(IShellItem* item, const std::wstring& path) {
    if (path.empty()) {
        const auto parsing = display_name(item, SIGDN_DESKTOPABSOLUTEPARSING);
        return parsing.empty() ? std::wstring{} : L"shell:" + parsing;
    }
    // Open the desktop entry itself, including shortcuts and reparse points.
    // The target of a link is not its identity. Sharing permits ordinary rename.
    const HANDLE file = CreateFileW(path.c_str(), FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
        FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (file == INVALID_HANDLE_VALUE) return {};
    FILE_ID_INFO info{};
    const bool found = GetFileInformationByHandleEx(file, FileIdInfo, &info, sizeof(info)) != FALSE;
    CloseHandle(file);
    if (!found) return {};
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
bool read(Desktop& desktop, std::vector<Row>& rows, bool& automatic) {
    const HRESULT arranged = desktop.folder->GetAutoArrange();
    if (arranged != S_OK && arranged != S_FALSE) return false;
    automatic = arranged == S_OK;
    POINT spacing{};
    FOLDERVIEWMODE mode{};
    int image = 0, count = 0;
    if (FAILED(desktop.folder->GetSpacing(&spacing)) || spacing.x <= 0 || spacing.y <= 0 ||
        FAILED(desktop.folder->GetViewModeAndIconSize(&mode, &image)) || image <= 0 ||
        FAILED(desktop.folder->ItemCount(SVGIO_ALLVIEW, &count)) || count < 0) return false;
    image = MulDiv(image, static_cast<int>(GetDpiForWindow(desktop.window)), 96);
    if (image <= 0) return false;
    std::set<std::wstring> identities;
    for (int index = 0; index < count; ++index) {
        PITEMID_CHILD raw = nullptr;
        if (FAILED(desktop.folder->Item(index, &raw)) || !raw) return false;
        Row row;
        row.child.reset(reinterpret_cast<ITEMIDLIST*>(raw));
        ComPtr<IShellItem> item;
        POINT point{};
        if (FAILED(SHCreateShellItem(nullptr, desktop.shell.Get(), raw, &item)) ||
            FAILED(desktop.folder->GetItemPosition(raw, &point)) ||
            !ClientToScreen(desktop.window, &point)) return false;
        row.entry.path = display_name(item.Get(), SIGDN_FILESYSPATH);
        row.entry.name = display_name(item.Get(), SIGDN_NORMALDISPLAY);
        row.entry.id = identity(item.Get(), row.entry.path);
        // Ambiguous hard links or unavailable file identities cannot be restored safely.
        if (row.entry.id.empty() || !identities.insert(row.entry.id).second) return false;
        // GetItemPosition is the image origin. Spacing includes the label and whitespace.
        row.offset = {image / 2, spacing.y / 2};
        row.entry.point = {point.x + row.offset.x, point.y + row.offset.y};
        row.entry.size = {std::max(spacing.x, static_cast<LONG>(image)), std::max(spacing.y, static_cast<LONG>(image))};
        row.entry.widget = false;
        rows.push_back(std::move(row));
    }
    int finalCount = 0;
    return SUCCEEDED(desktop.folder->ItemCount(SVGIO_ALLVIEW, &finalCount)) && finalCount == count;
}
RECT footprint(const Entry& entry) {
    return {entry.point.x - entry.size.cx / 2, entry.point.y - entry.size.cy / 2,
            entry.point.x + (entry.size.cx + 1) / 2, entry.point.y + (entry.size.cy + 1) / 2};
}
bool overlaps(const RECT& left, const RECT& right) {
    return left.left < right.right && right.left < left.right &&
           left.top < right.bottom && right.top < left.bottom;
}
struct DisplayPath { std::wstring source, id, name; };
std::vector<DisplayPath> display_paths() {
    for (int attempt = 0; attempt < 3; ++attempt) {
        UINT32 pathCount = 0, modeCount = 0;
        if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &pathCount, &modeCount) != ERROR_SUCCESS) return {};
        std::vector<DISPLAYCONFIG_PATH_INFO> paths(pathCount);
        std::vector<DISPLAYCONFIG_MODE_INFO> modes(modeCount);
        const LONG status = QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &pathCount, paths.data(), &modeCount, modes.data(), nullptr);
        if (status == ERROR_INSUFFICIENT_BUFFER) continue;
        if (status != ERROR_SUCCESS) return {};
        std::vector<DisplayPath> result;
        for (UINT32 index = 0; index < pathCount; ++index) {
            const auto& path = paths[index];
            DISPLAYCONFIG_SOURCE_DEVICE_NAME source{};
            source.header = {DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME, sizeof(source), path.sourceInfo.adapterId, path.sourceInfo.id};
            DISPLAYCONFIG_TARGET_DEVICE_NAME target{};
            target.header = {DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME, sizeof(target), path.targetInfo.adapterId, path.targetInfo.id};
            if (DisplayConfigGetDeviceInfo(&source.header) == ERROR_SUCCESS &&
                DisplayConfigGetDeviceInfo(&target.header) == ERROR_SUCCESS && target.monitorDevicePath[0])
                result.push_back({source.viewGdiDeviceName, target.monitorDevicePath, target.monitorFriendlyDeviceName});
        }
        return result;
    }
    return {};
}
struct Enumeration { const std::vector<DisplayPath>& paths; std::vector<Screen> result; };
BOOL CALLBACK enumerate(HMONITOR monitor, HDC, LPRECT, LPARAM data) {
    auto& enumeration = *reinterpret_cast<Enumeration*>(data);
    MONITORINFOEXW info{};
    info.cbSize = sizeof(info);
    if (!GetMonitorInfoW(monitor, &info)) return TRUE;
    std::vector<DisplayPath> matching;
    for (const auto& path : enumeration.paths)
        if (!_wcsicmp(path.source.c_str(), info.szDevice)) matching.push_back(path);
    // Never use a volatile DISPLAY ordinal as a physical identity.
    if (matching.empty()) return TRUE;
    std::sort(matching.begin(), matching.end(), [](const auto& a, const auto& b) { return a.id < b.id; });
    Screen screen{};
    for (const auto& path : matching) {
        if (!screen.id.empty()) { screen.id += L"|"; screen.name += L" / "; }
        screen.id += path.id;
        screen.name += path.name.empty() ? path.id : path.name;
    }
    const std::wstring prefix = L"\\\\.\\DISPLAY";
    const std::wstring device = info.szDevice;
    screen.number = device.starts_with(prefix) ? static_cast<int>(std::wcstol(device.c_str() + prefix.size(), nullptr, 10)) : 0;
    screen.primary = (info.dwFlags & MONITORINFOF_PRIMARY) != 0;
    screen.work = info.rcWork;
    screen.bounds = info.rcMonitor;
    // GetDpiForMonitor depends on process awareness. A hidden PMv2 window
    // reports the actual effective DPI even for an unaware test host.
    const HWND probe = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"STATIC", L"",
        WS_POPUP, info.rcWork.left, info.rcWork.top, 1, 1, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!probe) return TRUE;
    screen.dpi = GetDpiForWindow(probe);
    DestroyWindow(probe);
    if (!screen.dpi) return TRUE;
    enumeration.result.push_back(std::move(screen));
    return TRUE;
}
} // namespace
std::vector<Screen> screens() {
    PhysicalPixels physical;
    const auto paths = display_paths();
    Enumeration enumeration{paths, {}};
    if (!EnumDisplayMonitors(nullptr, nullptr, enumerate, reinterpret_cast<LPARAM>(&enumeration))) return {};
    if (enumeration.result.size() != static_cast<size_t>(GetSystemMetrics(SM_CMONITORS))) return {};
    std::sort(enumeration.result.begin(), enumeration.result.end(), [](const auto& a, const auto& b) { return a.number < b.number; });
    return enumeration.result;
}
bool capture(std::vector<Entry>& icons, bool& autoArrange) {
    Apartment apartment;
    PhysicalPixels physical;
    Desktop desktop;
    std::vector<Row> rows;
    bool automatic = false;
    if (!desktop.open() || !read(desktop, rows, automatic)) return false;
    std::vector<Entry> result;
    for (auto& row : rows) result.push_back(std::move(row.entry));
    icons = std::move(result);
    autoArrange = automatic;
    return true;
}
std::vector<std::wstring> restore(const std::vector<Entry>& targets) {
    if (targets.empty()) return {};
    Apartment apartment;
    PhysicalPixels physical;
    Desktop desktop;
    std::vector<Row> rows;
    bool automatic = true;
    if (!desktop.open() || !read(desktop, rows, automatic) || automatic) return {};
    std::map<std::wstring, Entry> requested;
    for (const auto& target : targets)
        if (target.widget || target.id.empty() || !requested.emplace(target.id, target).second) return {};
    std::vector<PCUITEMID_CHILD> children;
    std::vector<POINT> positions;
    std::vector<Entry> destinations;
    const auto connected = screens();
    for (const auto& row : rows) {
        const auto found = requested.find(row.entry.id);
        if (found == requested.end()) continue;
        Entry destination = row.entry;
        destination.point = found->second.point;
        // Screen bounds also bound arithmetic before constructing a footprint.
        const auto screen = std::find_if(connected.begin(), connected.end(), [&](const auto& item) {
            const auto x = static_cast<long long>(destination.point.x), y = static_cast<long long>(destination.point.y);
            return x - destination.size.cx / 2 >= item.work.left && x + (destination.size.cx + 1LL) / 2 <= item.work.right &&
                   y - destination.size.cy / 2 >= item.work.top && y + (destination.size.cy + 1LL) / 2 <= item.work.bottom;
        });
        if (screen == connected.end()) return {};
        destinations.push_back(destination);
        children.push_back(row.child.get());
        POINT point{destination.point.x - row.offset.x, destination.point.y - row.offset.y};
        if (!ScreenToClient(desktop.window, &point)) return {};
        positions.push_back(point);
    }
    if (children.empty()) return {};
    for (size_t index = 0; index < destinations.size(); ++index) {
        const auto box = footprint(destinations[index]);
        for (size_t other = 0; other < index; ++other)
            if (overlaps(box, footprint(destinations[other]))) return {};
        for (const auto& row : rows)
            if (!requested.contains(row.entry.id) && overlaps(box, footprint(row.entry))) return {};
    }
    // Preserve auto-arrange, snap-to-grid, selection, and every unrelated icon.
    // Snap-to-grid may reject exact coordinates: read-back then reports only confirmed positions.
    if (desktop.folder->GetAutoArrange() != S_FALSE ||
        FAILED(desktop.folder->SelectAndPositionItems(static_cast<UINT>(children.size()), children.data(), positions.data(), SVSI_POSITIONITEM))) return {};
    std::vector<Row> verified;
    if (!read(desktop, verified, automatic) || automatic) return {};
    std::vector<std::wstring> result;
    for (const auto& destination : destinations)
        for (const auto& row : verified)
            if (row.entry.id == destination.id && row.entry.point.x == destination.point.x &&
                row.entry.point.y == destination.point.y) result.push_back(destination.id);
    return result;
}
bool reveal() {
    Apartment apartment;
    Desktop desktop;
    ComPtr<IShellView> view;
    return desktop.open() && SUCCEEDED(desktop.folder.As(&view)) && SUCCEEDED(view->Refresh());
}
bool conceal(const std::vector<Entry>& icons) {
    if (icons.empty()) return true;
    Apartment apartment;
    PhysicalPixels physical;
    Desktop desktop;
    std::vector<Row> rows;
    bool automatic = false;
    ComPtr<IShellFolderView> visual;
    ComPtr<IShellView> view;
    if (!desktop.open() || !read(desktop, rows, automatic) ||
        FAILED(desktop.folder.As(&visual)) || FAILED(desktop.folder.As(&view))) return false;
    std::set<std::wstring> wanted;
    for (const auto& icon : icons)
        if (icon.widget || icon.path.empty() || icon.id.empty() || !wanted.insert(icon.id).second) return false;
    // Validate the entire request before the first visual omission.
    for (const auto& id : wanted) {
        const auto found = std::find_if(rows.begin(), rows.end(), [&](const auto& row) {
            return row.entry.id == id && !row.entry.path.empty();
        });
        if (found == rows.end()) return false;
    }
    for (const auto& row : rows) {
        if (!wanted.contains(row.entry.id)) continue;
        UINT removed = 0;
        // A null PIDL can clear the entire view on older Shell implementations.
        if (!row.child || FAILED(visual->RemoveObject(row.child.get(), &removed))) {
            view->Refresh();
            return false;
        }
    }
    std::vector<Row> after;
    if (!read(desktop, after, automatic) || std::any_of(after.begin(), after.end(), [&](const auto& row) {
            return wanted.contains(row.entry.id);
        })) {
        view->Refresh();
        return false;
    }
    return true;
}
} // namespace studio::monitors
