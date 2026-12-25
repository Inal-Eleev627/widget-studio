#include "core/spaces.hpp"
#include "graphics/drop_renderer.hpp"
#include "widgets/drop/motion.hpp"
#include <windows.h>
#include <windowsx.h>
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

namespace {
using Clock = std::chrono::steady_clock;
constexpr UINT_PTR animation_timer = 1, leave_timer = 2;
constexpr UINT tray_message = WM_APP + 20;
constexpr wchar_t widget_class[] = L"WidgetStudio.Runtime.Drop";
constexpr wchar_t test_control_class[] = L"WidgetStudio.Runtime.TestControl";
constexpr UINT menu_studio = 1, menu_exit = 2, menu_remove = 3, menu_folder = 4;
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

class DragSource final : public IDropSource {
    ULONG references_ = 1;

  public:
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** result) override {
        if (!result)
            return E_POINTER;
        *result = nullptr;
        if (id == IID_IUnknown || id == IID_IDropSource)
            *result = static_cast<IDropSource*>(this);
        if (!*result)
            return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++references_; }
    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG left = --references_;
        if (!left)
            delete this;
        return left;
    }
    HRESULT STDMETHODCALLTYPE QueryContinueDrag(BOOL escape, DWORD keys) override {
        return escape ? DRAGDROP_S_CANCEL : ((keys & MK_LBUTTON) ? S_OK : DRAGDROP_S_DROP);
    }
    HRESULT STDMETHODCALLTYPE GiveFeedback(DWORD) override { return DRAGDROP_S_USEDEFAULTCURSORS; }
};

void drag_file(const std::wstring& path) {
    if (path.empty())
        return;
    IShellItem* item = nullptr;
    if (FAILED(SHCreateItemFromParsingName(path.c_str(), nullptr, IID_PPV_ARGS(&item))))
        return;
    IDataObject* data = nullptr;
    const HRESULT bound = item->BindToHandler(nullptr, BHID_DataObject, IID_PPV_ARGS(&data));
    item->Release();
    if (FAILED(bound))
        return;
    auto* source = new DragSource;
    DWORD effect = DROPEFFECT_NONE;
    // Never advertise MOVE: removing an item is an explicit separate command.
    DoDragDrop(data, source, DROPEFFECT_COPY | DROPEFFECT_LINK, &effect);
    source->Release();
    data->Release();
}

struct DropTarget final : IDropTarget {
    ULONG references = 1;
    Widget& widget;
    bool accepted = false;
    explicit DropTarget(Widget& value) : widget(value) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** result) override {
        if (!result)
            return E_POINTER;
        *result = nullptr;
        if (id == IID_IUnknown || id == IID_IDropTarget)
            *result = static_cast<IDropTarget*>(this);
        if (!*result)
            return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++references; }
    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG left = --references;
        if (!left)
            delete this;
        return left;
    }
    HRESULT STDMETHODCALLTYPE DragEnter(IDataObject*, DWORD, POINTL, DWORD*) override;
    HRESULT STDMETHODCALLTYPE DragOver(DWORD, POINTL, DWORD*) override;
    HRESULT STDMETHODCALLTYPE DragLeave() override;
    HRESULT STDMETHODCALLTYPE Drop(IDataObject*, DWORD, POINTL, DWORD*) override;
};

struct Widget {
    App& app;
    studio::Space space;
    size_t index;
    HWND window = nullptr;
    DropTarget* target = nullptr;
    studio::drop::Motion motion;
    studio::Frame frame;
    Clock::time_point last_tick = Clock::now();
    float ripple = 1.0F;
    bool timer = false, grace = false, tracking = false, hovered = false;
    bool composed = true;
    bool pressed = false, moving = false;
    int pressed_item = -1;
    POINT press_screen{}, origin{};
    unsigned frames = 0;
    Widget(App& owner, studio::Space value, size_t position);
    ~Widget();
    bool create();
    void place();
    void render();
    void enter(POINT point);
    void leave();
    void animate();
    void advance(double elapsed);
    void pointer_move(POINT point, WPARAM keys);
    void context(POINT point);
    void save_position();
    void dropped(HDROP files);
    LRESULT message(UINT, WPARAM, LPARAM);
};

