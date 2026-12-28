#include "core/spaces.hpp"
#include "core/desktop_folder.hpp"
#include "platform/app_icon.hpp"
#include "platform/frame_pacer.hpp"
#include "core/shell_ops.hpp"
#include "core/folder_drop.hpp"
#include "selection.hpp"
#include "monitor_session.hpp"
#include "file_tooltip.hpp"
#include "core/diameters.hpp"
#include <commctrl.h>
#include <utility>
#include "graphics/drop_renderer.hpp"
#include "graphics/layout.hpp"
#include "widgets/drop/motion.hpp"
#include "widgets/nebula/flow.hpp"
#include <windows.h>
#include <windowsx.h>
#include <dbt.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <shellscalingapi.h>
#include <objidl.h>
#include <psapi.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <functional>
#include <memory>
#include <sstream>
#include <string>
#include <vector>
#include <unordered_set>

namespace {
using Clock = std::chrono::steady_clock;
constexpr UINT_PTR animation_timer = 1, leave_timer = 2, desktop_settle_timer = 5;
constexpr UINT tray_message = WM_APP + 20, desktop_moved = WM_APP + 21;
constexpr wchar_t widget_class[] = L"WidgetStudio.Runtime.Drop";
constexpr wchar_t test_control_class[] = L"WidgetStudio.Runtime.TestControl";
constexpr UINT menu_studio = 1, menu_exit = 2, menu_paste = 3, menu_folder = 4, menu_link = 5,
               menu_refresh = 6, menu_new = 7, menu_restore = 8, menu_migrate = 9, menu_order = 10,
               menu_ascending = 15, menu_descending = 16, menu_grid = 17,
               menu_lock_position = 18, menu_open_on_click = 19;
bool needs_nebula_flow(const studio::SpaceSettings& space, double progress, bool visible) {
    return space.visible && visible && studio::nebula::enabled(space, progress);
}
struct App;
struct Widget;
LRESULT CALLBACK control_proc(HWND, UINT, WPARAM, LPARAM);
LRESULT CALLBACK widget_proc(HWND, UINT, WPARAM, LPARAM);

// Only the desktop host owns these windows. Explorer handles Win+D naturally.
HWND desktop_host() {
    struct Search {
        HWND host = nullptr;
    } search;
    EnumWindows(
        [](HWND window, LPARAM parameter) -> BOOL {
            if (FindWindowExW(window, nullptr, L"SHELLDLL_DefView", nullptr)) {
                reinterpret_cast<Search*>(parameter)->host = window;
                return FALSE;
            }
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&search));
    return search.host;
}

// Preserve the monitor-local offset while Windows changes the virtual screen.
// The profile continues to store the original absolute screen coordinates.
struct DisplayAnchor {
    MONITORINFOEXW initial{sizeof(MONITORINFOEXW)};

    void capture(POINT center) {
        initial = {sizeof(MONITORINFOEXW)};
        GetMonitorInfoW(MonitorFromPoint(center, MONITOR_DEFAULTTONEAREST), &initial);
    }
    HMONITOR current() const {
        if (initial.dwFlags & MONITORINFOF_PRIMARY)
            return MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY);
        struct Search {
            const wchar_t* name;
            HMONITOR found = nullptr;
        } search{initial.szDevice};
        EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR handle, HDC, LPRECT, LPARAM data) -> BOOL {
            auto& target = *reinterpret_cast<Search*>(data);
            MONITORINFOEXW info{sizeof(info)};
            if (GetMonitorInfoW(handle, &info) && !wcscmp(target.name, info.szDevice)) {
                target.found = handle;
                return FALSE;
            }
            return TRUE;
        }, reinterpret_cast<LPARAM>(&search));
        return search.found;
    }
    POINT translate(POINT center, RECT bounds) const {
        auto axis = [](LONG value, LONG origin, LONG start, LONG end) {
            const auto offset = static_cast<long long>(value) - origin;
            return start + static_cast<LONG>(std::clamp<long long>(offset, 0, end - start - 1));
        };
        return {axis(center.x, initial.rcMonitor.left, bounds.left, bounds.right),
                axis(center.y, initial.rcMonitor.top, bounds.top, bounds.bottom)};
    }
};

struct Widget {
    App& app;
    studio::Space space;
    size_t index;
    bool automatic;
    POINT saved_center; // A fitted or snapped center can differ from the stored coordinates.
    DisplayAnchor display;
    bool matches(const studio::Space& value) const;
    HWND window = nullptr;

    studio::FolderDrop target;
    studio::FolderWatch watch;
    studio::Selection selection;
    bool marquee = false, delay_select = false, busy = false;
    HWND edit = nullptr;
    DWORD cut_sequence = 0;
    unsigned activations = 0;
    std::wstring rename_path;
    POINT press_local{};
    const studio::Space* parked_space(const studio::Item& item) const;
    studio::shell::Paths selected_paths() const;
    void activate();
    void sync(bool force);
    void folder_updated();
    void after_operation(const studio::shell::Paths&);
    void select_at(int, bool, bool);
    void focus_window();
    void paste(bool);
    void key(UINT, bool, bool, bool);
    void begin_rename();
    void end_rename(bool);
    void resume_hover();
    studio::drop::Motion motion;
    studio::Frame frame, rest_frame;
    RECT work_area{};
    POINT open_center{}, host_corner{}, visual_origin{};
    POINT from_client(POINT p) const { return {p.x - visual_origin.x, p.y - visual_origin.y}; }
    POINT to_client(POINT p) const { return {p.x + visual_origin.x, p.y + visual_origin.y}; }
    POINT from_screen(POINT p) const { return {p.x - frame.backdrop.left, p.y - frame.backdrop.top}; }
    POINT to_screen(POINT p) const { return {p.x + frame.backdrop.left, p.y + frame.backdrop.top}; }
    void position_window(bool force);
    void update_stacking();
    float monitor_scale = 1;
    int closed_px = 1, open_px = 1;
    Clock::time_point last_tick = Clock::now();
    float ripple = 1.0F;
    studio::nebula::Flow gas;
    bool timer = false, grace = false, tracking = false, open_requested = false;
    studio::FramePacer pacer;
    bool composed = true;
    bool pressed = false, moving = false, arranging = false, pending_toggle = false;
    void place_items(POINT point);
    void cancel_arrangement();
    int pressed_item = -1;
    POINT press_screen{}, origin{};
    unsigned frames = 0;
    Widget(App& owner, studio::Space value, size_t position);
    ~Widget();
    bool create();
    void place();
    void reflow();
    void place_on(const studio::Diameters& monitor, POINT requested);
    void render();
    int enter(POINT point, bool click = false);
    void collapse();
    void update_tooltip(int hit);
    void leave();
    void animate();
    bool nebula_flow() const;
    void advance(double elapsed);
    void pointer_move(POINT point, WPARAM keys);
    void context(POINT point);
    bool order(UINT command);
    bool toggle_grid();
    bool toggle_behavior(UINT command);
    void save_position();

    LRESULT message(UINT, WPARAM, LPARAM);
};

struct App {
    HINSTANCE instance;
    bool test;
    HWND control = nullptr;
    HWND desktop = nullptr;
    studio::monitors::Session monitors;
    void reveal_space(const studio::Space& source);
    HWINEVENTHOOK desktop_hook = nullptr;
    // Out-of-context events run on the installing runtime thread.
    inline static thread_local App* observer = nullptr;
    void set_desktop(HWND host);
    void realign_children();
    studio::Renderer renderer;
    studio::FileTooltip tooltip;
    studio::Spaces spaces; // Input fixture for the hidden test host.
    size_t space_count = 0;
    bool reloading = false;
    studio::LoadOptions load_options() const;
    std::vector<std::unique_ptr<Widget>> widgets;
    std::vector<HWND> expanded_windows; // Explorer children, back to front.
    UINT taskbar_created = RegisterWindowMessageW(L"TaskbarCreated");
    bool tray = false;
    int desktop_size = 48;
    std::vector<std::pair<RECT, studio::DesktopGrid>> grids;
    studio::DesktopGrid grid_for(RECT work, UINT dpi) {
        for (const auto& [area, grid] : grids)
            if (EqualRect(&area, &work))
                return grid;
        const auto grid = studio::desktop_grid(work, dpi);
        grids.emplace_back(work, grid);
        return grid;
    }
    unsigned writes = 0;
    explicit App(HINSTANCE value, bool testing) : instance(value), test(testing) {}
    ~App() {
        set_desktop(nullptr);
        widgets.clear();
        if (tray) {
            NOTIFYICONDATAW icon{sizeof(icon)};
            icon.hWnd = control;
            icon.uID = 1;
            Shell_NotifyIconW(NIM_DELETE, &icon);
        }
        if (control)
            DestroyWindow(control);
    }
    bool initialize();
    void reload();
    void add_tray();
    void menu(POINT point);
    bool persist(const Widget& widget, const std::function<void(studio::Space&)>& change);
};