struct App {
    HINSTANCE instance;
    bool test;
    HWND control = nullptr;
    HWND desktop = nullptr;
    studio::Renderer renderer;
    studio::Spaces spaces;
    std::vector<std::unique_ptr<Widget>> widgets;
    UINT taskbar_created = RegisterWindowMessageW(L"TaskbarCreated");
    bool tray = false;
    unsigned writes = 0;
    explicit App(HINSTANCE value, bool testing) : instance(value), test(testing) {}
    ~App() {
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
    void persist(const Widget& widget, const std::function<void(studio::Space&)>& change);
};

Widget::Widget(App& owner, studio::Space value, size_t position)
    : app(owner), space(std::move(value)), index(position) {}
Widget::~Widget() {
    app.renderer.detach(window);
    if (target) {
        RevokeDragDrop(window);
        target->Release();
    }
    if (window)
        DestroyWindow(window);
}
bool Widget::create() {
    DWORD style = WS_POPUP;
    if (app.desktop)
        style = WS_CHILD;
    window = CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, widget_class,
                             space.name.c_str(), style, 0, 0, 1, 1, app.desktop, nullptr, app.instance, this);
    if (!window)
        return false;
    place();
    if (!app.test) {
        target = new DropTarget(*this);
        if (FAILED(RegisterDragDrop(window, target))) {
            target->Release();
            target = nullptr;
        }
    }
    render();
    if (!frames)
        return false;
    if (!app.test)
        ShowWindow(window, SW_SHOWNOACTIVATE);
    return true;
}
void Widget::place() {
    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    if (space.x == -1 && space.y == -1) {
        const int offset = static_cast<int>(index), count = static_cast<int>(app.spaces.size());
        const int cols = count <= 3 ? count : static_cast<int>(std::ceil(std::sqrt(count * 1.6)));
        const int rows = (count + cols - 1) / cols;
        const int width = work.right - work.left, height = work.bottom - work.top;
        const int dx = std::min(280, width / cols), dy = std::min(230, height / rows);
        space.x = work.left + (width + (2 * (offset % cols) + 1 - cols) * dx) / 2;
        space.y = work.top + (height + (2 * (offset / cols) + 1 - rows) * dy) / 2;
    }
    UINT dpi = GetDpiForWindow(window), vertical_dpi = dpi;
    const HMONITOR monitor = MonitorFromPoint({space.x, space.y}, MONITOR_DEFAULTTONEAREST);
    // A foreign desktop parent can report its own DPI rather than this monitor's DPI.
    GetDpiForMonitor(monitor, MDT_EFFECTIVE_DPI, &dpi, &vertical_dpi);
    const int old_side = frame.side;
    frame.side = static_cast<int>(std::lround(static_cast<double>(space.size) / 0.35 * dpi / 96.0));
    MONITORINFO info{sizeof(info)};
    if (!moving && GetMonitorInfoW(monitor, &info)) {
        const RECT& area = info.rcWork;
        const LONG margin = frame.side / 2;
        const LONG mx = std::min(margin, (area.right - area.left) / 2);
        const LONG my = std::min(margin, (area.bottom - area.top) / 2);
        space.x = std::clamp<LONG>(space.x, area.left + mx, area.right - mx);
        space.y = std::clamp<LONG>(space.y, area.top + my, area.bottom - my);
    }
    POINT top_left{space.x - frame.side / 2, space.y - frame.side / 2};
    frame.backdrop = {top_left.x, top_left.y, top_left.x + frame.side, top_left.y + frame.side};
    if (app.desktop)
        MapWindowPoints(nullptr, app.desktop, &top_left, 1);
    SetWindowPos(window, app.desktop ? HWND_TOP : HWND_BOTTOM, top_left.x, top_left.y, frame.side, frame.side,
                 SWP_NOACTIVATE);
    if (old_side > 0 && old_side != frame.side && moving)
        render();
}
void Widget::render() {
    frame.notify = window;
    frame.progress = static_cast<float>(motion.progress());
    frame.ripple = ripple;
    if (composed) {
        if (app.renderer.present(window, space, frame)) {
            ++frames;
            return;
        }
        composed = false;
        SetWindowRgn(window, nullptr, FALSE);
        auto style = GetWindowLongPtrW(window, GWL_EXSTYLE);
        SetWindowLongPtrW(window, GWL_EXSTYLE,
                          (style & ~static_cast<LONG_PTR>(WS_EX_NOREDIRECTIONBITMAP)) | WS_EX_LAYERED);
    }
    HBITMAP bitmap = app.renderer.draw(space, frame);
    if (!bitmap)
        return;
    HDC screen = GetDC(nullptr);
    HDC memory = CreateCompatibleDC(screen);
    if (memory) {
        HGDIOBJ previous = SelectObject(memory, bitmap);
        POINT source{};
        SIZE size{frame.side, frame.side};
        BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
        if (UpdateLayeredWindow(window, screen, nullptr, &size, memory, &source, 0, &blend, ULW_ALPHA))
            ++frames;
        SelectObject(memory, previous);
        DeleteDC(memory);
    }
    ReleaseDC(nullptr, screen);
    DeleteObject(bitmap);
}
void Widget::animate() {
    if (timer || (!motion.needs_frame() && ripple >= 1.0F))
        return;
    last_tick = Clock::now();
    timer = SetTimer(window, animation_timer, 16, nullptr) != 0;
}
void Widget::enter(POINT point) {
    if (grace) {
        KillTimer(window, leave_timer);
        grace = false;
    }
    const int old_item = studio::item_at(space, frame, frame.hover);
    frame.hover = point;
    if (!hovered) {
        hovered = true;
        motion.set_expanded(true);
        if (space.ripple)
            ripple = 0.0F;
        render();
    } else if (!timer && old_item != studio::item_at(space, frame, point)) {
        render();
    }
    animate();
}
void Widget::leave() {
    tracking = false;
    if (!grace && hovered)
        grace = SetTimer(window, leave_timer, 180, nullptr) != 0;
}
void Widget::advance(double elapsed) {
    const double speed = 840.0 / static_cast<double>(space.duration);
    const bool changed = motion.advance(studio::drop::Motion::Seconds(elapsed * speed));
    const float old_ripple = ripple;
    ripple = std::min(1.0F, ripple + static_cast<float>(elapsed / 0.62));
    if (changed || ripple != old_ripple)
        render();
    if (!motion.needs_frame() && ripple >= 1.0F && timer) {
        KillTimer(window, animation_timer);
        timer = false;
    }
}
void Widget::pointer_move(POINT point, WPARAM keys) {
    if (pressed && (keys & MK_LBUTTON)) {
        POINT screen = point;
        ClientToScreen(window, &screen);
        const int dx = screen.x - press_screen.x, dy = screen.y - press_screen.y;
        if (!moving &&
            (std::abs(dx) >= GetSystemMetrics(SM_CXDRAG) || std::abs(dy) >= GetSystemMetrics(SM_CYDRAG))) {
            if (pressed_item >= 0 && static_cast<size_t>(pressed_item) < space.items.size()) {
                const std::wstring path = space.items[static_cast<size_t>(pressed_item)].path;
                pressed = false;
                ReleaseCapture();
                if (!app.test)
                    drag_file(path);
                return;
            }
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
        enter(point);
        if (!tracking) {
            TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, window, 0};
            tracking = TrackMouseEvent(&track) != FALSE;
        }
    } else
        leave();
}
void App::persist(const Widget& widget, const std::function<void(studio::Space&)>& change) {
    studio::Spaces current = test ? spaces : studio::load_spaces();
    size_t position = widget.index;
    if (position >= current.size() || current[position].name != widget.space.name) {
        const auto found = std::find_if(current.begin(), current.end(), [&](const studio::Space& value) {
            return value.name == widget.space.name;
        });
        if (found == current.end())
            return;
        position = static_cast<size_t>(found - current.begin());
    }
    change(current[position]);
    if (test)
        spaces = std::move(current);
    else if (studio::save_spaces(current)) {
        ++writes;
        if (const HWND editor = FindWindowW(studio::studio_class, nullptr))
            PostMessageW(editor, studio::reload_message, 0, 0);
    }
}
void Widget::save_position() {
    moving = false;
    place();
    render();
    const int x = space.x, y = space.y;
    app.persist(*this, [=](studio::Space& value) {
        value.x = x;
        value.y = y;
    });
}
void Widget::dropped(HDROP files) {
    std::vector<std::wstring> paths;
    const UINT count = DragQueryFileW(files, 0xFFFFFFFF, nullptr, 0);
    for (UINT i = 0; i < count && i < studio::max_items; ++i) {
        const UINT length = DragQueryFileW(files, i, nullptr, 0);
        std::wstring path(static_cast<size_t>(length) + 1, L'\0');
        DragQueryFileW(files, i, path.data(), length + 1);
        path.resize(length);
        paths.push_back(std::move(path));
    }
    app.persist(*this, [&](studio::Space& value) {
        for (const auto& path : paths)
            studio::add_file(value, path);
    });
    if (!app.test)
        PostMessageW(app.control, studio::reload_message, 0, 0);
}
void Widget::context(POINT point) {
    HMENU menu = CreatePopupMenu();
    AppendMenuW(menu, MF_STRING, menu_studio, L"Открыть студию");
    POINT local = point;
    ScreenToClient(window, &local);
    const int selected = studio::item_at(space, frame, local);
    if (selected >= 0 && static_cast<size_t>(selected) < space.items.size()) {
        AppendMenuW(menu, MF_STRING, menu_folder, L"Показать в Проводнике");
        AppendMenuW(menu, MF_STRING, menu_remove, L"Убрать из пространства");
    }
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, menu_exit, L"Закрыть виджеты");
    SetForegroundWindow(app.control);
    const UINT command = static_cast<UINT>(
        TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, point.x, point.y, 0, app.control, nullptr));
    DestroyMenu(menu);
    if (command == menu_studio && !app.test)
        studio::launch_peer(false);
    if (command == menu_exit)
        PostMessageW(app.control, WM_CLOSE, 0, 0);
    if (selected < 0 || static_cast<size_t>(selected) >= space.items.size())
        return;
    const std::wstring path = space.items[static_cast<size_t>(selected)].path;
    if (command == menu_folder && !app.test && !path.empty()) {
        const std::wstring argument = L"/select,\"" + path + L"\"";
        ShellExecuteW(nullptr, L"open", L"explorer.exe", argument.c_str(), nullptr, SW_SHOWNORMAL);
    }
    if (command == menu_remove) {
        app.persist(*this, [&](studio::Space& value) {
            const auto found = std::find_if(value.items.begin(), value.items.end(),
                                            [&](const studio::Item& item) { return item.path == path; });
            if (found != value.items.end())
                value.items.erase(found);
        });
        PostMessageW(app.control, studio::reload_message, 0, 0);
    }
}
LRESULT Widget::message(UINT message, WPARAM wparam, LPARAM lparam) {
    switch (message) {
    case studio::icon_ready:
        if (!timer && frame.progress > 0)
            render();
        return 0;
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;
    case WM_NCHITTEST: {
        POINT point{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
        ScreenToClient(window, &point);
        return studio::inside(frame, point) ? HTCLIENT : HTTRANSPARENT;
    }
    case WM_MOUSEMOVE:
        pointer_move({GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)}, wparam);
        return 0;
    case WM_MOUSELEAVE:
        leave();
        return 0;
    case WM_LBUTTONDOWN:
        pressed = true;
        moving = false;
        press_screen = {GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
        pressed_item = studio::item_at(space, frame, press_screen);
        ClientToScreen(window, &press_screen);
        origin = {space.x, space.y};
        SetCapture(window);
        return 0;
    case WM_LBUTTONUP:
        if (pressed) {
            const bool did_move = moving;
            pressed = false;
            ReleaseCapture();
            if (did_move)
                save_position();
            else {
                const int item = studio::item_at(space, frame, {GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)});
                if (!app.test && item >= 0 && item == pressed_item &&
                    static_cast<size_t>(item) < space.items.size())
                    studio::open_item(space.items[static_cast<size_t>(item)]);
            }
        }
        moving = false;
        return 0;
    case WM_CAPTURECHANGED:
        if (pressed && moving)
            save_position();
        pressed = false;
        moving = false;
        return 0;
    case WM_CONTEXTMENU: {
        POINT point{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
        if (point.x == -1 && point.y == -1)
            point = {space.x, space.y};
        context(point);
        return 0;
    }
    case WM_TIMER:
        if (wparam == animation_timer && timer) {
            const auto now = Clock::now();
            const double elapsed = std::chrono::duration<double>(now - last_tick).count();
            last_tick = now;
            advance(elapsed);
        } else if (wparam == leave_timer && grace) {
            KillTimer(window, leave_timer);
            grace = false;
            hovered = false;
            frame.hover = {-1, -1};
            motion.set_expanded(false);
            animate();
        }
        return 0;
    case WM_DPICHANGED:
        place();
        render();
        return 0;
    case WM_DISPLAYCHANGE:
        place();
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
        KillTimer(window, animation_timer);
        KillTimer(window, leave_timer);
        timer = grace = false;
        return 0;
    default:
        return DefWindowProcW(window, message, wparam, lparam);
    }
}

HRESULT DropTarget::DragEnter(IDataObject* data, DWORD, POINTL point, DWORD* effect) {
    FORMATETC format{CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
    accepted = data && data->QueryGetData(&format) == S_OK;
    return DragOver(0, point, effect);
}
HRESULT DropTarget::DragOver(DWORD, POINTL point, DWORD* effect) {
    POINT local{point.x, point.y};
    ScreenToClient(widget.window, &local);
    const bool inside = studio::inside(widget.frame, local);
    if (accepted && inside)
        widget.enter(local);
    if (effect)
        *effect = accepted && inside ? DROPEFFECT_COPY : DROPEFFECT_NONE;
    return S_OK;
}
HRESULT DropTarget::DragLeave() {
    widget.leave();
    return S_OK;
}
HRESULT DropTarget::Drop(IDataObject* data, DWORD, POINTL point, DWORD* effect) {
    DragOver(0, point, effect);
    if (!effect || *effect == DROPEFFECT_NONE)
        return S_OK;
    FORMATETC format{CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
    STGMEDIUM medium{};
    if (data && SUCCEEDED(data->GetData(&format, &medium))) {
        widget.dropped(static_cast<HDROP>(medium.hGlobal));
        ReleaseStgMedium(&medium);
    } else
        *effect = DROPEFFECT_NONE;
    widget.leave();
    return S_OK;
}

bool App::initialize() {
    WNDCLASSEXW type{sizeof(type)};
    const wchar_t* control_class = test ? test_control_class : studio::runtime_class;
    type.hInstance = instance;
    type.lpfnWndProc = control_proc;
    type.lpszClassName = control_class;
    type.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    if (!RegisterClassExW(&type) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        return false;
    type.lpfnWndProc = widget_proc;
    type.lpszClassName = widget_class;
    if (!RegisterClassExW(&type) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        return false;
    control = CreateWindowExW(WS_EX_TOOLWINDOW, control_class, L"Widget Runtime", WS_POPUP, 0, 0, 0, 0,
                              nullptr, nullptr, instance, this);
    if (!control)
        return false;
    if (!test) {
        desktop = desktop_host();
        add_tray();
    }
    reload();
    return true;
}
void App::reload() {
    widgets.clear();
    if (!test)
        spaces = studio::load_spaces();
    renderer.reset_background();
    for (size_t i = 0; i < spaces.size(); ++i) {
        if (!spaces[i].visible)
            continue;
        auto widget = std::make_unique<Widget>(*this, spaces[i], i);
        if (!widget->create()) {
            if (!desktop || test)
                continue;
            widgets.clear();
            widget.reset();
            desktop = nullptr;
            reload();
            return;
        }
        widgets.push_back(std::move(widget));
    }
}
void App::add_tray() {
    NOTIFYICONDATAW icon{sizeof(icon)};
    icon.hWnd = control;
    icon.uID = 1;
    icon.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    icon.uCallbackMessage = tray_message;
    icon.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    wcscpy_s(icon.szTip, L"Widget Studio — пространства рабочего стола");
    tray = Shell_NotifyIconW(NIM_ADD, &icon) != FALSE;
}
void App::menu(POINT point) {
    HMENU menu = CreatePopupMenu();
    AppendMenuW(menu, MF_STRING, menu_studio, L"Открыть студию");
    AppendMenuW(menu, MF_STRING, menu_exit, L"Закрыть виджеты");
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
        if (message == studio::reload_message) {
            app->reload();
            return 0;
        }
        if (message == studio::raise_message) {
            if (!app->test)
                studio::launch_peer(false);
            return 0;
        }
        if (message == app->taskbar_created && !app->test) {
            app->desktop = desktop_host();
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
        if (message == WM_SETTINGCHANGE || message == WM_DISPLAYCHANGE) {
            app->renderer.reset_background();
            for (const auto& widget : app->widgets) {
                widget->place();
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

int test_desktop(HINSTANCE instance) {
    App app(instance, true);
    if (!app.initialize())
        return 40;
    app.desktop = desktop_host();
    if (!app.desktop)
        return 41;
    app.spaces = studio::defaults();
    app.reload();
    if (app.widgets.size() != app.spaces.size())
        return 42;
    for (auto& widget : app.widgets) {
        RECT r{};
        if (IsWindowVisible(widget->window) || GetParent(widget->window) != app.desktop ||
            !GetWindowRect(widget->window, &r) || r.left != widget->frame.backdrop.left ||
            r.top != widget->frame.backdrop.top)
            return 43;
        widget->enter({widget->frame.side / 2, widget->frame.side / 2});
        widget->advance(2.);
        if (!widget->composed || widget->frames < 3 || widget->timer)
            return 44;
    }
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
    Widget& widget = *app.widgets[0];
    Widget& other = *app.widgets[1];
    const unsigned idle_frames = widget.frames, other_frames = other.frames;
    if (!idle_frames || !other_frames || IsWindowVisible(widget.window))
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
    SendMessageW(widget.window, WM_MOUSEMOVE, 0, center);
    if (!widget.timer || !widget.hovered)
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
    const POINT old_center{widget.space.x, widget.space.y};
    app.spaces[0].tint = 4; // Simulate an editor update arriving during a drag.
    SendMessageW(widget.window, WM_LBUTTONDOWN, MK_LBUTTON, center);
    SendMessageW(widget.window, WM_MOUSEMOVE, MK_LBUTTON,
                 MAKELPARAM(widget.frame.side / 2 + 30, widget.frame.side / 2 + 20));
    SendMessageW(widget.window, WM_LBUTTONUP, 0, center);
    if (widget.space.x != old_center.x + 30 || widget.space.y != old_center.y + 20)
        return 12;
    if (app.spaces[0].x != widget.space.x || app.spaces[0].y != widget.space.y || app.spaces[0].tint != 4 ||
        app.writes)
        return 13;
    app.desktop = app.control;
    app.spaces.resize(studio::max_spaces);
    app.reload();
    if (app.widgets.size() != studio::max_spaces)
        return 14;
    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    for (const auto& w : app.widgets) {
        if (!w->frames || GetParent(w->window) != app.control || !PtInRect(&work, {w->space.x, w->space.y}))
            return 15;
    }
    return 0;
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