Widget::Widget(App& owner, studio::Space value, size_t position)
    : app(owner), space(std::move(value)), index(position), automatic(space.x == -1 && space.y == -1),
      saved_center{space.x, space.y} {
    if (!automatic)
        display.capture(saved_center);
}
bool Widget::matches(const studio::Space& value) const {
    if (space.x == saved_center.x && space.y == saved_center.y)
        return space == value;
    if (value.x != saved_center.x || value.y != saved_center.y)
        return false;
    auto settings = static_cast<const studio::SpaceSettings&>(value);
    settings.x = space.x;
    settings.y = space.y;
    return settings == space && value.items == space.items;
}
Widget::~Widget() {
    std::erase(app.expanded_windows, window);
    app.tooltip.dismiss(window);
    pacer.stop();
    app.renderer.detach(window);
    if (edit)
        DestroyWindow(edit);
    watch.reset();
    target.detach();
    if (window && !app.test)
        RemoveClipboardFormatListener(window);
    if (window)
        DestroyWindow(window);
}
bool Widget::create() {
    const DWORD style = app.desktop ? WS_CHILD : WS_POPUP;
    const DWORD extended = WS_EX_NOREDIRECTIONBITMAP | WS_EX_TOOLWINDOW |
                           (app.desktop ? WS_EX_LAYERED : 0);
    window = CreateWindowExW(extended, widget_class, space.name.c_str(), style, 0, 0, 1, 1, app.desktop,
                             nullptr, app.instance, this);
    if (!window)
        return false;
    // Explorer must composite the wallpaper under the entire child region,
    // including the gaps between glyphs. DirectComposition supplies pixel alpha.
    if (app.desktop && !SetLayeredWindowAttributes(window, 0, 255, LWA_ALPHA))
        return false;
    reflow();
    if (!app.test) {
        if (space.monitor_profile.empty() && studio::ensure_folder(space)) {
            watch.watch(window, space);
        }
        AddClipboardFormatListener(window);
        target.attach(
            window, [this] { return space.monitor_profile.empty() ? &space : nullptr; }, [this] { folder_updated(); },
            [this](POINT client) {
                const POINT local = from_client(client);
                app.tooltip.dismiss(window);
                if (!studio::inside(frame, local))
                    return false;
                enter(local);
                return true;
            },
            [this] { resume_hover(); });
    }
    render();
    if (!frames)
        return false;
    if (!app.test)
        ShowWindow(window, SW_SHOWNOACTIVATE);
    return true;
}
void Widget::place() {
    place_on(studio::Diameters::for_space(space), {space.x, space.y});
}
void Widget::reflow() {
    if (moving) {
        place();
        return;
    }
    const auto monitor = automatic ? MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY) : display.current();
    if (!monitor) {
        place(); // Keep the existing fallback for a disconnected monitor.
        return;
    }
    const auto metrics = studio::Diameters::for_monitor(monitor);
    place_on(metrics, automatic ? saved_center : display.translate(saved_center, metrics.bounds));
}
void Widget::place_on(const studio::Diameters& monitor, POINT requested) {
    app.tooltip.dismiss(window);
    if (automatic && requested.x == -1 && requested.y == -1 && !moving) {
        const RECT work = monitor.work;
        const int offset = static_cast<int>(index), count = static_cast<int>(app.space_count);
        const int cols = count <= 3 ? count : static_cast<int>(std::ceil(std::sqrt(count * 1.6)));
        const int rows = (count + cols - 1) / cols;
        const int width = work.right - work.left, height = work.bottom - work.top;
        const int dx = std::min(280, width / cols), dy = std::min(230, height / rows);
        requested.x = work.left + (width + (2 * (offset % cols) + 1 - cols) * dx) / 2;
        requested.y = work.top + (height + (2 * (offset / cols) + 1 - rows) * dy) / 2;
    }
    const int old_side = frame.side;
    const auto pixels = [&](int size) {
        return space.monitor_profile.empty() ? monitor.pixels(size) : std::min(size, monitor.limit());
    };
    open_px = pixels(space.expanded_size);
    monitor_scale = monitor.dpi / 96.f;
    const auto surface = studio::surface_size(space, pixels(space.size), open_px, monitor_scale,
                                              monitor.limit());
    closed_px = surface.closed;
    frame.side = surface.side;
    work_area = monitor.work;
    rest_frame = studio::Frame{frame.side};
    studio::set_diameters(rest_frame, static_cast<float>(closed_px), static_cast<float>(open_px), &space,
                          monitor_scale);
    auto rest = studio::fit_center(rest_frame, work_area, requested);
    if (space.snap_to_grid && !moving)
        rest = studio::snap_center(rest_frame, work_area, rest, app.grid_for(work_area, monitor.dpi));
    space.x = rest.x;
    space.y = rest.y;
    studio::set_diameters(frame, static_cast<float>(closed_px), static_cast<float>(open_px), &space,
                          monitor_scale);
    const auto previous = visual_origin;
    position_window(true);
    if (moving && old_side > 0 &&
        (old_side != frame.side || previous.x != visual_origin.x || previous.y != visual_origin.y))
        render();
}
void Widget::position_window(bool force) {
    const POINT rest{space.x, space.y};
    if (force) {
        studio::Frame expanded{frame.side};
        expanded.progress = 1;
        studio::set_diameters(expanded, float(closed_px), float(open_px), &space, monitor_scale);
        open_center = studio::fit_center(expanded, work_area, rest);
    }
    // Move on the same curve as the diameter, without a sudden turn on reaching an edge.
    const float t = studio::water::spread(frame.progress);
    POINT center{rest.x + std::lround((open_center.x - rest.x) * t),
                 rest.y + std::lround((open_center.y - rest.y) * t)};
    // Asymmetric contours can extend beyond both endpoint silhouettes during a morph.
    if (t > 0 && t < 1)
        center = studio::fit_center(frame, work_area, center);
    const POINT corner{center.x - frame.side / 2, center.y - frame.side / 2};
    if (!force && frame.backdrop.left == corner.x && frame.backdrop.top == corner.y)
        return;
    if (frame.hover.x >= 0 && frame.hover.y >= 0) {
        frame.hover.x += frame.backdrop.left - corner.x;
        frame.hover.y += frame.backdrop.top - corner.y;
    }
    frame.backdrop = {corner.x, corner.y, corner.x + frame.side, corner.y + frame.side};

    // Keep the Explorer child fixed. Moving or reordering it independently of the DComp
    // commit can expose the desktop or show the previous pixels at the new location.
    if (!force) {
        if (composed)
            visual_origin = {corner.x - host_corner.x, corner.y - host_corner.y};
        return;
    }
    // Both endpoints fit in one square. Pin it to the work area on constrained axes
    // and let the transparent margins extend outside it in visual coordinates.
    host_corner = corner;
    if (composed) {
        auto pin = [side = frame.side](LONG value, LONG low, LONG high) {
            return std::clamp(value, low, std::max(low, high - side));
        };
        if (moving && !motion.needs_frame()) {
            // Keep the existing layer and hit region while dragging across an edge.
            host_corner = {corner.x - visual_origin.x, corner.y - visual_origin.y};
        } else {
            host_corner = {pin(rest.x - frame.side / 2, work_area.left, work_area.right),
                           pin(rest.y - frame.side / 2, work_area.top, work_area.bottom)};
        }
    }
    visual_origin = {corner.x - host_corner.x, corner.y - host_corner.y};
    POINT host = host_corner;
    if (app.desktop)
        MapWindowPoints(nullptr, app.desktop, &host, 1);
    // Apply may recreate a collapsed space while its expanded neighbors survive.
    HWND after = app.desktop ? HWND_TOP : HWND_BOTTOM;
    if (!frames && app.desktop && !app.expanded_windows.empty() &&
        GetParent(app.expanded_windows.front()) == app.desktop)
        after = app.expanded_windows.front();
    SetWindowPos(window, after, host.x, host.y, frame.side, frame.side,
                 SWP_NOACTIVATE | (frames ? SWP_NOZORDER : 0));
}
void Widget::update_stacking() {
    // Change order once per gesture. Moving the HWND on every animation frame
    // can expose the desktop between a position change and the DComp commit.
    constexpr UINT flags = SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER;
    if (!app.desktop) {
        // Popup fallback: lower collapsed peers, never raise a popup over other apps.
        if (open_requested) {
            for (const auto& peer : app.widgets)
                if (peer.get() != this && !peer->open_requested)
                    SetWindowPos(peer->window, HWND_BOTTOM, 0, 0, 0, 0, flags);
        } else
            SetWindowPos(window, HWND_BOTTOM, 0, 0, 0, 0, flags);
        return;
    }
    if (open_requested) {
        app.expanded_windows.push_back(window);
        SetWindowPos(window, HWND_TOP, 0, 0, 0, 0, flags);
    } else {
        std::erase(app.expanded_windows, window);
        if (!app.expanded_windows.empty())
            SetWindowPos(window, app.expanded_windows.front(), 0, 0, 0, 0, flags);
    }
}
void Widget::render() {
    frame.notify = window;
    frame.progress = static_cast<float>(motion.progress());
    studio::set_diameters(frame, static_cast<float>(closed_px), static_cast<float>(open_px), &space,
                          monitor_scale);
    studio::configure_icons(frame, space, static_cast<float>(open_px), monitor_scale, app.desktop_size);
    position_window(false);
    frame.ripple = ripple;
    if (composed) {
        if (app.renderer.present(window, space, frame, visual_origin)) {
            ++frames;
            return;
        }
        composed = false;
        visual_origin = {};
        SetWindowRgn(window, nullptr, FALSE);
        const auto style = GetWindowLongPtrW(window, GWL_EXSTYLE);
        const auto base = style & ~static_cast<LONG_PTR>(WS_EX_NOREDIRECTIONBITMAP | WS_EX_LAYERED);
        // UpdateLayeredWindow needs a fresh layered style after SetLayeredWindowAttributes.
        if (style & WS_EX_LAYERED)
            SetWindowLongPtrW(window, GWL_EXSTYLE, base);
        SetWindowLongPtrW(window, GWL_EXSTYLE, base | WS_EX_LAYERED);
    }
    HBITMAP bitmap = app.renderer.draw_transient(space, frame);
    if (!bitmap)
        return;
    HDC screen = GetDC(nullptr);
    HDC memory = CreateCompatibleDC(screen);
    if (memory) {
        HGDIOBJ previous = SelectObject(memory, bitmap);
        POINT source{};
        SIZE size{frame.side, frame.side};
        BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
        POINT destination{frame.backdrop.left, frame.backdrop.top};
        if (app.desktop)
            MapWindowPoints(nullptr, app.desktop, &destination, 1);
        if (UpdateLayeredWindow(window, screen, &destination, &size, memory, &source, 0, &blend, ULW_ALPHA))
            ++frames;
        SelectObject(memory, previous);
        DeleteDC(memory);
    }
    ReleaseDC(nullptr, screen);
}
void Widget::animate() {
    if (space.cosmic() && !app.test && (!IsWindowVisible(window) || IsIconic(window)))
        return;
    if (timer && motion.needs_frame()) {
        if (pacer.resume_transition())
            last_tick = Clock::now();
        timer = pacer.active();
    }
    if (timer || (!motion.needs_frame() && ripple >= 1.0F && !nebula_flow()))
        return;
    last_tick = Clock::now();
    timer = pacer.start(window);
}
bool Widget::nebula_flow() const {
    return needs_nebula_flow(space, motion.progress(), IsWindowVisible(window) && !IsIconic(window));
}
int Widget::enter(POINT point, bool click) {
    if (space.open_on_click && !open_requested && !click)
        return -1;
    if (grace) {
        KillTimer(window, leave_timer);
        grace = false;
    }
    const POINT previous = frame.hover;
    frame.hover = point;
    int hit = -1;
    if (!open_requested) {
        open_requested = true;
        update_stacking();
        motion.set_expanded(true);
        if (space.ripple && !space.cosmic())
            ripple = 0.0F;
        render();
    } else if (!motion.needs_frame() && ripple >= 1.0F) {
        hit = studio::item_at(space, frame, point);
        if (hit != studio::item_at(space, frame, previous))
            render();
    }
    animate();
    return hit;
}
void Widget::update_tooltip(int hit) {
    if (hit >= 0 && open_requested && !grace && !busy && !edit && !pressed && !target.active())
        app.tooltip.hover(window, to_client(frame.hover), space.items[hit]);
    else
        app.tooltip.dismiss(window);
}
void Widget::collapse() {
    app.tooltip.dismiss(window);
    open_requested = false;
    update_stacking();
    frame.hover = {-1, -1};
    motion.set_expanded(false);
    animate();
}
void Widget::leave() {
    app.tooltip.dismiss(window);
    tracking = false;
    if (space.open_on_click) {
        const auto previous = frame.hover;
        frame.hover = {-1, -1};
        if (studio::item_at(space, frame, previous) >= 0)
            render();
        return;
    }
    if (!grace && open_requested)
        grace = SetTimer(window, leave_timer, 180, nullptr) != 0;
}
void Widget::advance(double elapsed) {
    if (space.cosmic() && !app.test && (!IsWindowVisible(window) || IsIconic(window))) {
        pacer.stop();
        timer = false;
        return;
    }
    const bool transitioning = motion.needs_frame() || ripple < 1.0F;
    const double speed = 840.0 / static_cast<double>(space.duration);
    const bool changed = motion.advance(studio::drop::Motion::Seconds(elapsed * speed));
    const float old_ripple = ripple;
    ripple = std::min(1.0F, ripple + static_cast<float>(elapsed / 0.62));
    const bool flow = nebula_flow();
    const bool flow_frame = gas.advance(elapsed, flow);
    frame.nebula_time = static_cast<float>(gas.seconds);
    if (changed || ripple != old_ripple || flow_frame)
        render();
    if (!motion.needs_frame() && ripple >= 1.0F) {
        if (!flow && timer) {
            pacer.stop();
            timer = false;
        }
        // The last frame can reveal a file under a stationary pointer.
        if (transitioning)
            update_tooltip(studio::item_at(space, frame, frame.hover));
    }
}
void Widget::cancel_arrangement() {
    pressed = arranging = delay_select = false;
    frame.drag_delta = {};
    if (GetCapture() == window)
        ReleaseCapture();
    render();
}
void Widget::place_items(POINT point) {
    frame.drag_delta = {};
    const int count = static_cast<int>(space.items.size());
    if (pressed_item < 0 || pressed_item >= count || !studio::inside(frame, point)) {
        render();
        return;
    }
    int hit = studio::item_at(space, frame, point);
    if (hit < 0 && frame.overflow(count) && frame.selected.count() == 1) {
        // Keep scrollable rows packed. Snap a drop in a gap to its nearest visible cell.
        float best = static_cast<float>(frame.side) * 2;
        for (int i = frame.first(count), end = frame.last(count); i < end; ++i) {
            const auto v = studio::water::slot(frame, count, i);
            const float distance = std::hypot(frame.position(v.x) - point.x, frame.position(v.y) - point.y);
            if (distance < best) {
                best = distance;
                hit = i;
            }
        }
    }
    bool changed = false;
    if (hit >= 0 && hit != pressed_item && frame.selected.count() == 1) {
        // Exchange the contents, keeping each cell's position and cut state consistent.
        auto& a = space.items[pressed_item];
        auto& b = space.items[hit];
        std::swap(a, b);
        std::swap(a.placement, b.placement);
        a.placement.ordered = b.placement.ordered = true;
        const bool cut = frame.cut[pressed_item];
        frame.cut.set(pressed_item, frame.cut[hit]);
        frame.cut.set(hit, cut);
        selection.select(frame, hit);
        changed = true;
    } else {
        changed =
            studio::water::place_selection(space, frame, {point.x - press_local.x, point.y - press_local.y});
    }
    if (changed && !space.monitor_profile.empty()) {
        app.monitors.reposition(space);
    } else if (changed) {
        if (space.sort_by != studio::SortBy::Manual) {
            studio::sort_items(space, studio::SortBy::Manual, false);
            for (auto& item : space.items)
                item.placement.ordered = true;
        }
        app.persist(*this, [&](studio::Space& current) {
            studio::sort_items(current, studio::SortBy::Manual, false);
            // Preserve any independent file and Studio changes received during the gesture.
            studio::merge_layout(current, space);
        });
    }
    render();
}
void Widget::pointer_move(POINT point, WPARAM keys) {
    if (pressed && (keys & MK_LBUTTON)) {
        const POINT screen = to_screen(point);
        const int dx = screen.x - press_screen.x, dy = screen.y - press_screen.y;
        if (marquee) {
            selection.rectangle(frame, static_cast<int>(space.items.size()), press_local, point);
            render();
            return;
        }
        if (!moving && (arranging || std::abs(dx) >= GetSystemMetrics(SM_CXDRAG) ||
                        std::abs(dy) >= GetSystemMetrics(SM_CYDRAG))) {
            pending_toggle = false;
            if (pressed_item >= 0 && static_cast<size_t>(pressed_item) < space.items.size()) {
                if (studio::inside(frame, point)) {
                    if (!frame.selected[pressed_item])
                        return;
                    arranging = true;
                    delay_select = false;
                    frame.drag_delta = {dx, dy};
                    SetCursor(LoadCursorW(nullptr, IDC_SIZEALL));
                    render();
                    return;
                }
                // OLE owns the pointer only after it crosses the source silhouette.
                const auto paths = selected_paths();
                pressed = arranging = false;
                frame.drag_delta = {};
                ReleaseCapture();
                render();
                if (!app.test && !paths.empty()) {
                    busy = true;
                    const auto returned =
                        target.run_drag([&](IDropTarget&) { studio::shell::drag(window, paths); });
                    if (returned)
                        place_items(from_client(*returned));
                    else
                        after_operation(paths);
                    busy = false;
                    resume_hover();
                }
                return;
            }
            if (frame.progress >= .99f && press_local.y > frame.side / 4 &&
                !(GetKeyState(VK_MENU) & 0x8000)) {
                marquee = true;
                selection.rectangle(frame, static_cast<int>(space.items.size()), press_local, point);
                render();
                return;
            }
            if (space.position_locked)
                return;
            moving = true;
        }
        if (moving) {
            space.x = origin.x + dx;
            space.y = origin.y + dy;
            place(); // Moving an unchanged layered surface does not request another frame.
        }
        return;
    }
    if (studio::inside(frame, point)) {
        const bool grip = !space.position_locked && studio::on_anchor(frame, point);
        if (grip && !space.open_on_click) {
            app.tooltip.dismiss(window);
            if (open_requested) {
                ripple = 1.f;
                collapse();
            }
            SetCursor(LoadCursorW(nullptr, IDC_SIZEALL));
        } else {
            const int hit = enter(point);
            update_tooltip((keys & (MK_LBUTTON | MK_RBUTTON | MK_MBUTTON)) ? -1 : hit);
            if (studio::toggle_target(space, frame, point, open_requested))
                SetCursor(LoadCursorW(nullptr, IDC_HAND));
        }
        if (!tracking) {
            TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, window, 0};
            tracking = TrackMouseEvent(&track) != FALSE;
        }
    } else
        leave();
}
bool App::persist(const Widget& widget, const std::function<void(studio::Space&)>& change) {
    if (!widget.space.monitor_profile.empty())
        return false;
    studio::ConfigUpdate guard;
    if (!guard)
        return false;
    bool loaded = test;
    studio::Spaces current =
        test ? spaces : studio::load_spaces(studio::config_path(), &loaded, load_options());
    if (!loaded)
        return false;
    size_t position = widget.index;
    if (position >= current.size() || current[position].id != widget.space.id) {
        const auto found = std::find_if(current.begin(), current.end(), [&](const studio::Space& value) {
            return value.id == widget.space.id;
        });
        if (found == current.end())
            return false;
        position = static_cast<size_t>(found - current.begin());
    }
    change(current[position]);
    if (test)
        spaces = std::move(current);
    else if (studio::save_spaces(current)) {
        ++writes;
        if (const HWND editor = FindWindowW(studio::studio_class, nullptr))
            PostMessageW(editor, studio::reload_message, 0, 0);
    } else
        return false;
    return true;
}
void Widget::save_position() {
    moving = false;
    if (space.snap_to_grid)
        app.grids.clear();
    place();
    render();
    automatic = false;
    const int x = space.x, y = space.y;
    if (!space.monitor_profile.empty()) {
        saved_center = {x, y};
        display.capture(saved_center);
        return;
    }
    if (app.persist(*this, [=](studio::Space& value) {
            value.x = x;
            value.y = y;
        })) {
        saved_center = {x, y};
        display.capture(saved_center);
        app.monitors.forget(space.id);
    }
}
const studio::Space* Widget::parked_space(const studio::Item& item) const {
    if (!space.monitor_profile.empty() && !item.path.empty())
        for (const auto& saved : app.monitors.parked)
            if (studio::space_folder(saved) == item.path)
                return &saved;
    return nullptr;
}
studio::shell::Paths Widget::selected_paths() const {
    studio::shell::Paths paths;
    for (size_t i = 0; i < space.items.size(); ++i) {
        const auto& item = space.items[i];
        // Never expose a parked widget's backing store as a draggable folder.
        if (frame.selected[i] && !item.path.empty() && !item.path.starts_with(L"shell:") && !parked_space(item))
            paths.push_back(item.path);
    }
    return paths;
}
void App::reveal_space(const studio::Space& source) {
    for (const auto& item : widgets)
        if (item->space.id == source.id) {
            item->enter({item->frame.side / 2, item->frame.side / 2}, true);
            return;
        }
    auto copy = source;
    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    copy.x = (work.left + work.right) / 2;
    copy.y = (work.top + work.bottom) / 2;
    auto widget = std::make_unique<Widget>(*this, std::move(copy), widgets.size());
    if (widget->create()) {
        const auto half = widget->frame.side / 2;
        widget->enter({half, half}, true);
        widgets.push_back(std::move(widget));
    }
}

void Widget::activate() {
    if (app.test) {
        ++activations;
        return;
    }
    for (size_t i = 0; i < space.items.size(); ++i) {
        const auto& item = space.items[i];
        if (!frame.selected[i] || item.sample >= 0)
            continue;
        if (!space.monitor_profile.empty()) {
            if (const auto* child = parked_space(item)) {
                app.reveal_space(*child);
                continue;
            }
            if (item.path.starts_with(L"shell:::{")) {
                ShellExecuteW(window, L"open", item.path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                continue;
            }
        }
        if (!studio::open_item(item))
            MessageBoxW(window, item.path.c_str(), studio::ui::open_error(), MB_OK | MB_ICONWARNING);
    }
}
void Widget::sync(bool force) {
    if (!space.monitor_profile.empty()) {
        app.monitors.schedule(false, !force);
        return;
    }
    if (app.test)
        return;
    if (studio::refresh_folder(space) || force)
        folder_updated();
}
void Widget::folder_updated() {
    app.tooltip.dismiss(window);
    selection.reset(frame);
    frame.cut.reset();
    frame.row = std::min(frame.row, frame.overflow(static_cast<int>(space.items.size())));
    app.persist(*this, [&](studio::Space& current) { current.items = space.items; });
    render();
}
void Widget::after_operation(const studio::shell::Paths& paths) {
    // Drop stale references only for the items affected by this command.
    const std::unordered_set<std::wstring_view> affected(paths.begin(), paths.end());
    const auto erased = std::erase_if(space.items, [&](const studio::Item& item) {
        if (!affected.contains(item.path))
            return false;
        if (GetFileAttributesW(item.path.c_str()) != INVALID_FILE_ATTRIBUTES)
            return false;
        const DWORD error = GetLastError();
        return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND;
    });
    sync(erased != 0);
}
void Widget::select_at(int item, bool ctrl, bool shift) {
    selection.select(frame, item, ctrl, shift);
    render();
}
void Widget::focus_window() {
    for (const auto& w : app.widgets)
        if (w.get() != this && w->frame.selected.any()) {
            w->selection.reset(w->frame);
            w->render();
        }
    if (!app.test) {
        if (!app.desktop)
            SetForegroundWindow(window);
        SetFocus(window);
    }
}
void Widget::paste(bool as_link) {
    if (!app.test && space.monitor_profile.empty() && studio::ensure_folder(space)) {
        studio::shell::paste(window, studio::space_folder(space), as_link);
        sync(false);
    }
}
void Widget::key(UINT key, bool ctrl, bool shift, bool alt) {
    const int count = static_cast<int>(space.items.size());
    if (key == VK_ESCAPE) {
        selection.reset(frame);
        render();
        return;
    }
    if (key == VK_F5) {
        app.renderer.reset_background();
        sync(true);
        return;
    }
    if (ctrl && key == 'A') {
        selection.all(frame, count);
        render();
        return;
    }
    if (key == VK_HOME || key == VK_END || (key >= VK_LEFT && key <= VK_DOWN)) {
        selection.navigate(frame, static_cast<int>(key), count, ctrl, shift);
        render();
        return;
    }
    if (key == VK_SPACE && selection.focus >= 0) {
        select_at(selection.focus, ctrl, shift);
        return;
    }
    if (key == VK_APPS || (shift && key == VK_F10)) {
        context({-1, -1});
        return;
    }
    if (key == VK_RETURN && !alt && frame.selected.any()) {
        activate();
        return;
    }
    if (app.test || !space.monitor_profile.empty())
        return;
    const auto paths = selected_paths();
    if (ctrl && key == 'V') {
        paste(shift);
        return;
    }
    if (ctrl && shift && key == 'N' && studio::ensure_folder(space)) {
        const auto folder = studio::space_folder(space);
        std::error_code ec;
        for (size_t i = 1;; ++i) {
            const auto name = i == 1 ? std::wstring(studio::ui::new_folder())
                                     : studio::ui::folder_prefix() + std::to_wstring(i) + L")";
            const auto path = folder / name;
            if (std::filesystem::create_directory(path, ec)) {
                sync(true);
                for (size_t j = 0; j < space.items.size(); ++j)
                    if (space.items[j].path == path.wstring()) {
                        select_at(static_cast<int>(j), false, false);
                        begin_rename();
                        break;
                    }
                break;
            }
            if (ec)
                break;
        }
        return;
    }
    if (paths.empty())
        return;
    if (key == VK_F2) {
        begin_rename();
        return;
    }
    if (ctrl && (key == 'C' || key == 'X' || key == VK_INSERT)) {
        if (studio::shell::clipboard(paths, key == 'X')) {
            cut_sequence = GetClipboardSequenceNumber();
            frame.cut.reset();
            if (key == 'X')
                frame.cut = frame.selected;
            render();
        }
    } else if (key == VK_DELETE || (ctrl && key == 'D')) {
        studio::shell::remove(window, paths, shift);
        after_operation(paths);
    } else if (alt && key == VK_RETURN)
        studio::shell::properties(window, paths);
    else if (ctrl && key == 'L' && studio::ensure_folder(space)) {
        studio::shell::create_shortcuts(window, paths, studio::space_folder(space));
        sync(false);
    }
}
constexpr UINT rename_done = WM_APP + 86;
LRESULT CALLBACK edit_proc(HWND edit, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR owner) {
    if (msg == WM_KEYDOWN && (wp == VK_ESCAPE || wp == VK_RETURN)) {
        PostMessageW(reinterpret_cast<HWND>(owner), rename_done, wp == VK_RETURN,
                     reinterpret_cast<LPARAM>(edit));
        return 0;
    }
    if (msg == WM_KILLFOCUS)
        PostMessageW(reinterpret_cast<HWND>(owner), rename_done, TRUE, reinterpret_cast<LPARAM>(edit));
    if (msg == WM_NCDESTROY)
        RemoveWindowSubclass(edit, edit_proc, 1);
    return DefSubclassProc(edit, msg, wp, lp);
}
void Widget::begin_rename() {
    if (edit || app.test || frame.selected.count() != 1)
        return;
    const auto paths = selected_paths();
    if (paths.size() != 1)
        return;
    rename_path = paths.front();
    const auto path = std::filesystem::path(rename_path);
    const auto ext = path.extension().wstring();
    const bool shortcut = !_wcsicmp(ext.c_str(), L".lnk") || !_wcsicmp(ext.c_str(), L".url");
    const bool hidden = shortcut || studio::display_name(path) == path.stem().wstring();
    const auto value = hidden ? path.stem().wstring() : path.filename().wstring();
    const auto it = std::find_if(space.items.begin(), space.items.end(),
                                 [&](const auto& item) { return item.path == rename_path; });
    const auto previous = frame.row;
    frame.reveal(static_cast<int>(it - space.items.begin()), static_cast<int>(space.items.size()));
    if (frame.row != previous)
        render();
    const auto slot = studio::water::slot(frame, static_cast<int>(space.items.size()),
                                          static_cast<int>(it - space.items.begin()));
    POINT pt{static_cast<LONG>(frame.position(slot.x)),
             static_cast<LONG>(frame.position(slot.y + 45 * slot.scale))};
    pt = to_screen(pt);
    const int width = std::clamp(frame.side / 2, 180, 360);
    edit = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_CLIENTEDGE, L"EDIT", value.c_str(),
                           WS_POPUP | ES_AUTOHSCROLL, pt.x - width / 2, pt.y, width, 30, window, nullptr,
                           app.instance, nullptr);
    if (!edit)
        return;
    SetWindowSubclass(edit, edit_proc, 1, reinterpret_cast<DWORD_PTR>(window));
    SendMessageW(edit, WM_SETFONT, reinterpret_cast<WPARAM>(GetStockObject(DEFAULT_GUI_FONT)), 0);
    SendMessageW(edit, EM_SETLIMITTEXT, 255, 0);
    SendMessageW(edit, EM_SETSEL, 0, shortcut ? -1 : static_cast<LPARAM>(path.stem().wstring().size()));
    ShowWindow(edit, SW_SHOW);
    SetFocus(edit);
}
void Widget::end_rename(bool commit) {
    wchar_t text[256]{};
    GetWindowTextW(edit, text, 256);
    const HWND old = std::exchange(edit, nullptr);
    DestroyWindow(old);
    SetFocus(window);
    if (commit && *text) {
        const std::filesystem::path old_path(rename_path);
        std::wstring name(text);
        if (!old_path.extension().empty() && studio::display_name(old_path) == old_path.stem().wstring() &&
            _wcsicmp(std::filesystem::path(name).extension().c_str(), old_path.extension().c_str()))
            name += old_path.extension().wstring();
        if (studio::shell::rename(window, rename_path, name)) {
            auto next = old_path.parent_path() / name;
            const auto ext = old_path.extension().wstring();
            if ((!_wcsicmp(ext.c_str(), L".lnk") || !_wcsicmp(ext.c_str(), L".url")) &&
                _wcsicmp(next.extension().c_str(), ext.c_str()))
                next += ext;
            for (auto& item : space.items)
                if (item.path == rename_path && GetFileAttributesW(next.c_str()) != INVALID_FILE_ATTRIBUTES) {
                    item.path = next.wstring();
                    item.name = studio::display_name(next);
                }
            sync(true);
        }
    }
    rename_path.clear();
    resume_hover();
}
void Widget::resume_hover() {
    POINT p{};
    GetCursorPos(&p);
    p = from_screen(p);
    if (studio::inside(frame, p))
        pointer_move(p, 0);
    else
        leave();
}
bool Widget::order(UINT command) {
    auto by = space.sort_by;
    bool descending = space.descending;
    if (command >= menu_order && command < menu_ascending)
        by = static_cast<studio::SortBy>(command - menu_order);
    else if (command == menu_ascending || command == menu_descending) {
        if (by == studio::SortBy::Manual)
            by = studio::SortBy::Name;
        descending = command == menu_descending;
    } else
        return false;
    studio::Space updated;
    if (!app.persist(*this, [&](studio::Space& current) {
            if (by == studio::SortBy::Manual && current.sort_by != by)
                for (auto& item : current.items)
                    item.placement.ordered = true;
            studio::sort_items(current, by, descending);
            updated = current;
        }))
        return false;
    space.items = std::move(updated.items);
    space.sort_by = updated.sort_by;
    space.descending = updated.descending;
    selection.reset(frame);
    frame.cut.reset();
    frame.row = frame.wheel_delta = 0;
    render();
    return true;
}
bool Widget::toggle_grid() {
    const auto before = POINT{space.x, space.y};
    space.snap_to_grid = !space.snap_to_grid;
    app.grids.clear();
    place();
    const bool saved = app.persist(*this, [&](studio::Space& current) {
        current.snap_to_grid = space.snap_to_grid;
        current.x = space.x;
        current.y = space.y;
    });
    if (saved) {
        saved_center = {space.x, space.y};
        display.capture(saved_center);
        app.monitors.forget(space.id);
        automatic = false;
    } else {
        space.snap_to_grid = !space.snap_to_grid;
        space.x = before.x;
        space.y = before.y;
        place();
    }
    render();
    return saved;
}
bool Widget::toggle_behavior(UINT command) {
    const auto flag = command == menu_lock_position ? &studio::SpaceSettings::position_locked
                                                     : &studio::SpaceSettings::open_on_click;
    const bool value = !(space.*flag);
    if (!app.persist(*this, [=](studio::Space& current) { current.*flag = value; }))
        return false;
    space.*flag = value;
    if (command == menu_open_on_click && grace) {
        KillTimer(window, leave_timer);
        grace = false;
    }
    render();
    return true;
}
void Widget::context(POINT point) {
    if (app.test)
        return;
    const bool keyboard = point.x == -1 && point.y == -1;
    if (keyboard)
        point = {space.x, space.y};
    else {
        const POINT local = from_screen(point);
        const int i = studio::item_at(space, frame, local);
        if (i < 0 || !frame.selected[i])
            select_at(i, false, false);
    }
    const auto paths = selected_paths();
    if (!paths.empty()) {
        studio::shell::context(window, paths, point);
        after_operation(paths);
        return;
    }
    if (!space.monitor_profile.empty()) {
        app.monitors.menu(window, space, point);
        return;
    }
    HMENU menu = CreatePopupMenu();
    AppendMenuW(menu, MF_STRING, menu_folder, studio::ui::open_folder());
    AppendMenuW(menu, MF_STRING, menu_paste, studio::ui::paste());
    AppendMenuW(menu, MF_STRING, menu_link, studio::ui::paste_link());
    AppendMenuW(menu, MF_STRING, menu_new, studio::ui::create_folder());
    HMENU sort = CreatePopupMenu();
    const auto checked = [](bool active) { return MF_STRING | (active ? MF_CHECKED : 0); };
    const wchar_t* labels[]{studio::ui::manual_order(), studio::ui::sort_name(), studio::ui::sort_size(),
                            studio::ui::sort_type(), studio::ui::sort_modified()};
    for (UINT i = 0; i < std::size(labels); ++i)
        AppendMenuW(sort, checked(i == static_cast<UINT>(space.sort_by)), menu_order + i, labels[i]);
    AppendMenuW(sort, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(sort, checked(!space.descending), menu_ascending, studio::ui::ascending());
    AppendMenuW(sort, checked(space.descending), menu_descending, studio::ui::descending());
    AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(sort), studio::ui::sort_menu());
    AppendMenuW(menu, checked(space.position_locked), menu_lock_position, studio::ui::lock_position());
    AppendMenuW(menu, checked(space.open_on_click), menu_open_on_click, studio::ui::open_on_click());
    AppendMenuW(menu, checked(space.snap_to_grid), menu_grid, studio::ui::snap_grid());
    AppendMenuW(menu, MF_STRING, menu_refresh, studio::ui::refresh());
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    if (!space.desktop_folder.empty())
        AppendMenuW(menu, MF_STRING, menu_migrate, studio::ui::migrate_folder());
    AppendMenuW(menu, MF_STRING, menu_restore, studio::ui::restore_folder());
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, menu_studio, studio::ui::open_studio());
    AppendMenuW(menu, MF_STRING, menu_exit, studio::ui::quit());
    const auto command =
        TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, point.x, point.y, 0, window, nullptr);
    DestroyMenu(menu);
    if ((command == menu_lock_position || command == menu_open_on_click) && !toggle_behavior(command))
        MessageBoxW(window, studio::ui::save_error(),
                    command == menu_lock_position ? studio::ui::lock_position() : studio::ui::open_on_click(),
                    MB_ICONWARNING);
    if (command == menu_grid && !toggle_grid())
        MessageBoxW(window, studio::ui::save_error(), studio::ui::snap_grid(), MB_ICONWARNING);
    if (command >= menu_order && command <= menu_descending && !order(command))
        MessageBoxW(window, studio::ui::save_error(), studio::ui::sort_menu(), MB_ICONWARNING);
    if (command == menu_restore || command == menu_migrate) {
        if (command == menu_restore) {
            if (!studio::confirm_restore(window, space))
                return;
        } else {
            const auto result =
                studio::convert_folder(space.desktop_folder, studio::desktop_paths(), studio::config_path());
            if (const auto error = studio::conversion_error(result)) {
                MessageBoxW(window, error, studio::ui::migrate_folder(), MB_ICONWARNING);
                return;
            }
        }
        if (const auto editor = FindWindowW(studio::studio_class, nullptr))
            PostMessageW(editor, studio::reload_message, 0, 0);
        PostMessageW(app.control, studio::reload_message, 0, 0);
        return;
    }
    if (command == menu_folder && studio::ensure_folder(space))
        ShellExecuteW(window, L"open", studio::space_folder(space).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    if (command == menu_studio)
        studio::launch_peer(false);
    if (command == menu_exit)
        PostMessageW(app.control, WM_CLOSE, 0, 0);
    if (command == menu_paste || command == menu_link)
        paste(command == menu_link);
    if (command == menu_new)
        key('N', true, true, false);
    if (command == menu_refresh)
        key(VK_F5, false, false, false);
}
LRESULT Widget::message(UINT message, WPARAM wparam, LPARAM lparam) {
    LRESULT result{};
    if (studio::shell::menu_message(message, wparam, lparam, result))
        return result;
    switch (message) {
    case WM_NOTIFY:
        if (lparam)
            app.tooltip.shown(*reinterpret_cast<const NMHDR*>(lparam));
        break;
    case studio::FileTooltip::ready:
        app.tooltip.update(window);
        return 0;
    case studio::folder_change:
        app.tooltip.dismiss(window);
        studio::FolderWatch::receive(wparam, lparam);
        if (!app.test) {
            KillTimer(window, 3);
            SetTimer(window, 3, 100, nullptr);
        }
        return 0;
    case WM_CLIPBOARDUPDATE:
        if (frame.cut.any() && cut_sequence != GetClipboardSequenceNumber()) {
            frame.cut.reset();
            render();
        }
        return 0;
    case rename_done:
        if (edit && reinterpret_cast<HWND>(lparam) == edit) {
            busy = true;
            end_rename(wparam != 0);
            busy = false;
        }
        return 0;
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
        app.tooltip.dismiss(window);
        if (message == WM_SYSKEYDOWN && wparam != VK_RETURN)
            break;
        if (pressed && pressed_item >= 0) {
            if (wparam == VK_ESCAPE)
                cancel_arrangement();
            return 0;
        }
        if (!busy && !edit && frame.progress >= .99f) {
            busy = true;
            if (wparam == VK_INSERT && GetKeyState(VK_SHIFT) < 0)
                paste(false);
            else
                key(static_cast<UINT>(wparam), GetKeyState(VK_CONTROL) < 0, GetKeyState(VK_SHIFT) < 0,
                    GetKeyState(VK_MENU) < 0);
            busy = false;
            if (!app.test && !edit && !tracking)
                resume_hover();
        }
        return 0;
    case studio::icon_ready: {
        // Several Shell results can arrive during one frame. Draw the batch only once.
        MSG ready{};
        while (PeekMessageW(&ready, window, studio::icon_ready, studio::icon_ready, PM_REMOVE)) {
        }
        if (!timer && frame.progress > 0)
            render();
        return 0;
    }
    case WM_MOUSEACTIVATE:
        return MA_ACTIVATE;
    case WM_NCHITTEST: {
        POINT point{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
        point = from_screen(point);
        return studio::inside(frame, point) ? HTCLIENT : HTTRANSPARENT;
    }
    case WM_MOUSEWHEEL: {
        app.tooltip.dismiss(window);
        POINT p{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
        p = from_screen(p);
        if (!edit && !busy && !pressed && studio::inside(frame, p) &&
            frame.wheel(GET_WHEEL_DELTA_WPARAM(wparam), static_cast<int>(space.items.size()))) {
            frame.hover = p;
            render();
            update_tooltip(studio::item_at(space, frame, p));
        }
        return 0;
    }
    case WM_MOUSEMOVE:
        pointer_move(from_client({GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)}), wparam);
        return 0;
    case WM_MOUSELEAVE:
        leave();
        return 0;
    case WM_LBUTTONDBLCLK: {
        app.tooltip.dismiss(window);
        const int i = studio::item_at(space, frame, from_client({GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)}));
        if (i >= 0 && !busy) {
            if (!frame.selected[i])
                select_at(i, false, false);
            busy = true;
            activate();
            busy = false;
        }
        return 0;
    }
    case WM_LBUTTONDOWN: {
        app.tooltip.dismiss(window);
        if (busy)
            return 0;
        focus_window();
        pressed = true;
        moving = marquee = false;
        press_local = from_client({GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)});
        press_screen = to_screen(press_local);
        pending_toggle = studio::toggle_target(space, frame, press_local, open_requested);
        pressed_item = studio::item_at(space, frame, press_local);
        const bool ctrl = (wparam & MK_CONTROL) != 0, shift = (wparam & MK_SHIFT) != 0;
        delay_select = pressed_item >= 0 && frame.selected[pressed_item] && !ctrl && !shift;
        if (!delay_select)
            select_at(pressed_item, ctrl, shift);
        selection.before = frame.selected;
        origin = {space.x, space.y};
        SetCapture(window);
        return 0;
    }
    case WM_LBUTTONUP:
        if (pressed) {
            pressed = false;
            if (arranging) {
                arranging = false;
                place_items(from_client({GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)}));
            } else if (moving)
                save_position();
            else if (marquee) {
                frame.marquee = {};
                render();
            } else if (pending_toggle) {
                const auto release = from_client({GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)});
                if (studio::toggle_target(space, frame, release, open_requested)) {
                    if (open_requested)
                        collapse();
                    else
                        enter(release, true);
                }
            } else if (delay_select)
                select_at(pressed_item, false, false);
            moving = marquee = false;
            ReleaseCapture();
            if (!app.test && !tracking)
                resume_hover();
        }
        return 0;
    case WM_CANCELMODE:
        app.tooltip.dismiss(window);
        if (arranging)
            cancel_arrangement();
        break;
    case WM_CAPTURECHANGED:
        if (arranging)
            cancel_arrangement();
        if (pressed && moving)
            save_position();
        if (marquee) {
            frame.marquee = {};
            render();
        }
        pressed = moving = marquee = false;
        return 0;
    case WM_RBUTTONDOWN:
        app.tooltip.dismiss(window);
        focus_window();
        return 0;
    case WM_RBUTTONUP: {
        POINT p{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
        ClientToScreen(window, &p);
        SendMessageW(window, WM_CONTEXTMENU, reinterpret_cast<WPARAM>(window), MAKELPARAM(p.x, p.y));
        return 0;
    }
    case WM_CONTEXTMENU:
        app.tooltip.dismiss(window);
        if (!busy && !edit) {
            busy = true;
            context({GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)});
            busy = false;
            if (!app.test)
                resume_hover();
        }
        return 0;
    case WM_SHOWWINDOW:
        if (space.cosmic() && !wparam) {
            pacer.stop();
            timer = false;
            gas.pending = 0;
        }
        break;
    case WM_WINDOWPOSCHANGED: {
        const auto* position = reinterpret_cast<const WINDOWPOS*>(lparam);
        const LRESULT handled = DefWindowProcW(window, message, wparam, lparam);
        if (space.cosmic() && position && (position->flags & SWP_SHOWWINDOW)) {
            render();
            animate();
        }
        return handled;
    }
    case WM_SIZE:
        if (space.cosmic()) {
            if (wparam == SIZE_MINIMIZED) {
                pacer.stop();
                timer = false;
                gas.pending = 0;
            } else {
                animate();
            }
        }
        break;
    case studio::animation_frame:
    case WM_TIMER:
        if (wparam == 3) {
            if (!busy && !pressed && !edit && !target.active()) {
                KillTimer(window, 3);
                sync(false);
            }
            return 0;
        }
        if ((message == studio::animation_frame || wparam == studio::animation_frame ||
             wparam == animation_timer) &&
            timer) {
            const auto now = Clock::now();
            const double elapsed = std::chrono::duration<double>(now - last_tick).count();
            last_tick = now;
            advance(elapsed);
            if (timer)
                pacer.schedule(motion.needs_frame() || ripple < 1.f ? Clock::time_point{} : gas.due(last_tick));
        } else if (wparam == leave_timer && grace) {
            KillTimer(window, leave_timer);
            grace = false;
            if (busy || edit || pressed || target.active())
                return 0;
            // A corner expansion can uncover the stationary pointer. Keep the
            // original hover area alive without taking input from Explorer.
            POINT p{};
            if (!app.test && GetCursorPos(&p)) {
                POINT rest{p.x - space.x + frame.side / 2, p.y - space.y + frame.side / 2};
                if (studio::inside(rest_frame, rest) &&
                    !studio::inside(frame, {p.x - frame.backdrop.left, p.y - frame.backdrop.top})) {
                    leave();
                    return 0;
                }
            }
            collapse();
        }
        return 0;
    case WM_DPICHANGED:
    case WM_DPICHANGED_AFTERPARENT:
        app.grids.clear();
        reflow();
        render();
        return 0;
    case WM_DISPLAYCHANGE:
        app.grids.clear();
        reflow();
        pacer.refresh();
        app.renderer.reset_background();
        render();
        return 0;
    case WM_SETTINGCHANGE:
        app.renderer.reset_background();
        render();
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT paint{};
        BeginPaint(window, &paint);
        EndPaint(window, &paint);
        return 0;
    }
    case WM_DESTROY:
        app.tooltip.dismiss(window);
        pacer.stop();
        KillTimer(window, leave_timer);
        timer = grace = false;
        return 0;
    default:
        break;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

void App::set_desktop(HWND host) {
    if (desktop_hook) {
        UnhookWinEvent(desktop_hook);
        desktop_hook = nullptr;
        observer = nullptr;
    }
    desktop = host;
    if (!host)
        return;
    const DWORD thread = GetWindowThreadProcessId(host, nullptr);
    if (!thread)
        return;
    desktop_hook = SetWinEventHook(
        EVENT_OBJECT_LOCATIONCHANGE, EVENT_OBJECT_LOCATIONCHANGE, nullptr,
        [](HWINEVENTHOOK hook, DWORD, HWND hwnd, LONG object, LONG child, DWORD, DWORD) {
            if (!observer || hook != observer->desktop_hook)
                return;
            if (hwnd == observer->desktop && object == OBJID_WINDOW && child == CHILDID_SELF)
                PostMessageW(observer->control, desktop_moved, 0, reinterpret_cast<LPARAM>(hwnd));
            else if (object == OBJID_CLIENT && child > 0 && observer->monitors.enabled() &&
                     IsChild(observer->desktop, hwnd)) {
                wchar_t name[32]{};
                if (GetClassNameW(hwnd, name, 32) && !wcscmp(name, WC_LISTVIEWW))
                    PostMessageW(observer->control, studio::monitors::item_moved, 0, 0);
            }
        },
        0, thread, WINEVENT_OUTOFCONTEXT);
    if (desktop_hook)
        observer = this;
}

void App::realign_children() {
    // Explorer can move its virtual desktop after WM_DISPLAYCHANGE. Only the
    // parent-relative offsets changed. Preserve the layers, animation and z-order.
    POINT origin{};
    if (!desktop || !ClientToScreen(desktop, &origin))
        return;
    for (const auto& w : widgets) {
        POINT actual{};
        if (GetParent(w->window) != desktop || !ClientToScreen(w->window, &actual))
            continue;
        const POINT target = w->composed ? w->host_corner : POINT{w->frame.backdrop.left, w->frame.backdrop.top};
        if (actual.x != target.x || actual.y != target.y)
            SetWindowPos(w->window, nullptr, target.x - origin.x, target.y - origin.y, 0, 0,
                         SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
}

bool App::initialize() {
    WNDCLASSEXW type{sizeof(type)};
    const wchar_t* control_class = test ? test_control_class : studio::runtime_class;
    type.hInstance = instance;
    type.lpfnWndProc = control_proc;
    type.lpszClassName = control_class;
    type.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    if (!studio::set_app_icons(type, instance))
        return false;
    if (!RegisterClassExW(&type) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        return false;
    type.style = CS_DBLCLKS;
    type.lpfnWndProc = widget_proc;
    type.lpszClassName = widget_class;
    if (!RegisterClassExW(&type) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        return false;
    control = CreateWindowExW(WS_EX_TOOLWINDOW, control_class, L"Widget Runtime", WS_POPUP, 0, 0, 0, 0,
                              nullptr, nullptr, instance, this);
    if (!control)
        return false;
    if (!test) {
        set_desktop(desktop_host());
        add_tray();
    }
    reload();
    return true;
}
studio::LoadOptions App::load_options() const {
    studio::LoadOptions options;
    for (const auto& widget : widgets)
        options.remember(widget->space);
    return options;
}
void App::reload() {
    // OLE, Shell menus and file operations dispatch nested window messages.
    if (reloading || std::any_of(widgets.begin(), widgets.end(), [](const auto& w) {
            return w->busy || w->pressed || w->target.active() || w->edit;
        })) {
        SetTimer(control, 4, 150, nullptr);
        return;
    }
    KillTimer(control, 4);
    reloading = true;
    grids.clear();
    const auto previous_size = desktop_size;
    const auto previous_count = space_count;
    studio::Spaces loaded;
    if (!test) {
        desktop_size = studio::desktop_icon_size();
        std::error_code ec;
        const auto config = studio::config_path();
        if (std::filesystem::exists(config, ec)) {
            bool ok = false;
            auto options = load_options();
            options.visible_only = true;
            loaded = studio::load_spaces(config, &ok, options);
            if (!ok) {
                reloading = false;
                return;
            }
        } else if (ec) {
            reloading = false;
            return;
        }
    }
    if (!test)
        monitors.refresh(control, loaded);
    auto& next = test ? spaces : loaded;
    const auto temporary_count = std::ranges::count_if(next, [](const auto& s) { return !s.monitor_profile.empty(); });
    space_count = next.size() - temporary_count;
    const auto desktops = test ? studio::Desktops{} : studio::desktop_paths();
    auto old = std::move(widgets);
    widgets.clear();
    std::unordered_map<std::wstring_view, size_t> by_id;
    for (size_t i = 0; i < old.size(); ++i)
        by_id.emplace(old[i]->space.id, i);
    for (size_t i = 0; i < next.size(); ++i) {
        auto& value = next[i];
        if (!value.visible)
            continue;
        const auto& folder = value.desktop_folder;
        if (!folder.empty() && (!desktops.contains(folder) || !studio::ensure_folder(value)))
            continue;
        const auto found = by_id.find(value.id);
        if (found != by_id.end()) {
            auto& current = old[found->second];
            if (current && IsWindow(current->window) && GetParent(current->window) == desktop &&
                current->matches(value)) {
                const bool reflow =
                    current->automatic && (current->index != i || previous_count != space_count);
                current->index = i;
                if (reflow)
                    current->reflow();
                if (reflow || (previous_size != desktop_size && value.icon_mode == studio::IconMode::Desktop))
                    current->render();
                widgets.push_back(std::move(current));
                continue;
            }
        }
        auto widget = std::make_unique<Widget>(*this, test ? studio::Space(value) : std::move(value), i);
        if (found != by_id.end()) {
            const auto& prior = old[found->second];
            if (prior && prior->saved_center.x == widget->saved_center.x &&
                prior->saved_center.y == widget->saved_center.y)
                widget->display = prior->display;
        }
        if (!widget->create()) {
            if (!desktop || test)
                continue;
            widgets.clear();
            widget.reset();
            old.clear();
            set_desktop(nullptr);
            reloading = false;
            reload();
            return;
        }
        widgets.push_back(std::move(widget));
    }
    old.clear();
    if (!test)
        monitors.published(temporary_count == std::ranges::count_if(widgets, [](const auto& w) {
            return !w->space.monitor_profile.empty() && IsWindowVisible(w->window);
        }));
    reloading = false;
}
void App::add_tray() {
    NOTIFYICONDATAW icon{sizeof(icon)};
    icon.hWnd = control;
    icon.uID = 1;
    icon.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    icon.uCallbackMessage = tray_message;
    icon.hIcon = studio::app_icon(instance, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON));
    wcscpy_s(icon.szTip, studio::ui::tray_tip());
    tray = Shell_NotifyIconW(NIM_ADD, &icon) != FALSE;
}
void App::menu(POINT point) {
    HMENU menu = CreatePopupMenu();
    AppendMenuW(menu, MF_STRING, menu_studio, studio::ui::open_studio());
    AppendMenuW(menu, MF_STRING, menu_exit, studio::ui::quit());
    SetForegroundWindow(control);
    const UINT command = static_cast<UINT>(
        TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, point.x, point.y, 0, control, nullptr));
    DestroyMenu(menu);
    PostMessageW(control, WM_NULL, 0, 0);
    if (command == menu_studio && !test)
        studio::launch_peer(false);
    if (command == menu_exit)
        PostMessageW(control, WM_CLOSE, 0, 0);
}
LRESULT CALLBACK widget_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    Widget* widget = reinterpret_cast<Widget*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        widget = static_cast<Widget*>(reinterpret_cast<CREATESTRUCTW*>(lparam)->lpCreateParams);
        widget->window = window;
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(widget));
    }
    return widget ? widget->message(message, wparam, lparam)
                  : DefWindowProcW(window, message, wparam, lparam);
}
LRESULT CALLBACK control_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    App* app = reinterpret_cast<App*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        app = static_cast<App*>(reinterpret_cast<CREATESTRUCTW*>(lparam)->lpCreateParams);
        app->control = window;
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(app));
    }
    if (app) {
        if (message == studio::ui::language_message) {
            studio::ui::use_language(wparam != 0);
            app->monitors.schedule(false);
            if (app->tray) {
                NOTIFYICONDATAW icon{sizeof(icon)};
                icon.hWnd = window;
                icon.uID = 1;
                icon.uFlags = NIF_TIP;
                wcscpy_s(icon.szTip, studio::ui::tray_tip());
                Shell_NotifyIconW(NIM_MODIFY, &icon);
            }
            for (const auto& widget : app->widgets)
                if (widget->frame.progress > 0)
                    widget->render();
            return 0;
        }
        if ((message == WM_DEVICECHANGE && wparam == DBT_DEVNODES_CHANGED) ||
            (message == WM_POWERBROADCAST && wparam == PBT_APMRESUMEAUTOMATIC)) {
            app->monitors.schedule(true);
            return TRUE;
        }
        if (message == WM_COPYDATA && !app->test && lparam) {
            auto command = studio::monitors::decode(*reinterpret_cast<const COPYDATASTRUCT*>(lparam));
            return command && app->monitors.enqueue(std::move(*command));
        }
        if (message == studio::monitors::shell_change) {
            studio::FolderWatch::receive(wparam, lparam);
            app->monitors.schedule(false);
            return 0;
        }
        if (message == studio::monitors::item_moved) {
            MSG queued{};
            while (PeekMessageW(&queued, window, message, message, PM_REMOVE)) {}
            app->monitors.schedule(false, true);
            return 0;
        }
        if (message == WM_TIMER && wparam == studio::monitors::reconcile_timer) {
            KillTimer(window, studio::monitors::reconcile_timer);
            app->reload();
            return 0;
        }
        if (message == studio::reload_message || (message == WM_TIMER && wparam == 4)) {
            app->reload();
            return 0;
        }
        if (message == studio::raise_message) {
            if (!app->test)
                studio::launch_peer(false);
            return 0;
        }
        if (message == app->taskbar_created && !app->test) {
            app->set_desktop(desktop_host());
            app->monitors.schedule(true);
            app->add_tray();
            app->reload();
            return 0;
        }
        if (message == tray_message) {
            if (lparam == WM_LBUTTONDBLCLK && !app->test)
                studio::launch_peer(false);
            if (lparam == WM_RBUTTONUP || lparam == WM_CONTEXTMENU) {
                POINT point{};
                GetCursorPos(&point);
                app->menu(point);
            }
            return 0;
        }
        if (message == WM_TIMER && wparam == desktop_settle_timer) {
            KillTimer(window, desktop_settle_timer);
            app->realign_children();
            return 0;
        }
        if (message == desktop_moved) {
            if (reinterpret_cast<HWND>(lparam) == app->desktop)
                app->realign_children();
            return 0;
        }
        if (message == WM_SETTINGCHANGE || message == WM_DISPLAYCHANGE) {
            if (message == WM_DISPLAYCHANGE || wparam == SPI_SETWORKAREA)
                app->monitors.schedule(true);
            // One bounded retry if the host thread did not accept the event hook.
            if (message == WM_DISPLAYCHANGE && app->desktop && !app->desktop_hook)
                SetTimer(window, desktop_settle_timer, 350, nullptr);
            app->grids.clear();
            app->renderer.reset_background();
            for (const auto& widget : app->widgets) {
                widget->reflow();
                if (message == WM_DISPLAYCHANGE)
                    widget->pacer.refresh();
                widget->render();
            }
            return 0;
        }
        if (message == WM_CLOSE) {
            PostQuitMessage(0);
            return 0;
        }
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

bool desktop_alpha(const Widget& widget) {
    BYTE alpha = 0;
    DWORD flags = 0;
    return widget.composed &&
           (GetWindowLongPtrW(widget.window, GWL_EXSTYLE) & WS_EX_NOREDIRECTIONBITMAP) &&
           GetLayeredWindowAttributes(widget.window, nullptr, &alpha, &flags) &&
           flags == LWA_ALPHA && alpha == 255;
}

// Both the test host and Explorer use actual sibling HWNDs. The last created space
// initially covers the first one when their silhouettes intersect.
int test_space_order(App& app) {
    app.spaces.clear();
    app.spaces.resize(2);
    app.spaces[0].x = 400;
    app.spaces[0].y = 380;
    app.spaces[1].x = 570;
    app.spaces[1].y = 380;
    app.spaces[1].position_locked = app.spaces[1].open_on_click = true;
    app.reload();
    if (app.widgets.size() != 2)
        return 123;
    const auto above = [&](size_t index) {
        return GetWindow(app.widgets[index]->window, GW_HWNDNEXT) == app.widgets[1 - index]->window;
    };
    auto& first = *app.widgets[0];
    const POINT center{first.frame.side / 2, first.frame.side / 2};
    first.enter(center);
    for (int step = 0; step < 12; ++step) {
        first.advance(.08);
        if (!above(0))
            return 124;
    }
    const HWND original = first.window;
    const unsigned frames = first.frames;
    // Applying a change in Studio recreates only the collapsed neighbor.
    for (bool locked : {false, true}) {
        app.spaces[1].position_locked = locked;
        app.reload();
        if (app.widgets.size() != 2 || app.widgets[0]->window != original ||
            app.widgets[0]->frames != frames || !above(0))
            return 125;
    }
    auto& second = *app.widgets[1];
    second.enter(center, true);
    second.advance(2.);
    if (!above(1) || first.frame.progress != 1)
        return 126;
    second.collapse();
    second.advance(2.);
    if (!above(0) || first.frame.progress != 1 || second.frame.progress != 0)
        return 127;
    return 0;
}

int test_monitor_windows(App& app) {
    using namespace studio::monitors;
    Screen laptop{L"main", L"Main", 1, true, {}, 144};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &laptop.work, 0);
    Profile a{{L"side", L"Test", 2, false, {0, 0, 1920, 1080}}, {},
              {{L"1", L"Item", L"", {660, 540}, {90, 90}}}, true};
    auto b = a;
    b.source = {L"v", L"Vertical", 3, false, {0, 0, 1080, 1920}};
    Settings options;
    options.enabled = true;
    app.spaces = temporary_spaces(options, State{{a, b}}, laptop, {});
    app.monitors.parked.emplace_back();
    app.spaces.front().items.front().path = studio::space_folder(app.monitors.parked.back()).wstring();
    app.reload();
    if (app.widgets.size() != 2)
        return 140;
    app.widgets.front()->frame.selected.set(0, true);
    if (!app.widgets.front()->selected_paths().empty())
        return 144;
    app.widgets.front()->frame.selected.reset();
    for (auto& item : app.widgets) {
        auto& w = *item;
        const auto limit = studio::Diameters::for_space(w.space).limit();
        if (!desktop_alpha(w) || w.closed_px != std::min(limit, 180) ||
            w.open_px != std::min(limit, 1200) || IsRectEmpty(&w.frame.caption) ||
            w.frame.caption.top <= w.frame.side / 2 || w.space.duration != 450)
            return 141;
        w.enter({w.frame.side / 2, w.frame.side / 2});
        w.advance(.449);
        if (w.frame.progress >= 1)
            return 142;
        w.advance(.001);
        const POINT center = w.to_screen({w.frame.side / 2, w.frame.side / 2});
        if (w.frame.progress != 1 || !PtInRect(&laptop.work, center) ||
            SendMessageW(w.window, WM_NCHITTEST, 0, MAKELPARAM(center.x, center.y)) != HTCLIENT)
            return 143;
        w.collapse();
        w.advance(1.);
    }
    return 0;
}

int test_desktop(HINSTANCE instance) {
    App app(instance, true);
    if (!app.initialize())
        return 40;
    app.set_desktop(desktop_host());
    if (!app.desktop || !app.desktop_hook)
        return 41;
    app.spaces = studio::defaults();
    auto& aligned = app.spaces.front();
    aligned.snap_to_grid = aligned.title_below = aligned.closed_title.visible = true;
    aligned.x = 130;
    aligned.y = 161;
    aligned.size = 104;
    aligned.expanded_size = 100;
    auto& gas = app.spaces.back();
    gas.style = studio::SpaceStyle::Nebula;
    gas.title_below = gas.closed_title.visible = true;
    gas.closed_title.shadow = false;
    app.reload();
    if (app.widgets.size() != app.spaces.size())
        return 42;
    const auto first_window = app.widgets.front()->window;
    app.reload();
    if (app.widgets.empty() || app.widgets.front()->window != first_window)
        return 47;
    aligned.style = studio::SpaceStyle::Nebula;
    for (size_t i = 1; i < studio::nebula_preset_ids.size(); ++i) {
        aligned.closed_nebula = static_cast<studio::NebulaPreset>(i);
        aligned.open_nebula = static_cast<studio::NebulaPreset>(6 - i);
        app.reload();
        auto& current = *app.widgets.front();
        if (current.space.closed_nebula != aligned.closed_nebula ||
            current.space.open_nebula != aligned.open_nebula || !desktop_alpha(current))
            return 50;
    }
    aligned.closed_nebula = aligned.open_nebula = studio::NebulaPreset::Classic;
    for (auto style : {studio::SpaceStyle::Nebula, studio::SpaceStyle::Nova,
                       studio::SpaceStyle::Eclipse, studio::SpaceStyle::Drop}) {
        aligned.style = style;
        app.reload();
        if (app.widgets.front()->space.id != aligned.id || app.widgets.front()->space.style != style ||
            !desktop_alpha(*app.widgets.front()) || IsRectEmpty(&app.widgets.front()->frame.caption))
            return 49;
    }
    // Displace only our hidden child windows. Never move Explorer itself.
    for (const auto& w : app.widgets)
        if (!SetWindowPos(w->window, nullptr, -100, -100, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE))
            return 51;
    SendMessageW(app.control, desktop_moved, 0, reinterpret_cast<LPARAM>(app.desktop));
    for (auto& widget : app.widgets) {
        RECT r{};
        if (IsWindowVisible(widget->window) || GetParent(widget->window) != app.desktop ||
            !GetWindowRect(widget->window, &r) ||
            r.left + widget->visual_origin.x != widget->frame.backdrop.left ||
            r.top + widget->visual_origin.y != widget->frame.backdrop.top)
            return 43;
        if (!desktop_alpha(*widget) || (widget->space.title_below && IsRectEmpty(&widget->frame.caption)))
            return 48;
        // Check real Explorer child window registration without creating a user folder.
        if (widget->space.snap_to_grid) {
            const auto grid = studio::desktop_grid(widget->work_area, GetDpiForWindow(widget->window));
            const auto point = studio::bottom_point(widget->rest_frame);
            if (grid.step.x <= 0 || grid.step.y <= 0 ||
                (widget->frame.backdrop.left + point.x - grid.origin.x) % grid.step.x ||
                (widget->frame.backdrop.top + point.y - grid.origin.y) % grid.step.y)
                return 46;
        }
        if (!widget->target.attach(widget->window, []() -> studio::Space* { return nullptr; }, [] {}))
            return 45;
        widget->enter({widget->frame.side / 2, widget->frame.side / 2});
        widget->advance(2.);
        if (!desktop_alpha(*widget) || widget->frames < 3 || widget->timer)
            return 44;
    }
    if (int result = test_monitor_windows(app))
        return result;
    return test_space_order(app);
}

// Use the hidden test host in place of Explorer. A display to the left and
// above the primary disappears after the runtime receives WM_DISPLAYCHANGE.
int test_desktop_origin(App& app) {
    if (app.desktop != app.control || app.widgets.size() != 2)
        return 128;
    const auto writes = app.writes;
    const auto move_host = [&](int x, int y) {
        return SetWindowPos(app.control, nullptr, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    };
    if (!move_host(-1920, -360))
        return 129;
    SendMessageW(app.control, WM_DISPLAYCHANGE, 32, 0);
    auto& open = *app.widgets[0];
    auto& closed = *app.widgets[1];
    const auto aligned = [](const Widget& w) {
        POINT p = w.to_client({w.frame.side / 2, w.frame.side / 2});
        const POINT center = w.to_screen({w.frame.side / 2, w.frame.side / 2});
        return ClientToScreen(w.window, &p) && p.x == center.x && p.y == center.y &&
               SendMessageW(w.window, WM_NCHITTEST, 0, MAKELPARAM(p.x, p.y)) == HTCLIENT;
    };
    if (!aligned(open) || !aligned(closed))
        return 130;
    const RECT before_open = open.frame.backdrop, before_closed = closed.frame.backdrop;
    const auto open_frames = open.frames, closed_frames = closed.frames;
    if (!move_host(0, 0) || aligned(open) || aligned(closed))
        return 131;
    // Hidden windows do not always emit accessibility events automatically.
    NotifyWinEvent(EVENT_OBJECT_LOCATIONCHANGE, app.control, OBJID_WINDOW, CHILDID_SELF);
    const auto deadline = GetTickCount64() + 1000;
    while ((!aligned(open) || !aligned(closed)) && GetTickCount64() < deadline) {
        MsgWaitForMultipleObjectsEx(0, nullptr, 20, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        MSG msg{};
        while (PeekMessageW(&msg, app.control, WM_APP, 0xbfff, PM_REMOVE))
            DispatchMessageW(&msg);
    }
    if (!aligned(open) || !aligned(closed))
        return 132;
    if (!EqualRect(&before_open, &open.frame.backdrop) || !EqualRect(&before_closed, &closed.frame.backdrop) ||
        GetWindow(open.window, GW_HWNDNEXT) != closed.window || app.writes != writes ||
        open.frames != open_frames || closed.frames != closed_frames)
        return 133;
    return 0;
}

int test_resolution_change(App& app) {
    const auto writes = app.writes;
    const HWND open = app.widgets[0]->window, closed = app.widgets[1]->window;
    const RECT original_open = app.widgets[0]->frame.backdrop, original_closed = app.widgets[1]->frame.backdrop;
    // Keep an expanded window and its locked neighbor alive through repeated
    // resolution, DPI and work-area changes, including an unchanged Studio Apply.
    for (UINT dpi : {144u, 96u, 192u}) {
        const studio::Diameters smaller{{0, 24, 480, 344}, dpi};
        for (size_t i = 0; i < app.widgets.size(); ++i) {
            auto& w = *app.widgets[i];
            w.place_on(smaller, w.saved_center);
            w.render();
            POINT center = w.to_client({w.frame.side / 2, w.frame.side / 2});
            if (!ClientToScreen(w.window, &center) || !PtInRect(&smaller.work, center) ||
                w.open_px != smaller.limit() || w.monitor_scale != dpi / 96.f ||
                SendMessageW(w.window, WM_NCHITTEST, 0, MAKELPARAM(center.x, center.y)) != HTCLIENT ||
                !w.matches(app.spaces[i]))
                return 134;
        }
        app.reload();
        if (app.widgets.size() != 2 || app.widgets[0]->window != open || app.widgets[1]->window != closed)
            return 135;
        SendMessageW(app.control, WM_DISPLAYCHANGE, 32, 0);
        SendMessageW(closed, WM_DPICHANGED_AFTERPARENT, 0, 0);
        SendMessageW(app.control, WM_SETTINGCHANGE, SPI_SETWORKAREA, 0);
        if (!EqualRect(&original_open, &app.widgets[0]->frame.backdrop) ||
            !EqualRect(&original_closed, &app.widgets[1]->frame.backdrop) ||
            app.widgets[0]->frame.progress != 1 || app.widgets[1]->frame.progress != 0 || app.writes != writes)
            return 136;
    }
    DisplayAnchor left;
    left.initial.rcMonitor = {-1920, -180, 0, 900};
    const auto translated = left.translate({-1720, 40}, {-1280, 0, 0, 720});
    const auto at_edge = left.translate({-1, 720}, {-1280, 0, 0, 720});
    if (translated.x != -1080 || translated.y != 220 || at_edge.x != -1 || at_edge.y != 719)
        return 137;
    return 0;
}

int test_runtime(HINSTANCE instance) {
    App app(instance, true);
    studio::Space space;
    space.name = L"Runtime test";
    space.items = {{L"Sample", L"", 0}};
    app.spaces = {space, space};
    if (!app.initialize() || app.widgets.size() != 2 || app.tray || app.desktop)
        return 1;
    const auto auto_layout = app.widgets[0]->frame.backdrop;
    app.widgets[0]->place_on({{0, 0, 640, 480}, 96}, {-1, -1});
    if (app.widgets[0]->space.x != 180 || app.widgets[0]->space.y != 240)
        return 138;
    SendMessageW(app.control, WM_DISPLAYCHANGE, 32, 0);
    if (!EqualRect(&auto_layout, &app.widgets[0]->frame.backdrop))
        return 139;
    Widget& widget = *app.widgets[0];
    Widget& other = *app.widgets[1];
    for (HWND window : {app.control, widget.window, other.window})
        if (!GetClassLongPtrW(window, GCLP_HICON) || !GetClassLongPtrW(window, GCLP_HICONSM))
            return 46;
    const auto saved_space = widget.space;
    SendMessageW(app.control, studio::ui::language_message, 1, 0);
    if (!studio::ui::english || widget.space != saved_space || app.writes || app.tray)
        return 63;
    SendMessageW(app.control, studio::ui::language_message, 0, 0);
    if (studio::ui::english || widget.space != saved_space || app.writes)
        return 64;
    const unsigned idle_frames = widget.frames;
    if (!idle_frames || !other.frames || IsWindowVisible(widget.window))
        return 11;
    HRGN bounds_region = CreateRectRgn(0, 0, 0, 0);
    const bool region_ok = GetWindowRgn(widget.window, bounds_region) != ERROR &&
                           !PtInRegion(bounds_region, 1, 1) &&
                           PtInRegion(bounds_region, widget.frame.side / 2, widget.frame.side / 2);
    DeleteObject(bounds_region);
    if (!region_ok || !(GetWindowLongPtrW(widget.window, GWL_EXSTYLE) & WS_EX_NOREDIRECTIONBITMAP))
        return 16;
    SendMessageW(widget.window, WM_TIMER, animation_timer, 0);
    if (widget.timer || widget.frames != idle_frames)
        return 2;
    const LPARAM center = MAKELPARAM(widget.frame.side / 2, widget.frame.side / 2);
    // Each click-operated space stays open independently of focus and pointer travel.
    {
        const auto click = [](Widget& w, LPARAM at) {
            SendMessageW(w.window, WM_LBUTTONDOWN, MK_LBUTTON, at);
            SendMessageW(w.window, WM_LBUTTONUP, 0, at);
            w.advance(2.);
        };
        if (!widget.toggle_behavior(menu_open_on_click) || !other.toggle_behavior(menu_open_on_click) ||
            !widget.toggle_behavior(menu_lock_position) || !app.spaces[0].position_locked ||
            app.spaces[1].position_locked || !app.spaces[0].open_on_click || !app.spaces[1].open_on_click)
            return 119;
        const POINT savedPoint{widget.space.x, widget.space.y};
        SendMessageW(widget.window, WM_MOUSEMOVE, 0, center);
        if (widget.open_requested || widget.timer)
            return 112;
        const auto drag = [&](LPARAM at) {
            SendMessageW(widget.window, WM_LBUTTONDOWN, MK_LBUTTON, at);
            SendMessageW(widget.window, WM_MOUSEMOVE, MK_LBUTTON,
                         MAKELPARAM(GET_X_LPARAM(at) + 35, GET_Y_LPARAM(at) + 10));
            SendMessageW(widget.window, WM_LBUTTONUP, 0, at);
        };
        drag(center);
        if (widget.open_requested || widget.space.x != savedPoint.x || widget.space.y != savedPoint.y)
            return 113;
        click(widget, center);
        SendMessageW(widget.window, WM_MOUSELEAVE, 0, 0);
        SendMessageW(widget.window, WM_TIMER, leave_timer, 0);
        click(other, center);
        widget.advance(2.);
        if (widget.grace || widget.motion.progress() != 1 || other.motion.progress() != 1)
            return 114;
        click(widget, center);
        if (!widget.frame.selected.any() || !widget.open_requested || !other.open_requested)
            return 115;
        const LPARAM rim = MAKELPARAM(widget.frame.side / 2, widget.frame.side / 8);
        drag(rim);
        if (!widget.open_requested || widget.space.x != savedPoint.x || widget.space.y != savedPoint.y)
            return 116;
        click(widget, rim);
        if (widget.motion.progress() != 0 || other.motion.progress() != 1)
            return 117;
        click(other, rim);
        if (other.motion.progress() != 0)
            return 118;
        if (!widget.toggle_behavior(menu_lock_position) || !widget.toggle_behavior(menu_open_on_click) ||
            !other.toggle_behavior(menu_open_on_click))
            return 120;
    }
    const unsigned other_frames = other.frames;
    SendMessageW(widget.window, WM_MOUSEMOVE, 0, center);
    if (!widget.timer || !widget.open_requested)
        return 3;
    widget.advance(0.3);
    const double mid = widget.motion.progress();
    SendMessageW(widget.window, WM_MOUSELEAVE, 0, 0);
    if (!widget.grace)
        return 4;
    SendMessageW(widget.window, WM_MOUSEMOVE, 0, center);
    if (widget.grace || widget.motion.progress() != mid)
        return 5;
    SendMessageW(widget.window, WM_MOUSELEAVE, 0, 0);
    SendMessageW(widget.window, WM_TIMER, leave_timer, 0);
    widget.advance(0.1);
    if (widget.motion.progress() >= mid)
        return 6;
    SendMessageW(widget.window, WM_MOUSEMOVE, 0, center);
    widget.advance(2.0);
    if (widget.motion.progress() != 1.0 || widget.timer || widget.grace)
        return 7;
    const unsigned open_frames = widget.frames;
    SendMessageW(widget.window, WM_MOUSEMOVE, 0, center);
    SendMessageW(widget.window, WM_TIMER, animation_timer, 0);
    if (widget.frames != open_frames || other.frames != other_frames || other.timer)
        return 8;
    if (!(GetClassLongPtrW(widget.window, GCL_STYLE) & CS_DBLCLKS))
        return 50;
    // Find a registered native tool on this thread without moving the real pointer.
    const auto registered_tip = [&]() {
        TOOLINFOW tool{sizeof(tool)};
        wchar_t label[512]{};
        tool.lpszText = label;
        tool.hwnd = widget.window;
        tool.uId = 1;
        HWND tip = nullptr;
        while ((tip = FindWindowExW(nullptr, tip, TOOLTIPS_CLASSW, nullptr))) {
            if (GetWindowThreadProcessId(tip, nullptr) == GetCurrentThreadId() &&
                SendMessageW(tip, TTM_GETTOOLINFOW, 0, reinterpret_cast<LPARAM>(&tool)))
                return tip;
        }
        return static_cast<HWND>(nullptr);
    };
    if (registered_tip())
        return 90;
    const auto sample_item = widget.space.items[0];
    widget.space.items[0] = {L"Long & unabridged document name.txt",
                             L"C:\\Sample\\Long & unabridged document name.txt", -1};
    SendMessageW(widget.window, WM_MOUSEMOVE, 0, center);
    if (!registered_tip() || widget.frame.selected.any() || widget.frames != open_frames)
        return 91;
    SendMessageW(widget.window, WM_MOUSELEAVE, 0, 0);
    if (registered_tip())
        return 92;
    SendMessageW(widget.window, WM_MOUSEMOVE, 0, center);
    SendMessageW(widget.window, WM_MOUSEWHEEL, MAKEWPARAM(0, -WHEEL_DELTA), 0);
    if (registered_tip())
        return 93;
    widget.space.items[0] = sample_item;
    SendMessageW(widget.window, WM_LBUTTONDOWN, MK_LBUTTON, center);
    SendMessageW(widget.window, WM_LBUTTONUP, 0, center);
    if (!widget.frame.selected[0] || widget.activations || other.frame.selected.any())
        return 51;
    SendMessageW(widget.window, WM_LBUTTONDBLCLK, MK_LBUTTON, center);
    SendMessageW(widget.window, WM_LBUTTONUP, 0, center);
    if (widget.activations != 1)
        return 52;
    SendMessageW(widget.window, WM_KEYDOWN, VK_RETURN, 0);
    if (widget.activations != 2)
        return 53;
    SendMessageW(widget.window, WM_KEYDOWN, VK_ESCAPE, 0);
    if (widget.frame.selected.any())
        return 54;
    widget.space.items.resize(85, widget.space.items.front());
    widget.render();
    POINT mouse{widget.frame.side / 2, widget.frame.side / 2};
    ClientToScreen(widget.window, &mouse);
    SendMessageW(widget.window, WM_MOUSEWHEEL, MAKEWPARAM(0, -WHEEL_DELTA), MAKELPARAM(mouse.x, mouse.y));
    if (widget.frame.row != 1 || widget.timer)
        return 60;
    widget.key(VK_END, false, false, false);
    if (widget.frame.row != widget.frame.overflow(85) || !widget.frame.selected[84])
        return 61;
    widget.key(VK_HOME, false, false, false);
    if (widget.frame.row != 0 || !widget.frame.selected[0])
        return 62;
    widget.space.items.resize(1);
    widget.selection.reset(widget.frame);
    // Reproduce the recording: dragging a shortcut left stays local.
    widget.space.items = {{L"Game", L"C:\\Sample\\Game.url", -1}};
    app.spaces[0].items = widget.space.items;
    widget.render();
    const auto left = MAKELPARAM(widget.frame.side * 3 / 10, widget.frame.side / 2);
    SendMessageW(widget.window, WM_LBUTTONDOWN, MK_LBUTTON, center);
    SendMessageW(widget.window, WM_MOUSEMOVE, MK_LBUTTON, left);
    if (!widget.pressed || widget.moving || widget.marquee)
        return 71;
    SendMessageW(widget.window, WM_LBUTTONUP, 0, left);
    const POINT moved{GET_X_LPARAM(left), GET_Y_LPARAM(left)};
    if (studio::item_at(widget.space, widget.frame, moved) != 0 ||
        studio::item_at(widget.space, widget.frame, {widget.frame.side / 2, widget.frame.side / 2}) != -1 ||
        widget.space.items != app.spaces[0].items || widget.space.items.size() != 1 ||
        widget.space.items.front().path != L"C:\\Sample\\Game.url" || widget.activations != 2)
        return 72;
    const auto arranged = widget.space.items;
    SendMessageW(widget.window, WM_LBUTTONDOWN, MK_LBUTTON, left);
    SendMessageW(widget.window, WM_MOUSEMOVE, MK_LBUTTON, center);
    SendMessageW(widget.window, WM_KEYDOWN, VK_ESCAPE, 0);
    SendMessageW(widget.window, WM_LBUTTONUP, 0, center);
    if (widget.space.items != arranged || widget.pressed)
        return 73;
    SendMessageW(widget.window, WM_LBUTTONDOWN, MK_LBUTTON, left);
    SendMessageW(widget.window, WM_MOUSEMOVE, MK_LBUTTON, center);
    SendMessageW(widget.window, WM_CANCELMODE, 0, 0);
    if (widget.space.items != arranged || widget.pressed || widget.arranging)
        return 79;
    // A native drag that exits and re-enters must bypass the folder even on DragEnter.
    bool routed_to_shell = false;
    if (!widget.target.attach(
            widget.window,
            [&]() -> studio::Space* {
                routed_to_shell = true;
                return nullptr;
            },
            [] {}))
        return 74;
    wchar_t exe[MAX_PATH]{};
    if (!GetModuleFileNameW(nullptr, exe, MAX_PATH))
        return 75;
    auto object = studio::shell::data_object({exe});
    if (!object)
        return 76;
    POINT screen = moved;
    ClientToScreen(widget.window, &screen);
    DWORD effect = DROPEFFECT_COPY | DROPEFFECT_MOVE;
    auto returned = widget.target.run_drag([&](IDropTarget& source) {
        const POINTL p{screen.x, screen.y};
        source.DragEnter(object.Get(), MK_LBUTTON, p, &effect);
        source.DragLeave();
        source.DragEnter(object.Get(), MK_LBUTTON, p, &effect);
        source.Drop(object.Get(), 0, p, &effect);
    });
    widget.target.detach();
    if (routed_to_shell || effect != DROPEFFECT_NONE || !returned || returned->x != moved.x ||
        returned->y != moved.y)
        return 77;

    widget.space.items.clear();
    for (int i = 0; i < 7; ++i)
        widget.space.items.push_back(
            {std::to_wstring(i), L"C:\\Sample\\" + std::to_wstring(i) + L".lnk", -1});
    app.spaces[0].items = widget.space.items;
    widget.render();
    auto cell = [&](int i) {
        const auto v = studio::water::slot(widget.frame, 7, i);
        return MAKELPARAM(std::lround(widget.frame.position(v.x)), std::lround(widget.frame.position(v.y)));
    };
    // Locking the widget must not lock file rearrangement.
    if (!widget.toggle_behavior(menu_lock_position))
        return 121;
    const auto from = cell(0), to = cell(1);
    SendMessageW(widget.window, WM_LBUTTONDOWN, MK_LBUTTON, from);
    SendMessageW(widget.window, WM_MOUSEMOVE, MK_LBUTTON, to);
    SendMessageW(widget.window, WM_LBUTTONUP, 0, to);
    if (widget.space.items[1].name != L"0" || widget.space.items[0].name != L"1" ||
        !widget.frame.selected[1] || widget.space.items != app.spaces[0].items)
        return 78;
    if (!widget.toggle_behavior(menu_lock_position))
        return 122;
    if (!widget.order(menu_order + static_cast<UINT>(studio::SortBy::Name)) ||
        widget.space.items.front().name != L"0" || !widget.order(menu_descending) ||
        widget.space.items.front().name != L"6" || !app.spaces[0].descending || !widget.order(menu_order) ||
        !app.spaces[0].items.front().placement.ordered)
        return 81;
    studio::Selection selection;
    studio::Frame sample{800, 1.f};
    selection.select(sample, 1);
    selection.select(sample, 4, true);
    if (sample.selected.count() != 2 || !sample.selected[1] || !sample.selected[4])
        return 55;
    selection.select(sample, 7, false, true);
    if (sample.selected.count() != 4 || !sample.selected[4] || !sample.selected[7])
        return 56;
    selection.navigate(sample, VK_UP, 9, false, false);
    if (sample.selected.count() != 1 || !sample.selected[4])
        return 57;
    selection.rectangle(sample, 9, {140, 180}, {475, 300});
    if (sample.selected.count() != 2 || !sample.selected[0] || !sample.selected[1])
        return 58;
    selection.all(sample, 9);
    if (sample.selected.count() != 9)
        return 59;
    RECT bounds{};
    GetWindowRect(widget.window, &bounds);
    const LRESULT outside =
        SendMessageW(widget.window, WM_NCHITTEST, 0, MAKELPARAM(bounds.left + 1, bounds.top + 1));
    if (outside != HTTRANSPARENT)
        return 9;
    SendMessageW(widget.window, WM_MOUSELEAVE, 0, 0);
    SendMessageW(widget.window, WM_TIMER, leave_timer, 0);
    widget.advance(2.0);
    if (widget.timer || widget.motion.progress() != 0.0 || app.writes)
        return 10;
    const auto handle = studio::anchor_point(widget.frame);
    const auto grip = MAKELPARAM(handle.x, handle.y);
    SendMessageW(widget.window, WM_MOUSEMOVE, 0, grip);
    if (widget.timer || widget.open_requested || !studio::inside(widget.frame, handle))
        return 25;
    const POINT old_center{widget.space.x, widget.space.y};
    app.spaces[0].tint = 4; // Simulate an editor update arriving during a drag.
    SendMessageW(widget.window, WM_LBUTTONDOWN, MK_LBUTTON, grip);
    SendMessageW(widget.window, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(handle.x + 30, handle.y + 20));
    if (!widget.moving || widget.motion.progress() != 0.)
        return 26;
    SendMessageW(widget.window, WM_LBUTTONUP, 0, center);
    if (widget.space.x != old_center.x + 30 || widget.space.y != old_center.y + 20)
        return 12;
    if (app.spaces[0].x != widget.space.x || app.spaces[0].y != widget.space.y || app.spaces[0].tint != 4 ||
        app.writes)
        return 13;
    widget.space.x = widget.work_area.left;
    widget.space.y = widget.work_area.top;
    widget.place();
    const POINT saved{widget.space.x, widget.space.y};
    const auto anchor = widget.frame.backdrop;
    widget.enter({widget.frame.side / 2, widget.frame.side / 2});
    widget.advance(2.);
    if (widget.frame.backdrop.top <= anchor.top || widget.frame.backdrop.left <= anchor.left ||
        widget.space.x != saved.x || widget.space.y != saved.y)
        return 27;
    widget.leave();
    SendMessageW(widget.window, WM_TIMER, leave_timer, 0);
    widget.advance(2.);
    if (!EqualRect(&anchor, &widget.frame.backdrop) || widget.timer)
        return 28;
    widget.space.title_below = widget.space.closed_title.visible = true;
    widget.space.expanded_size = widget.space.size;
    if (!widget.toggle_grid() || !app.spaces[0].snap_to_grid || app.spaces[0].tint != 4)
        return 94;
    const auto& box = widget.frame.caption;
    POINT caption{widget.frame.backdrop.left + (box.left + box.right) / 2,
                  widget.frame.backdrop.top + box.top + 2};
    ScreenToClient(widget.window, &caption);
    HRGN clip = CreateRectRgn(0, 0, 0, 0);
    const bool included = !IsRectEmpty(&box) && box.bottom <= widget.frame.side &&
                          GetWindowRgn(widget.window, clip) != ERROR &&
                          PtInRegion(clip, caption.x, caption.y);
    DeleteObject(clip);
    if (!included || studio::inside(widget.frame, {widget.frame.side / 2, box.top + 2}))
        return 95;
    const auto snapped = widget.frame.backdrop;
    widget.enter({widget.frame.side / 2, widget.frame.side / 2});
    widget.advance(2.);
    if (!IsRectEmpty(&widget.frame.caption))
        return 96;
    widget.leave();
    SendMessageW(widget.window, WM_TIMER, leave_timer, 0);
    widget.advance(2.);
    if (!EqualRect(&snapped, &widget.frame.backdrop))
        return 97;
    widget.space.x += 3;
    widget.space.y += 3;
    widget.save_position();
    if (!EqualRect(&snapped, &widget.frame.backdrop) || !widget.toggle_grid() || app.spaces[0].snap_to_grid)
        return 98;
    studio::SpaceSettings nebula;
    for (auto style : {studio::SpaceStyle::Nebula, studio::SpaceStyle::Nova,
                       studio::SpaceStyle::Eclipse}) {
        nebula.style = style;
        nebula.visible = true;
        if (!needs_nebula_flow(nebula, 1.0, true) || needs_nebula_flow(nebula, 0.0, true) ||
            needs_nebula_flow(nebula, 1.0, false))
            return 99;
        nebula.ripple = false;
        if (needs_nebula_flow(nebula, 1.0, true))
            return 100;
        nebula.ripple = true;
        nebula.blur = 0;
        if (needs_nebula_flow(nebula, 1.0, true))
            return 104;
        nebula.blur = 18;
        nebula.visible = false;
        if (needs_nebula_flow(nebula, 1.0, true))
            return 102;
    }
    nebula.style = studio::SpaceStyle::Drop;
    nebula.visible = true;
    if (needs_nebula_flow(nebula, 1.0, true))
        return 101;
    // Hidden test windows still exercise transitions, but never schedule continuous flow.
    other.space.style = studio::SpaceStyle::Nebula;
    other.space.ripple = true;
    other.enter({other.frame.side / 2, other.frame.side / 2});
    other.advance(2.0);
    const unsigned nebula_frames = other.frames;
    const float nebula_time = other.frame.nebula_time;
    other.animate();
    other.advance(2.0);
    if (other.timer || other.frames != nebula_frames || other.frame.nebula_time != nebula_time)
        return 103;
    app.set_desktop(app.control);
    // Two Explorer siblings at the top edge, one closing while the other opens.
    {
        studio::Space eclipse;
        eclipse.style = studio::SpaceStyle::Eclipse;
        eclipse.size = 82;
        eclipse.expanded_size = 380;
        eclipse.duration = 400;
        eclipse.y = widget.work_area.top;
        eclipse.x = widget.work_area.right - 540;
        Widget closing(app, eclipse, 0);
        eclipse.x = widget.work_area.right - 116;
        Widget right(app, eclipse, 1);
        if (!closing.create() || !right.create())
            return 106;
        closing.motion.set_expanded(true);
        closing.advance(1.);
        closing.motion.set_expanded(false);
        right.motion.set_expanded(true);
        const RECT rest = right.frame.backdrop;
        RECT host{};
        GetWindowRect(right.window, &host);
        if (host.right - host.left != right.frame.side || host.bottom - host.top != right.frame.side)
            return 111;
        const HWND previous = GetWindow(right.window, GW_HWNDPREV);
        auto expanded = right.frame;
        expanded.progress = 1;
        studio::set_diameters(expanded, float(right.closed_px), float(right.open_px), &right.space,
                              right.monitor_scale);
        const POINT initialCenter{right.space.x, right.space.y};
        const POINT end = studio::fit_center(expanded, right.work_area, initialCenter);
        // 400 ms opening and 320 ms closing at 165 Hz, including the final partial step.
        constexpr int opening = 66, closing_steps = 53;
        for (int step = 0; step < opening + closing_steps; ++step) {
            if (step == opening)
                right.motion.set_expanded(false);
            const auto before = right.frames;
            closing.advance(1. / 165);
            right.advance(1. / 165);
            RECT current{};
            if (!GetWindowRect(right.window, &current) || !EqualRect(&host, &current) ||
                GetWindow(right.window, GW_HWNDPREV) != previous || !desktop_alpha(right) ||
                right.frames != before + 1)
                return 107;
            const auto& f = right.frame;
            const float t = studio::water::spread(f.progress);
            const POINT disk{f.backdrop.left + f.side / 2, f.backdrop.top + f.side / 2};
            if (std::abs(disk.x - std::lerp(float(initialCenter.x), float(end.x), t)) > 1 ||
                std::abs(disk.y - std::lerp(float(initialCenter.y), float(end.y), t)) > 1)
                return 108;
            const auto local = right.from_client({disk.x - host.left, disk.y - host.top});
            const auto region = CreateRectRgn(0, 0, 0, 0);
            const bool hit = region && GetWindowRgn(right.window, region) != ERROR &&
                             PtInRegion(region, disk.x - host.left, disk.y - host.top) &&
                             !PtInRegion(region, 1, 1);
            if (region)
                DeleteObject(region);
            if (!hit || local.x != f.side / 2 || local.y != f.side / 2 ||
                SendMessageW(right.window, WM_NCHITTEST, 0, MAKELPARAM(disk.x, disk.y)) != HTCLIENT ||
                SendMessageW(right.window, WM_NCHITTEST, 0, MAKELPARAM(host.left + 1, host.top + 1)) != HTTRANSPARENT)
                return 109;
        }
        if (!EqualRect(&rest, &right.frame.backdrop))
            return 110;
    }
    app.spaces.clear();
    app.spaces.resize(32);
    app.spaces[1].title_below = app.spaces[1].closed_title.visible = true;
    app.spaces.back().items.resize(2049, {L"Sample", L"", 0});
    app.reload();
    if (app.widgets.size() != 32)
        return 14;
    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    for (const auto& w : app.widgets) {
        if (!w->frames || GetParent(w->window) != app.control || !PtInRect(&work, {w->space.x, w->space.y}))
            return 15;
    }
    auto& last = *app.widgets.back();
    last.motion.set_expanded(true);
    last.advance(2.);
    last.key(VK_END, false, false, false);
    if (!last.frame.selected[2048] || last.frame.last(2049) != 2049)
        return 82;
    const auto unchanged = last.window;
    const auto previous_frames = last.frames;
    app.spaces[0].visible = false;
    app.spaces[1].tint = 2;
    app.reload();
    if (app.widgets.size() != 31 || app.widgets.back()->window != unchanged ||
        !app.widgets.back()->frame.selected[2048] || app.widgets.back()->frames != previous_frames ||
        app.widgets.front()->space.tint != 2)
        return 83;
    // Applying a style alone must refresh the existing desktop space.
    const auto styled_id = app.widgets.front()->space.id;
    for (auto style : {studio::SpaceStyle::Nebula, studio::SpaceStyle::Nova,
                       studio::SpaceStyle::Eclipse, studio::SpaceStyle::Drop}) {
        app.spaces[1].style = style;
        app.reload();
        if (app.widgets.size() != 31 || app.widgets.front()->space.style != style ||
            app.widgets.front()->space.id != styled_id ||
            !app.widgets.front()->frames || app.widgets.back()->window != unchanged ||
            !desktop_alpha(*app.widgets.front()) || IsRectEmpty(&app.widgets.front()->frame.caption))
            return 105;
    }
    app.spaces.clear();
    app.reload();
    if (!app.widgets.empty() || app.renderer.cache_stats().layers)
        return 84;
    if (int result = test_space_order(app))
        return result;
    if (int result = test_desktop_origin(app))
        return result;
    if (int result = test_resolution_change(app))
        return result;
    return test_monitor_windows(app);
}

unsigned long long filetime_value(const FILETIME& time) {
    ULARGE_INTEGER value{};
    value.LowPart = time.dwLowDateTime;
    value.HighPart = time.dwHighDateTime;
    return value.QuadPart;
}
int idle_test(HINSTANCE instance) {
    App app(instance, true);
    studio::Space space;
    space = studio::defaults().front();
    app.spaces = {space, space};
    if (!app.initialize() || app.widgets.size() != 2)
        return 30;
    app.widgets[1]->motion.set_expanded(true);
    app.widgets[1]->advance(2.0);
    const unsigned closed_frames = app.widgets[0]->frames, open_frames = app.widgets[1]->frames;
    FILETIME creation{}, exit{}, kernel_before{}, user_before{}, kernel_after{}, user_after{};
    PROCESS_MEMORY_COUNTERS_EX memory_before{}, memory_after{};
    memory_before.cb = sizeof(memory_before);
    memory_after.cb = sizeof(memory_after);
    GetProcessTimes(GetCurrentProcess(), &creation, &exit, &kernel_before, &user_before);
    GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory_before),
                         sizeof(memory_before));
    const ULONGLONG start = GetTickCount64();
    for (;;) {
        const ULONGLONG elapsed = GetTickCount64() - start;
        if (elapsed >= 60000)
            break;
        const DWORD wait = MsgWaitForMultipleObjectsEx(0, nullptr, static_cast<DWORD>(60000 - elapsed),
                                                       QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        if (wait == WAIT_FAILED)
            return 31;
        MSG message{};
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            if (message.message == WM_QUIT)
                return 32;
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
    }
    GetProcessTimes(GetCurrentProcess(), &creation, &exit, &kernel_after, &user_after);
    GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory_after),
                         sizeof(memory_after));
    const auto cpu_100ns = filetime_value(kernel_after) + filetime_value(user_after) -
                           filetime_value(kernel_before) - filetime_value(user_before);
    const unsigned closed_delta = app.widgets[0]->frames - closed_frames;
    const unsigned open_delta = app.widgets[1]->frames - open_frames;
    std::ostringstream report;
    report << "{\"mode\":\"hidden-native-windows\",\"duration_ms\":" << GetTickCount64() - start
           << ",\"graphics\":\"" << (app.renderer.software() ? "WARP" : "hardware") << "\""
           << ",\"dcomp\":" << (app.widgets[0]->composed && app.widgets[1]->composed)
           << ",\"cpu_ms\":" << static_cast<double>(cpu_100ns) / 10000.0
           << ",\"working_set_before\":" << memory_before.WorkingSetSize
           << ",\"working_set_after\":" << memory_after.WorkingSetSize
           << ",\"private_bytes_before\":" << memory_before.PrivateUsage
           << ",\"private_bytes_after\":" << memory_after.PrivateUsage << ",\"closed_draws\":" << closed_delta
           << ",\"open_draws\":" << open_delta << "}\n";
    const std::string text = report.str();
    DWORD written = 0;
    WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), text.data(), static_cast<DWORD>(text.size()), &written,
              nullptr);
    return closed_delta || open_delta || app.widgets[0]->timer || app.widgets[1]->timer || app.writes ? 33
                                                                                                      : 0;
}
} // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR command, int) {
    const bool test = command && std::wstring(command) == L"--test";
    const bool idle = command && std::wstring(command) == L"--idle-test";
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    const HRESULT ole = OleInitialize(nullptr);
    if (FAILED(ole))
        return 20;
    if (command && std::wstring(command) == L"--desktop-test") {
        const int result = test_desktop(instance);
        OleUninitialize();
        return result;
    }
    if (test) {
        const int result = test_runtime(instance);
        OleUninitialize();
        return result;
    }
    if (idle) {
        const int result = idle_test(instance);
        OleUninitialize();
        return result;
    }
    HANDLE mutex = CreateMutexW(nullptr, FALSE, L"Local\\WidgetStudio.Runtime.Instance");
    if (!mutex) {
        OleUninitialize();
        return 21;
    }
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        if (const HWND existing = FindWindowW(studio::runtime_class, nullptr))
            PostMessageW(existing, studio::reload_message, 0, 0);
        CloseHandle(mutex);
        OleUninitialize();
        return 0;
    }
    int result = 0;
    {
        studio::ui::use_language(studio::ui::load_language(studio::ui::language_path()));
        App app(instance, false);
        if (!app.initialize())
            result = 22;
        else {
            MSG message{};
            BOOL status;
            while ((status = GetMessageW(&message, nullptr, 0, 0)) > 0) {
                TranslateMessage(&message);
                DispatchMessageW(&message);
            }
            if (status == -1)
                result = 23;
        }
    }
    CloseHandle(mutex);
    OleUninitialize();
    return result;
}
