#include "core/spaces.hpp"
#include "core/desktop_folder.hpp"
#include "platform/autostart.hpp"
#include "platform/explorer_menu.hpp"
#include "startup.hpp"
#include "platform/app_icon.hpp"
#include "platform/frame_pacer.hpp"
#include "resize_cache.hpp"
#include "numeric_value.hpp"
#include "shape_pad.hpp"
#include "shape_presets_panel.hpp"
#include "title_panel.hpp"
#include "monitor_panel.hpp"
#include "core/diameters.hpp"
#include "core/folder_drop.hpp"
#include "graphics/drop_renderer.hpp"
#include "widgets/drop/motion.hpp"
#include "widgets/nebula/flow.hpp"
#include <windows.h>
#include <windowsx.h>
#include <objidl.h>
#include <ole2.h>
#include <gdiplus.h>
#include <commdlg.h>
#include <shellapi.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <memory>
#include <optional>
#include <string>
#include <vector>
#include <unordered_map>
#include <unordered_set>

namespace {
using namespace Gdiplus;
constexpr int base_width = 1672, base_height = 941;
Color color(unsigned rgb, BYTE alpha = 255) {
    return Color(alpha, static_cast<BYTE>(rgb >> 16), static_cast<BYTE>(rgb >> 8), static_cast<BYTE>(rgb));
}
const Color ink = color(0xf4f5f8), muted = color(0xa6adbb), panel = color(0x1e222b), blue = color(0x72c8fa);
struct Hit {
    RectF rect;
    int id;
};
enum Action {
    Add = 1,
    Rename,
    Duplicate,
    Remove,
    Restore,
    Apply,
    Help,
    Monitors,
    StartWithWindows,
    Russian,
    English,
    Closed,
    Expanded,
    Simulate,
    TabView,
    TabMotion,
    TabShape,
    TabTitle,
    ResetShape,
    IconMenu,
    SnapGrid,
    LockPosition,
    OpenOnClick,
    Ripple,
    Size,
    OpenSize,
    Opacity,
    Blur,
    Duration,
    Palette,
    ResetTint,
    DropStyle,
    NebulaStyle,
    NovaStyle,
    EclipseStyle,
    StyleMenu,
    InfinityShape,
    ShapePresetFirst = 100,
    IconFirst = 120,
    Row = 200,
    Eye = 300
};
enum class Phase { Applied, Modified, Draft };
constexpr int visible_spaces = 8;
enum class NumericField {
    None,
    ClosedDiameter,
    OpenDiameter,
    Opacity,
    Blur,
    Duration,
    TitleSize,
    TitleX,
    TitleY
};
struct Model {
    Phase phase(size_t index) const {
        if (originals.at(index).id.empty())
            return Phase::Draft;
        // Contents belong to the folder. The badge describes widget settings only.
        return originals[index] == static_cast<const studio::SpaceSettings&>(spaces.at(index))
                   ? Phase::Applied : Phase::Modified;
    }
    studio::Spaces spaces;
    std::vector<studio::SpaceSettings> originals;
    std::vector<std::wstring> removed;
    size_t selected = 0;
    int tab = 0;
    bool expanded = true, dirty = false;
    explicit Model(studio::Spaces value) : spaces(std::move(value)), originals(spaces.begin(),spaces.end()) {}
    void mark_applied() { originals.assign(spaces.begin(),spaces.end()); }
    studio::LoadOptions load_options() const {
        studio::LoadOptions options;
        for (const auto& space : spaces)
            options.remember(space);
        return options;
    }
    studio::Space& current() { return spaces.at(selected); }
    bool name_exists(const std::wstring& name, const studio::Space* except = nullptr) const {
        return std::any_of(spaces.begin(), spaces.end(), [&](const auto& space) {
            return &space != except && !_wcsicmp(space.name.c_str(), name.c_str());
        });
    }
    void append(studio::Space space) {
        spaces.push_back(std::move(space));
        originals.emplace_back();
        originals.back().name.clear();
        originals.back().id.clear();
        selected = spaces.size() - 1;

        dirty = true;
    }
    bool duplicate() {
        auto copy = current();
        const auto stem = copy.name;
        size_t number = 1;
        do {
            const auto suffix = number == 1 ? studio::ui::copy_suffix()
                                            : studio::ui::numbered_copy() + std::to_wstring(number);
            copy.name = stem.substr(0, 48 - suffix.size()) + suffix;
            ++number;
        } while (name_exists(copy.name));
        copy.id = studio::new_space_id();
        copy.desktop_folder.clear();
        copy.restore_path.clear();
        copy.storage_volume.clear();
        copy.originally_hidden = false;
        copy.x = copy.y = -1;
        append(std::move(copy));
        return true;
    }
    bool add() {
        studio::Space s;
        size_t suffix = spaces.size() + 1;
        do {
            s.name = studio::ui::space_prefix() + std::to_wstring(suffix++);
        } while (name_exists(s.name));
        s.id = studio::new_space_id();
        append(std::move(s));
        return true;
    }
    bool remove() {
        if (spaces.empty())
            return false;
        if (current().converted())
            removed.push_back(current().id);
        spaces.erase(spaces.begin() + static_cast<std::ptrdiff_t>(selected));
        originals.erase(originals.begin() + static_cast<std::ptrdiff_t>(selected));
        selected = spaces.empty() ? 0 : std::min(selected, spaces.size() - 1);

        dirty = true;
        return true;
    }
    bool rename(const std::wstring& value) {
        const auto first = value.find_first_not_of(L" \t\r\n");
        if (first == std::wstring::npos)
            return false;
        const auto name = value.substr(first, value.find_last_not_of(L" \t\r\n") - first + 1);
        if (name.size() > 255 || name_exists(name, &current()) ||
            std::any_of(name.begin(), name.end(), [](wchar_t c) { return c < L' '; }))
            return false;
        current().name = name;
        dirty = true;
        return true;
    }
    bool preserve_positions(const studio::Spaces& latest) {
        std::unordered_map<std::wstring, const studio::Space*> saved;
        saved.reserve(latest.size());
        for (const auto& s : latest)
            saved.emplace(s.id, &s);
        // Restoring a folder from the runtime removes the applied record. A stale
        // editor must not recreate it when saving another widget's draft.
        size_t kept = 0, removed_before = 0;
        for (size_t i = 0; i < spaces.size(); ++i) {
            if (!originals[i].id.empty() && !saved.contains(spaces[i].id)) {
                if (i < selected)
                    ++removed_before;
                continue;
            }
            if (kept != i) {
                spaces[kept] = std::move(spaces[i]);
                originals[kept] = std::move(originals[i]);
            }
            ++kept;
        }
        spaces.resize(kept);
        originals.resize(kept);
        selected = kept ? std::min(selected - removed_before, kept - 1) : 0;
        // A separate Explorer command can create an applied space while drafts are open.
        if (!dirty && !latest.empty() && latest.front().converted() &&
            std::all_of(originals.begin(), originals.end(), [](const auto& s) { return s.id.empty(); })) {
            spaces = latest;
            mark_applied();
            selected = 0;
        }
        std::unordered_set<std::wstring> known(removed.begin(), removed.end());
        known.reserve(known.size() + spaces.size() + latest.size());
        for (const auto& s : spaces)
            known.insert(s.id);
        for (const auto& added : latest) {
            if (!added.converted() || !known.insert(added.id).second)
                continue;
            spaces.push_back(added);
            originals.push_back(added);
        }
        // Folder contents and position belong to the desktop, never to the draft.
        for (size_t i = 0; i < spaces.size(); ++i) {
            if (originals[i].id.empty())
                continue;
            const auto entry = saved.find(spaces[i].id);
            if (entry == saved.end())
                continue;
            const auto* found = entry->second;
            for (auto flag : {&studio::SpaceSettings::snap_to_grid, &studio::SpaceSettings::position_locked,
                              &studio::SpaceSettings::open_on_click}) {
                if (spaces[i].*flag == originals[i].*flag)
                    spaces[i].*flag = found->*flag;
                originals[i].*flag = found->*flag;
            }
            spaces[i].sort_by = originals[i].sort_by = found->sort_by;
            spaces[i].descending = originals[i].descending = found->descending;
            spaces[i].restore_path = originals[i].restore_path = found->restore_path;
            spaces[i].storage_volume = originals[i].storage_volume = found->storage_volume;
            spaces[i].desktop_folder = originals[i].desktop_folder = found->desktop_folder;
            spaces[i].originally_hidden = originals[i].originally_hidden = found->originally_hidden;
            if (found->converted()) {
                if (spaces[i].visible == originals[i].visible)
                    spaces[i].visible = found->visible;
                originals[i].visible = found->visible;
            }
            spaces[i].x = originals[i].x = found->x;
            spaces[i].y = originals[i].y = found->y;
            spaces[i].items = found->items;
        }
        return true;
    }
};
struct Editor {
    Model model;
    studio::Renderer renderer;
    std::unique_ptr<Bitmap> landscape, nebula_sky;
    std::array<std::unique_ptr<Bitmap>, 4> style_thumbnails;
    std::array<std::unique_ptr<Bitmap>, 6> nebula_thumbnails, nebula_badges;
    std::optional<studio::SpaceSettings> nebula_thumbnail_settings;
    bool nebula_thumbnail_open = false;
    bool style_menu_open = false;
    int style_menu_index = 0;
    std::unique_ptr<Bitmap> brand{Bitmap::FromHICON(studio::app_icon(GetModuleHandleW(nullptr), 48, 48))};
    HWND window = nullptr, edit = nullptr;
    HWND numeric_edit = nullptr;
    HFONT numeric_font = nullptr;
    WNDPROC numeric_original = nullptr;
    NumericField numeric_field = NumericField::None;
    std::vector<Hit> hits;
    float sx = 1, sy = 1;
    int dragging = 0;
    int space_offset = 0;
    std::wstring status;
    bool isolated = false;
    studio::Autostart autostart{HKEY_CURRENT_USER, {}};
    bool start_with_windows = true;
    studio::FolderWatch folder_watch;
    studio::drop::Motion preview;
    studio::FramePacer pacer;
    std::chrono::steady_clock::time_point last_tick = std::chrono::steady_clock::now();
    studio::nebula::Flow flow;
    bool nebula_flow() const {
        return !model.spaces.empty() &&
               studio::nebula::enabled(model.spaces[model.selected], preview.progress());
    }
    bool preview_visible() const {
        return window && IsWindowVisible(window) && !IsIconic(window) && !sizing;
    }
    void sync_preview_pacer() {
        if (preview_visible() && !model.spaces.empty() && (preview.needs_frame() || nebula_flow())) {
            if (!pacer.active()) {
                last_tick = std::chrono::steady_clock::now();
                flow.pending = 0;
                pacer.start(window);
            }
        } else if (pacer.active())
            pacer.stop();
    }
    bool advance_preview(double elapsed) {
        if (model.spaces.empty())
            return false;
        const bool changed = preview.advance(studio::drop::Motion::Seconds(elapsed * 840 / model.current().duration));
        return flow.advance(elapsed, nebula_flow()) || changed;
    }
    void tick() {
        if (!preview_visible() || model.spaces.empty()) {
            pacer.stop();
            return;
        }
        const auto now = std::chrono::steady_clock::now();
        const double elapsed = std::chrono::duration<double>(now - last_tick).count();
        last_tick = now;
        if (advance_preview(elapsed))
            invalidate_preview();
        sync_preview_pacer();
        if (pacer.active())
            pacer.schedule(preview.needs_frame() ? std::chrono::steady_clock::time_point{} : flow.due(last_tick));
    }
    bool demo = false;
    void update_demo() {
        demo = !model.spaces.empty() &&
               std::any_of(model.current().items.begin(), model.current().items.end(),
                           [](const auto& item) { return item.sample >= 0; });
    }
    explicit Editor(studio::Spaces spaces) : model(std::move(spaces)) {
        update_demo();
        preview.set_expanded(true);
        (void)preview.advance(studio::drop::Motion::Seconds(2));
        wchar_t path[MAX_PATH]{};
        const DWORD length = GetModuleFileNameW(nullptr, path, MAX_PATH);
        if (!length || length >= MAX_PATH)
            return;
        const auto folder = std::filesystem::path(path).parent_path();
        autostart.runtime = folder / L"WidgetRuntime.exe";
        const auto asset = folder / L"assets" / L"lake.png";
        auto image = std::make_unique<Bitmap>(asset.c_str());
        if (image->GetLastStatus() == Ok)
            landscape = std::move(image);
        nebula_sky = std::make_unique<Bitmap>((asset.parent_path() / L"nebula-sky.png").c_str());
    }
    RectF numeric_rect(NumericField field) const {
        switch (field) {
        case NumericField::ClosedDiameter:
            return {1510, 328, 136, 31};
        case NumericField::OpenDiameter:
            return {1510, 421, 136, 31};
        case NumericField::Opacity:
            return {1510, 513, 136, 31};
        case NumericField::Blur:
            return {1510, 597, 136, 31};
        case NumericField::Duration:
            return {1510, 270, 136, 31};
        case NumericField::TitleSize:
            return {1545, 503, 102, 27};
        case NumericField::TitleX:
            return {1545, studio::TitlePanel::horizontal_y(edit_open), 102, 27};
        case NumericField::TitleY:
            return {1545, studio::TitlePanel::vertical_y(edit_open), 102, 27};
        default:
            return {};
        }
    }
    NumericField numeric_at(float x, float y) const {
        if (model.spaces.empty())
            return NumericField::None;
        for (const auto field : {NumericField::ClosedDiameter, NumericField::OpenDiameter,
                                 NumericField::Opacity, NumericField::Blur, NumericField::Duration,
                                 NumericField::TitleSize, NumericField::TitleX, NumericField::TitleY}) {
            const int tab = field <= NumericField::Blur       ? 0
                            : field == NumericField::Duration ? TabMotion - TabView
                                                              : TabTitle - TabView;
            if (!edit_open && model.spaces[model.selected].title_below &&
                (field == NumericField::TitleX || field == NumericField::TitleY))
                continue;
            if (model.tab == tab && numeric_rect(field).Contains(x, y))
                return field;
        }
        return NumericField::None;
    }
    int* numeric_target(NumericField field) {
        auto& space = model.current();
        switch (field) {
        case NumericField::ClosedDiameter:
            return &space.size;
        case NumericField::OpenDiameter:
            return &space.expanded_size;
        case NumericField::Opacity:
            return &space.transparency;
        case NumericField::Blur:
            return &space.blur;
        case NumericField::Duration:
            return &space.duration;
        case NumericField::TitleSize:
            return &caption().size;
        case NumericField::TitleX:
            return &caption().x;
        case NumericField::TitleY:
            return &caption().y;
        default:
            return nullptr;
        }
    }
    static LRESULT CALLBACK numeric_procedure(HWND control, UINT message, WPARAM wp, LPARAM lp) {
        auto* editor = reinterpret_cast<Editor*>(GetWindowLongPtrW(control, GWLP_USERDATA));
        const auto original = editor->numeric_original;
        if (message == WM_KEYDOWN) {
            if (wp == VK_RETURN || wp == VK_ESCAPE || wp == VK_TAB) {
                editor->finish_numeric(wp != VK_ESCAPE);
                SetFocus(editor->window);
                return 0;
            }
            if (wp == 'S' && (GetKeyState(VK_CONTROL) & 0x8000)) {
                editor->action(Apply);
                SetFocus(editor->window);
                return 0;
            }
        }
        if (message == WM_CHAR && (wp == VK_RETURN || wp == VK_ESCAPE || wp == VK_TAB))
            return 0;
        return CallWindowProcW(original, control, message, wp, lp);
    }
    bool begin_numeric(NumericField field) {
        finish_numeric();
        if (model.spaces.empty() || field == NumericField::None)
            return false;
        finish_rename();
        const auto rect = numeric_rect(field);
        const bool diameter = field == NumericField::ClosedDiameter || field == NumericField::OpenDiameter;
        const int value = diameter
                              ? studio::Diameters::for_space(model.current()).pixels(*numeric_target(field))
                              : *numeric_target(field);
        numeric_edit =
            CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", std::to_wstring(value).c_str(),
                            WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | ES_RIGHT, static_cast<int>(rect.X * sx),
                            static_cast<int>(rect.Y * sy), std::max(1, static_cast<int>(rect.Width * sx)),
                            std::max(1, static_cast<int>(rect.Height * sy)), window,
                            reinterpret_cast<HMENU>(102), GetModuleHandleW(nullptr), nullptr);
        if (!numeric_edit)
            return false;
        numeric_field = field;
        numeric_font = CreateFontW(-std::max(1, static_cast<int>(std::lround(20 * sy))), 0, 0, 0, FW_NORMAL,
                                   FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                                   CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
        if (numeric_font)
            SendMessageW(numeric_edit, WM_SETFONT, reinterpret_cast<WPARAM>(numeric_font), TRUE);
        SendMessageW(numeric_edit, EM_SETLIMITTEXT, 256, 0);
        SendMessageW(numeric_edit, EM_SETSEL, 0, -1);
        SetWindowLongPtrW(numeric_edit, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
        numeric_original = reinterpret_cast<WNDPROC>(
            SetWindowLongPtrW(numeric_edit, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(numeric_procedure)));
        SetFocus(numeric_edit);
        return true;
    }
    void finish_numeric(bool commit = true) {
        if (!numeric_edit)
            return;
        const HWND control = numeric_edit;
        const auto field = numeric_field;
        // Clear ownership before destruction sends synchronous focus notifications.
        numeric_edit = nullptr;
        numeric_field = NumericField::None;
        if (commit && !model.spaces.empty()) {
            wchar_t text[257]{};
            GetWindowTextW(control, text, 257);
            int minimum = 0, maximum = 100;
            const bool diameter =
                field == NumericField::ClosedDiameter || field == NumericField::OpenDiameter;
            const auto monitor = studio::Diameters::for_space(model.current());
            if (diameter) {
                minimum = 1;
                maximum = monitor.limit();
            } else if (field == NumericField::Blur)
                maximum = 36;
            else if (field == NumericField::Duration) {
                minimum = 300;
                maximum = 1600;
            } else if (field == NumericField::TitleSize) {
                minimum = studio::TitleStyle::min_size;
                maximum = studio::TitleStyle::max_size;
            }
            if (const auto parsed = studio::parse_numeric_value(text, minimum, maximum)) {
                int* target = numeric_target(field);
                const int value =
                    diameter ? monitor.dips(static_cast<float>(*parsed) / monitor.limit()) : *parsed;
                if (*target != value) {
                    *target = value;
                    model.dirty = true;
                }
                status.clear();
            } else
                status = studio::ui::integer_only();
        }
        DestroyWindow(control);
        if (numeric_font) {
            DeleteObject(numeric_font);
            numeric_font = nullptr;
        }
        invalidate();
    }
    void invalidate() {
        full_repaint = true;
        sync_preview_pacer();
        if (window)
            InvalidateRect(window, nullptr, FALSE);
    }
    void invalidate_preview() {
        preview_repaint = true;
        if (window) {
            const RECT area{static_cast<LONG>(330 * sx), static_cast<LONG>(48 * sy),
                            static_cast<LONG>(std::ceil(1235 * sx)), static_cast<LONG>(std::ceil(941 * sy))};
            InvalidateRect(window, &area, FALSE);
        }
    }
    void shape(Graphics& g, RectF r, Color fill, float radius = 10, Color stroke = Color(0, 0, 0, 0)) {
        GraphicsPath p;
        const float d = std::min(radius * 2, std::min(r.Width, r.Height));
        p.AddArc(r.X, r.Y, d, d, 180, 90);
        p.AddArc(r.GetRight() - d, r.Y, d, d, 270, 90);
        p.AddArc(r.GetRight() - d, r.GetBottom() - d, d, d, 0, 90);
        p.AddArc(r.X, r.GetBottom() - d, d, d, 90, 90);
        p.CloseFigure();
        SolidBrush b(fill);
        g.FillPath(&b, &p);
        if (stroke.GetA()) {
            Pen pen(stroke, 1.3f);
            g.DrawPath(&pen, &p);
        }
    }
    void text(Graphics& g, const std::wstring& value, RectF r, float size = 21, Color c = ink,
              bool bold = false, StringAlignment align = StringAlignmentNear) {
        Font font(L"Segoe UI", size, bold ? FontStyleBold : FontStyleRegular, UnitPixel);
        StringFormat fmt;
        fmt.SetAlignment(align);
        fmt.SetLineAlignment(StringAlignmentCenter);
        fmt.SetTrimming(StringTrimmingEllipsisCharacter);
        fmt.SetFormatFlags(StringFormatFlagsNoWrap);
        SolidBrush brush(c);
        g.DrawString(value.c_str(), -1, &font, r, &fmt, &brush);
    }
    void hit(RectF r, int id) { hits.push_back({r, id}); }
    void button(Graphics& g, RectF r, const std::wstring& label, int id, bool primary = false) {
        shape(g, r, primary ? blue : color(0x343a47), 11, primary ? color(0x8dd3fc) : color(0x454c59));
        text(g, label, r, 21, primary ? color(0x09131e) : ink, primary, StringAlignmentCenter);
        hit(r, id);
    }
    void toggle(Graphics& g, float x, float y, const wchar_t* label, bool active, int id) {
        text(g, label, {x, y + 3, 312, 44}, 20, ink, false,
             id == StartWithWindows ? StringAlignmentFar : StringAlignmentNear);
        shape(g, {x + 317, y + 9, 60, 32}, active ? blue : color(0x515866), 16);
        SolidBrush knob(ink);
        g.FillEllipse(&knob, x + (active ? 352.f : 322.f), y + 15, 20.f, 20.f);
        hit({x, y, 380, 50}, id);
    }
    void eye(Graphics& g, float x, float y, bool visible) {
        Pen p(visible ? ink : muted, 2);
        g.DrawArc(&p, x, y, 23.f, 15.f, 0.f, 180.f);
        g.DrawArc(&p, x, y, 23.f, 15.f, 180.f, 180.f);
        g.DrawEllipse(&p, x + 8, y + 4, 7.f, 7.f);
        if (!visible)
            g.DrawLine(&p, x, y + 18, x + 24, y - 3);
    }
    static const wchar_t* style_name(studio::SpaceStyle style) {
        switch (style) {
        case studio::SpaceStyle::Nebula: return studio::ui::nebula();
        case studio::SpaceStyle::Nova: return studio::ui::nova();
        case studio::SpaceStyle::Eclipse: return studio::ui::eclipse();
        default: return studio::ui::drop();
        }
    }
    unsigned tint_color(int tint, int custom, studio::SpaceStyle style = studio::SpaceStyle::Drop) const {
        constexpr unsigned colors[]{0x7ab8ee, 0xb3a0e9, 0xf5b89f, 0x71d9bf, 0xf49ab9};
        if (custom >= 0)
            return static_cast<unsigned>(custom);
        if (tint == 0) {
            if (style == studio::SpaceStyle::Nebula) return 0xb671d9;
            if (style == studio::SpaceStyle::Nova) return 0x69afff;
            if (style == studio::SpaceStyle::Eclipse) return 0xff9b42;
        }
        return colors[std::clamp(tint, 0, 4)];
    }
    void small_drop(Graphics& g, RectF r, studio::SpaceStyle style, int tint = 0, int custom = -1,
                    studio::NebulaPreset preset = studio::NebulaPreset::Classic) {
        if (style == studio::SpaceStyle::Drop && (tint != 0 || custom >= 0)) {
            r.Inflate(-6.f, -6.f);
            LinearGradientBrush b(r, color(tint_color(tint, custom)), color(0x223952), 45.f);
            g.FillEllipse(&b, r);
            Pen rim(color(0xe0f3ff, 190), 1.6f);
            g.DrawEllipse(&rim, r);
            Pen glint(color(0xffffff, 110), 2.5f);
            g.DrawArc(&glint, r.X + 4, r.Y + 4, r.Width - 9, r.Height - 9, 200, 70);
            return;
        }
        auto& thumbnail = style == studio::SpaceStyle::Nebula && preset != studio::NebulaPreset::Classic
                              ? nebula_badges[static_cast<size_t>(preset)]
                              : style_thumbnails[static_cast<size_t>(style)];
        if (!thumbnail) {
            studio::Space sample;
            sample.style = style;
            sample.closed_nebula = preset;
            sample.closed_title.visible = sample.open_title.visible = false;
            studio::Frame frame;
            frame.side = 128;
            studio::set_diameters(frame, 94.f, 112.f, &sample);
            const HBITMAP image = renderer.draw(sample, frame);
            if (image) {
                BITMAP info{};
                if (GetObjectW(image, sizeof(info), &info)) {
                    Bitmap source(frame.side, frame.side, info.bmWidthBytes, PixelFormat32bppPARGB,
                                  static_cast<BYTE*>(info.bmBits));
                    thumbnail = std::make_unique<Bitmap>(frame.side, frame.side, PixelFormat32bppPARGB);
                    Graphics layer(thumbnail.get());
                    layer.DrawImage(&source, 0, 0, frame.side, frame.side);
                }
                DeleteObject(image);
            }
        }
        if (thumbnail)
            g.DrawImage(thumbnail.get(), r);
    }
    void prepare_nebula_thumbnails() {
        studio::Space sample;
        static_cast<studio::SpaceSettings&>(sample) = model.current();
        sample.closed_title.visible = sample.open_title.visible = false;
        sample.title_below = false;
        sample.closed_shape = sample.open_shape = {};
        sample.closed_nebula = sample.open_nebula = studio::NebulaPreset::Classic;
        const auto key = static_cast<const studio::SpaceSettings&>(sample);
        if (nebula_thumbnail_settings == key && nebula_thumbnail_open == edit_open)
            return;
        nebula_thumbnail_settings = key;
        nebula_thumbnail_open = edit_open;
        for (size_t i = 0; i < nebula_thumbnails.size(); ++i) {
            auto& thumbnail = nebula_thumbnails[i];
            thumbnail.reset();
            sample.closed_nebula = sample.open_nebula = static_cast<studio::NebulaPreset>(i);
            studio::Frame frame;
            frame.side = 176;
            frame.progress = edit_open ? 1.f : 0.f;
            frame.nebula_time = 10.f;
            studio::set_diameters(frame, 144.f, 144.f, &sample);
            const HBITMAP image = renderer.draw(sample, frame);
            if (!image)
                continue;
            BITMAP info{};
            if (GetObjectW(image, sizeof(info), &info)) {
                Bitmap source(frame.side, frame.side, info.bmWidthBytes, PixelFormat32bppPARGB,
                              static_cast<BYTE*>(info.bmBits));
                thumbnail = std::make_unique<Bitmap>(frame.side, frame.side, PixelFormat32bppPARGB);
                Graphics layer(thumbnail.get());
                layer.DrawImage(&source, 0, 0, frame.side, frame.side);
            }
            DeleteObject(image);
        }
    }
    void paint_style_selector(Graphics& g) {
        const auto selected = model.current().style;
        shape(g, {1268, 67, 379, 51}, color(0x303743), 12,
              style_menu_open ? blue : color(0x485261));
        small_drop(g, {1279, 70, 46, 46}, selected, 0, -1, nebula_preset());
        text(g, style_name(selected), {1338, 68, 258, 49}, 22, ink, true);
        text(g, style_menu_open ? L"⌃" : L"⌄", {1603, 67, 32, 49}, 24, blue, false,
             StringAlignmentCenter);
        hit({1268, 67, 379, 51}, StyleMenu);
    }
    void paint_style_menu(Graphics& g) {
        if (!style_menu_open)
            return;
        // Paint last and intercept input before the controls covered by the popup.
        shape(g, {1268, 126, 379, 264}, color(0x080c13, 110), 13);
        shape(g, {1268, 122, 379, 264}, color(0x252d39), 13, color(0x566579));
        for (int i = 0; i < 4; ++i) {
            const RectF row{1275, 129.f + 62 * i, 365, 60};
            const auto style = static_cast<studio::SpaceStyle>(i);
            const bool active = model.current().style == style;
            if (i == style_menu_index)
                shape(g, row, color(0x38485c), 8);
            small_drop(g, {1281, row.Y + 3, 54, 54}, style);
            text(g, style_name(style), {1347, row.Y, 238, 60}, 21, ink, active);
            if (active)
                text(g, L"✓", {1592, row.Y, 35, 60}, 22, blue, true, StringAlignmentCenter);
            hit(row, DropStyle + i);
        }
    }
    bool style_menu_click(float x, float y) {
        if (!style_menu_open)
            return false;
        if (RectF(1268, 67, 379, 51).Contains(x, y))
            action(StyleMenu);
        else if (RectF(1268, 122, 379, 264).Contains(x, y)) {
            const int index = static_cast<int>((y - 129) / 62);
            if (y >= 129 && index >= 0 && index < 4 &&
                RectF(1275, 129.f + 62 * index, 365, 60).Contains(x, y))
                action(DropStyle + index);
        } else {
            style_menu_open = false;
            invalidate();
        }
        return true;
    }
    void slider(Graphics& g, float y, const std::wstring& label, const std::wstring& value, int id,
                float fraction) {
        text(g, label, {1270, y, 280, 31}, 21);
        text(g, value, {1510, y, 136, 31}, 20, ink, false, StringAlignmentFar);
        const float x = 1274, end = 1644, cy = y + 54, thumb = x + (end - x) * fraction;
        Pen track(color(0x555b67), 5);
        track.SetStartCap(LineCapRound);
        track.SetEndCap(LineCapRound);
        g.DrawLine(&track, x, cy, end, cy);
        Pen active(blue, 5);
        active.SetStartCap(LineCapRound);
        active.SetEndCap(LineCapRound);
        g.DrawLine(&active, x, cy, thumb, cy);
        SolidBrush b(blue);
        g.FillEllipse(&b, thumb - 10, cy - 10, 20.f, 20.f);
        hit({1260, cy - 18, 396, 36}, id);
    }
    studio::TitlePanel title_panel;
    bool positioning = false;
    studio::TitleStyle& caption() {
        return edit_open ? model.current().open_title : model.current().closed_title;
    }
    bool place_caption(POINT client) {
        if (simulating || preview.needs_frame() || !caption().visible ||
            (!edit_open && model.current().title_below))
            return false;
        const auto frame = preview_frame();
        const POINT local{client.x - static_cast<int>(782 * sx - frame.side * .5f),
                          client.y - static_cast<int>(487 * sy - frame.side * .5f)};
        if (!positioning && (!studio::inside(frame, local) || client.y >= 849 * sy))
            return false;
        const float span = studio::reference_radius(frame) *
                           (edit_open ? studio::title_radius_scale(model.current().style) : 1.f);
        auto percent = [&](LONG p) {
            return std::clamp(static_cast<int>(std::lround(50.f + (p - frame.side * .5f) * 50.f /
                                                                      span)),
                              0, 100);
        };
        auto& style = caption();
        const int x = percent(local.x), y = percent(local.y);
        if (style.x != x || style.y != y) {
            style.x = x;
            style.y = y;
            model.dirty = true;
            invalidate();
        }
        return true;
    }
    studio::ShapePad pad;
    bool edit_open = true;
    studio::Shape& outline() { return edit_open ? model.current().open_shape : model.current().closed_shape; }
    studio::NebulaPreset& nebula_preset() {
        return edit_open ? model.current().open_nebula : model.current().closed_nebula;
    }
    const studio::Shape& displayed_outline() {
        return edit_open ? model.current().effective_open_shape() : model.current().effective_closed_shape();
    }
    bool finish_outline() {
        const bool named_nebula = model.current().style == studio::SpaceStyle::Nebula &&
                                  nebula_preset() != studio::NebulaPreset::Classic;
        auto candidate = named_nebula ? studio::Shape{} : outline();
        if (!pad.finish(candidate))
            return false;
        outline() = std::move(candidate);
        if (model.current().style == studio::SpaceStyle::Nebula)
            nebula_preset() = studio::NebulaPreset::Classic;
        model.dirty = true;
        return true;
    }
    int preview_row = 0, preview_delta = 0;
    int desktop_size = 48;
    static const wchar_t* icon_name(int i) {
        const wchar_t* names[] = {studio::ui::desktop_icons(), studio::ui::small_icons(),
                                  studio::ui::medium_icons(), studio::ui::large_icons(),
                                  studio::ui::adaptive_icons()};
        return names[i];
    }
    bool simulating = false;
    POINT preview_hover{-1, -1};
    mutable studio::IconGrid preview_grid;
    studio::Frame preview_frame() const {
        studio::Frame f;
        f.notify = window;
        const float fit = std::min(774 * sy, 862 * sx);
        const auto& s = model.spaces.at(model.selected);
        const auto monitor = studio::Diameters::for_space(s);
        const int o = monitor.pixels(s.expanded_size);
        const auto surface = studio::surface_size(s, monitor.pixels(s.size), o, monitor.dpi / 96.f,
                                                  monitor.limit());
        const float factor = fit / std::max(surface.side - 2, 410);

        f.side = std::max(1, static_cast<int>(fit));
        f.progress = static_cast<float>(preview.progress());
        f.nebula_time = static_cast<float>(flow.seconds);
        studio::set_diameters(f, surface.closed * factor, o * factor, &s, monitor.dpi * factor / 96.f);
        f.grid = preview_grid;
        studio::configure_icons(f, s, o * factor, monitor.dpi * factor / 96.f, desktop_size);
        preview_grid = f.grid;
        f.row = std::clamp(preview_row, 0, f.overflow(static_cast<int>(s.items.size())));
        f.wheel_delta = preview_delta;
        if (model.expanded && preview.needs_frame()) {
            f.hover = simulating ? preview_hover : POINT{f.side / 2, f.side / 2};
            f.ripple = std::min(1.f, f.progress * 1.35f);
        }

        return f;
    }
    void transition(bool expanded) {
        model.expanded = expanded;
        preview.set_expanded(expanded);
        pacer.resume_transition();
        last_tick = std::chrono::steady_clock::now();
        invalidate();
    }
    void wheel_preview(POINT client, int delta) {
        if (model.spaces.empty() || client.y >= 849 * sy)
            return;
        auto f = preview_frame();
        const POINT local{client.x - static_cast<int>(782 * sx - f.side * .5f),
                          client.y - static_cast<int>(487 * sy - f.side * .5f)};
        if (!studio::inside(f, local))
            return;
        if (f.wheel(delta, static_cast<int>(model.current().items.size())))
            invalidate();
        preview_row = f.row;
        preview_delta = f.wheel_delta;
    }
    void hover_preview(POINT client, bool click = false) {
        if (!simulating || model.spaces.empty() || sizing)
            return;
        const auto frame = preview_frame();
        POINT local{client.x - static_cast<int>(782 * sx - frame.side * .5f),
                    client.y - static_cast<int>(487 * sy - frame.side * .5f)};
        const auto& space = model.current();
        if (space.open_on_click) {
            if (client.y < 849 * sy && studio::toggle_target(space, frame, local, model.expanded)) {
                if (click) {
                    preview_hover = local;
                    transition(!model.expanded);
                } else
                    SetCursor(LoadCursorW(nullptr, IDC_HAND));
            }
            return;
        }
        const bool over = studio::inside(frame, local) && client.y < 849 * sy &&
                          (space.position_locked || !studio::on_anchor(frame, local));
        if (over != model.expanded) {
            preview_hover = local;
            transition(over);
        }
    }
    std::unique_ptr<Bitmap> cached_scene;
    studio::SpaceStyle cached_scene_style = studio::SpaceStyle::Drop;
    void draw_preview(Graphics& g) {
        const RectF area(330, 48, 905, 893);
        const bool cosmic = model.current().cosmic() && nebula_sky->GetWidth();
        auto* sky = cosmic ? nebula_sky.get() : landscape.get();
        if (sky) {
            const float iw = static_cast<float>(sky->GetWidth()), ih = static_cast<float>(sky->GetHeight());
            const float scale = std::max(area.Width / iw, area.Height / ih);
            const float cw = area.Width / scale, ch = area.Height / scale;
            const int w = std::max(1, static_cast<int>(area.Width * sx + .5f));
            const int h = std::max(1, static_cast<int>(area.Height * sy + .5f));
            if (!cached_scene || cached_scene_style != model.current().style || static_cast<int>(cached_scene->GetWidth()) != w ||
                static_cast<int>(cached_scene->GetHeight()) != h) {
                cached_scene_style = model.current().style;
                cached_scene = std::make_unique<Bitmap>(w, h, PixelFormat32bppPARGB);
                Graphics layer(cached_scene.get());
                layer.DrawImage(sky, RectF(0, 0, static_cast<float>(w), static_cast<float>(h)),
                                (iw - cw) / 2, (ih - ch) / 2, cw, ch, UnitPixel);
                if (model.current().style == studio::SpaceStyle::Nova ||
                    model.current().style == studio::SpaceStyle::Eclipse) {
                    const bool nova = model.current().style == studio::SpaceStyle::Nova;
                    SolidBrush shade(color(nova ? 0x06182e : 0x1c110b, nova ? 162 : 190));
                    layer.FillRectangle(&shade, 0, 0, w, h);
                }
            }
            const auto background_state = g.Save();
            g.ResetTransform();
            g.DrawImage(cached_scene.get(), static_cast<int>(330 * sx), static_cast<int>(48 * sy), w, h);
            g.Restore(background_state);
        } else {
            LinearGradientBrush bg(area, color(0x7f6d99), color(0x153753), 90.f);
            g.FillRectangle(&bg, area);
        }
        const auto f = preview_frame();
        const float side = static_cast<float>(f.side);
        const HBITMAP image = renderer.draw_transient(model.current(), f);
        if (image) {
            BITMAP info{};
            if (GetObjectW(image, sizeof(info), &info)) {
                Bitmap water(f.side, f.side, info.bmWidthBytes, PixelFormat32bppPARGB,
                             static_cast<BYTE*>(info.bmBits));
                const auto state = g.Save();
                g.ResetTransform();
                g.DrawImage(&water, static_cast<int>(782 * sx - side / 2),
                            static_cast<int>(487 * sy - side / 2), f.side, f.side);
                g.Restore(state);
            }
        }
        if (demo) {
            shape(g, {355, 65, 283, 31}, color(0x182233, 170), 8);
            text(g, studio::ui::demo(), {369, 65, 260, 31}, 15, ink);
        }
        shape(g, {505, 849, 555, 57}, color(0x243249, 240), 28, color(0x6e7c96));
        const int chosen = simulating ? Simulate : model.expanded ? Expanded : Closed;
        const wchar_t* labels[] = {studio::ui::rest(), studio::ui::expanded(), studio::ui::simulate()};
        for (int i = 0; i < 3; ++i) {
            RectF box{511.f + i * 181, 855, 181, 44};
            if (chosen == Closed + i)
                shape(g, box, blue, 22);
            text(g, labels[i], box, 19, chosen == Closed + i ? color(0x0b1624) : ink, false,
                 StringAlignmentCenter);
            hit(box, Closed + i);
        }
    }
    bool sizing = false;
    bool full_repaint = true, preview_repaint = false;
    int cache_width = 0, cache_height = 0;
    unsigned paints = 0, preview_paints = 0;
    studio::ResizeCache cache;
    void display(HDC dc, int width, int height) {
        if (sizing && cache.copy(dc, width, height))
            return;
        HDC buffer = cache.prepare(dc, width, height);
        {
            Graphics frame(buffer ? buffer : dc);
            if (buffer && preview_repaint && !full_repaint && width == cache_width &&
                height == cache_height && !model.spaces.empty()) {
                frame.SetSmoothingMode(SmoothingModeAntiAlias);
                frame.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);
                frame.ScaleTransform(sx, sy);
                frame.SetClip(RectF{330, 48, 905, 893});
                const auto hit_count = hits.size();
                draw_preview(frame);
                hits.resize(hit_count);
                ++preview_paints;
            } else
                paint(frame, width, height);
        }
        cache_width = buffer ? width : 0;
        cache_height = buffer ? height : 0;
        full_repaint = preview_repaint = false;
        if (buffer)
            cache.copy(dc, width, height);
    }
    void paint(Graphics& g, int width, int height) {
        ++paints;
        sx = static_cast<float>(width) / base_width;
        sy = static_cast<float>(height) / base_height;
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);
        g.ScaleTransform(sx, sy);
        hits.clear();
        SolidBrush background(panel);
        g.FillRectangle(&background, 0, 0, base_width, base_height);
        LinearGradientBrush left(RectF(0, 48, 330, 893), color(0x20252e), color(0x181e28), 65.f);
        g.FillRectangle(&left, 0, 48, 330, 893);
        SolidBrush title(color(0x252b35));
        g.FillRectangle(&title, 0, 0, base_width, 48);
        if (brand)
            g.DrawImage(brand.get(), RectF{25, 9, 30, 30});
        text(g, L"Widget Studio", {65, 0, 320, 47}, 20);
        toggle(g, 830, -1, studio::ui::start_with_windows(), start_with_windows, StartWithWindows);
        button(g, {1230, 5, 218, 38}, studio::ui::english ? L"Monitors · Ctrl+M" : L"Мониторы · Ctrl+M", Monitors);
        text(g, L"—", {1478, 0, 64, 47}, 23, ink, false, StringAlignmentCenter);
        hit({1478, 0, 64, 47}, -1);
        text(g, L"□", {1542, 0, 64, 47}, 24, ink, false, StringAlignmentCenter);
        hit({1542, 0, 64, 47}, -2);
        text(g, L"×", {1606, 0, 66, 47}, 30, ink, false, StringAlignmentCenter);
        hit({1606, 0, 66, 47}, -3);
        text(g, studio::ui::my_widgets(), {29, 68, 295, 49}, 32, ink, true);
        text(g, studio::ui::spaces(), {30, 120, 285, 30}, 13, muted, true);
        for (size_t i = static_cast<size_t>(space_offset);
             i < model.spaces.size() && i < static_cast<size_t>(space_offset + visible_spaces); ++i) {
            const float y = 155 + static_cast<float>(static_cast<int>(i) - space_offset) * 76;
            if (i == model.selected) {
                shape(g, {12, y, 306, 70}, color(0x363c48), 11);
                shape(g, {12, y + 9, 5, 52}, blue, 3);
            }
            small_drop(g, {30, y + 4, 62, 62}, model.spaces[i].style, model.spaces[i].tint,
                       model.spaces[i].custom_rgb, model.spaces[i].closed_nebula);
            text(g, model.spaces[i].name, {98, y + 5, 174, 34}, 21);
            const auto phase = model.phase(i);
            const auto dot = phase == Phase::Draft      ? blue
                             : phase == Phase::Modified ? color(0xffc06c)
                                                        : color(0x7be0bc);
            SolidBrush badge(dot);
            g.FillEllipse(&badge, 102.f, y + 47, 8.f, 8.f);
            text(g,
                 phase == Phase::Draft      ? studio::ui::draft()
                 : phase == Phase::Modified ? studio::ui::changed()
                                            : studio::ui::applied(),
                 {115, y + 38, 152, 25}, 15, dot);
            hit({22, y, 245, 70}, Row + static_cast<int>(i) - space_offset);
            eye(g, 276, y + 28, model.spaces[i].visible);
            hit({269, y + 12, 42, 46}, Eye + static_cast<int>(i) - space_offset);
        }
        const float add_y =
            166 + static_cast<float>(std::min<size_t>(model.spaces.size(), visible_spaces)) * 76;
        button(g, {28, add_y, 274, 56}, studio::ui::add(), Add);
        Pen help_ring(muted, 1.8f);
        g.DrawEllipse(&help_ring, 36.f, 876.f, 23.f, 23.f);
        text(g, L"?", {36, 873, 23, 27}, 17, ink, true, StringAlignmentCenter);
        text(g, studio::ui::help(), {69, 860, 111, 55}, 21);
        hit({25, 860, 150, 55}, Help);
        shape(g, {185, 866, 120, 43}, color(0x2d3542), 21, color(0x485261));
        for (int i = 0; i < 2; ++i) {
            RectF box{189.f + 56 * i, 870, 56, 35};
            const bool active = studio::ui::english == (i == 1);
            if (active)
                shape(g, box, blue, 17);
            text(g, i ? L"EN" : L"RU", box, 16, active ? color(0x10243a) : muted, true,
                 StringAlignmentCenter);
            hit(box, i ? English : Russian);
        }
        if (model.spaces.empty()) {
            renderer.detach(window);
            text(g, studio::ui::no_spaces(), {355, 370, 850, 64}, 32, ink, true, StringAlignmentCenter);
            button(g, {640, 465, 280, 56}, studio::ui::create_drop(), Add, true);
            text(g, status, {1250, 785, 408, 45}, 16, muted);
            button(g, {1270, 845, 377, 56}, studio::ui::apply(), Apply, true);
            return;
        }
        draw_preview(g);
        paint_style_selector(g);
        const wchar_t* tabs[]{studio::ui::view(), studio::ui::motion(), studio::ui::shape(),
                              studio::ui::title()};
        const bool editable = model.current().supports_shape();
        const float tab_width = editable ? 96.f : 128.f;
        float selected_x = 1266.f;
        for (int i = 0, column = 0; i <= TabTitle - TabView; ++i) {
            if (!editable && i == TabShape - TabView)
                continue;
            RectF r(1266.f + column++ * tab_width, 126, tab_width, 47);
            if (model.tab == i)
                selected_x = r.X;
            text(g, tabs[i], r, 17, ink, false, StringAlignmentCenter);
            hit(r, TabView + i);
        }
        Pen rule(color(0x303641), 1);
        g.DrawLine(&rule, 1268.f, 174.f, 1647.f, 174.f);
        Pen chosen(blue, 4);
        g.DrawLine(&chosen, selected_x + 10, 170.f, selected_x + tab_width - 10, 170.f);
        auto& s = model.current();
        if (model.tab == 0) {
            text(g, s.cosmic() ? studio::ui::cosmic_tint() : studio::ui::tint(), {1270, 194, 350, 34}, 21);
            const auto rgb = tint_color(s.tint, s.custom_rgb, s.style);
            wchar_t hex[12]{};
            swprintf_s(hex, L"#%06X", rgb);
            shape(g, {1270, 239, 239, 53}, color(0x333944), 10, color(0x4a515e));
            shape(g, {1283, 250, 42, 31}, color(rgb), 6);
            text(g, hex, {1336, 241, 129, 48}, 19);
            text(g, L"…", {1462, 235, 38, 53}, 24, blue);
            hit({1270, 239, 239, 53}, Palette);
            button(g, {1520, 239, 127, 53}, studio::ui::reset(), ResetTint);
            const auto monitor = studio::Diameters::for_space(s);
            auto size_slider = [&](int value, int action_id, float y, const wchar_t* name) {
                const int px = monitor.pixels(value);
                slider(g, y, name, std::to_wstring(px) + L" px", action_id,
                       static_cast<float>(px) / monitor.limit());
            };
            size_slider(s.size, Size, 328, studio::ui::rest());
            size_slider(s.expanded_size, OpenSize, 421, studio::ui::open_size());
            slider(g, 513, studio::ui::transparency(), std::to_wstring(s.transparency) + L"%", Opacity,
                   static_cast<float>(s.transparency) / 100);
            slider(g, 597, s.style == studio::SpaceStyle::Nebula ? studio::ui::flow_strength() :
                           s.cosmic() ? studio::ui::shimmer_strength() : studio::ui::blur(),
                   std::to_wstring(s.blur) + (s.cosmic() ? L"" : L" px"), Blur,
                   static_cast<float>(s.blur) / 36);
            text(g, s.style == studio::SpaceStyle::Nebula ? studio::ui::inward_flow() :
                    s.style == studio::SpaceStyle::Nova ? studio::ui::nova_shimmer() :
                    s.style == studio::SpaceStyle::Eclipse ? studio::ui::eclipse_shimmer() : studio::ui::ripple(),
                 {1270, 691, 304, 47}, 21);
            shape(g, {1587, 699, 60, 32}, s.ripple ? blue : color(0x515866), 16);
            SolidBrush b(ink);
            g.FillEllipse(&b, s.ripple ? 1622.f : 1592.f, 705.f, 20.f, 20.f);
            hit({1270, 690, 384, 50}, Ripple);
            text(g, studio::ui::icons(), {1270, 753, 90, 52}, 19, ink);
            const RectF box{1360, 753, 287, 52};
            shape(g, box, color(0x343b47), 10, color(0x4a5362));
            text(g, icon_name(static_cast<int>(s.icon_mode)), {1374, 753, 230, 52}, 18, ink);
            text(g, L"⌄", {1606, 749, 32, 52}, 22, blue, false, StringAlignmentCenter);
            hit(box, IconMenu);
        } else if (model.tab == TabMotion - TabView) {
            text(g, s.cosmic() ? studio::ui::cosmic_motion() : studio::ui::water_motion(),
                 {1270, 199, 377, 35}, 23, ink, true);
            slider(g, 270, studio::ui::duration(), std::to_wstring(s.duration) + studio::ui::ms(), Duration,
                   static_cast<float>(s.duration - 300) / 1300);
            toggle(g, 1270, 363, studio::ui::open_on_click(), s.open_on_click, OpenOnClick);
            text(g, s.open_on_click ? studio::ui::click_open_hint() : studio::ui::hover_open(),
                 {1270, 414, 377, 31}, 17, muted);
            text(g, s.open_on_click ? studio::ui::click_close_hint() :
                    s.cosmic() ? studio::ui::space_hover_close() : studio::ui::hover_close(),
                 {1270, 444, 377, 31}, 17, muted);
            toggle(g, 1270, 507, studio::ui::lock_position(), s.position_locked, LockPosition);
            text(g, s.position_locked ? studio::ui::lock_hint() : studio::ui::move_hint(),
                 {1270, 556, 377, 31}, 17, muted);
            toggle(g, 1270, 606, studio::ui::snap_grid(), s.snap_to_grid, SnapGrid);
            text(g, studio::ui::grid_hint(), {1270, 657, 377, 33}, 17, muted);
            text(g, s.style == studio::SpaceStyle::Nova ? studio::ui::nova_motion_hint() :
                    s.style == studio::SpaceStyle::Eclipse ? studio::ui::eclipse_motion_hint() :
                    s.cosmic() ? studio::ui::nebula_idle() : studio::ui::idle(),
                 {1270, 737, 377, 35}, 16, muted);
        } else {
            button(g, {1270, 196, 182, 50}, studio::ui::rest(), Closed, !edit_open);
            button(g, {1465, 196, 182, 50}, studio::ui::expanded(), Expanded, edit_open);
            if (model.tab == TabShape - TabView) {
                const bool nebula = s.style == studio::SpaceStyle::Nebula;
                text(g, nebula ? studio::ui::choose_nebula() : studio::ui::choose_outline(),
                     {1270, 269, 377, 33}, nebula ? 19.f : 20.f, ink, true);
                if (nebula) {
                    prepare_nebula_thumbnails();
                    studio::paint_nebula_presets(g, nebula_preset(), nebula_thumbnails);
                } else
                    studio::paint_shape_presets(g, outline());
                for (size_t i = 0; i < studio::shape_presets.size(); ++i)
                    hit(nebula ? studio::nebula_preset_bounds(i) : studio::shape_preset_bounds(i),
                        ShapePresetFirst + static_cast<int>(i));
                pad.paint(g, displayed_outline(), nebula ? RectF(1270, 523, 377, 175) :
                                                          RectF(1270, 450, 377, 248), nebula);
                text(g, studio::ui::auto_close(), {1270, 710, 377, 30}, 17, muted);
                if (s.style == studio::SpaceStyle::Nebula) {
                    button(g, {1270, 756, 224, 49}, studio::ui::infinity(), InfinityShape);
                    button(g, {1505, 756, 142, 49}, studio::ui::reset(), ResetShape);
                } else
                    button(g, {1270, 756, 377, 49}, studio::ui::restore_drop(), ResetShape);
            } else
                title_panel.paint(g, caption(), edit_open ? nullptr : &s.title_below);
        }
        if (!status.empty())
            text(g, status, {1270, 825, 377, 20}, 13, muted);
        button(g, {1270, 845, 377, 56}, studio::ui::apply(), Apply, true);
        paint_style_menu(g);
    }
    int action_at(float x, float y) const {
        if (style_menu_open) {
            if (RectF(1268, 67, 379, 51).Contains(x, y))
                return StyleMenu;
            for (int i = 0; i < 4; ++i)
                if (RectF(1275, 129.f + 62 * i, 365, 60).Contains(x, y))
                    return DropStyle + i;
            return 0;
        }
        for (auto i = hits.rbegin(); i != hits.rend(); ++i)
            if (i->rect.Contains(x, y))
                return i->id;
        return 0;
    }
    void set_slider(int id, float x) {
        if (model.spaces.empty())
            return;
        const float t = std::clamp((x - 1274) / 370, 0.f, 1.f);
        auto& s = model.current();
        if (id == OpenSize)
            preview_row = preview_delta = 0;
        if (id == Size)
            s.size = studio::Diameters::for_space(s).dips(t);
        if (id == OpenSize)
            s.expanded_size = studio::Diameters::for_space(s).dips(t);
        if (id == Opacity)
            s.transparency = static_cast<int>(std::lround(t * 100));
        if (id == Blur)
            s.blur = static_cast<int>(std::lround(t * 36));
        if (id == Duration)
            s.duration = 300 + static_cast<int>(std::lround(t * 1300));
        model.dirty = true;
        status.clear();
        invalidate();
    }
    void ensure_selected_visible() {
        const int selected = static_cast<int>(model.selected);
        if (selected < space_offset)
            space_offset = selected;
        else if (selected >= space_offset + visible_spaces)
            space_offset = selected - visible_spaces + 1;
        space_offset = std::clamp(space_offset, 0,
                                   std::max(0, static_cast<int>(model.spaces.size()) - visible_spaces));
    }
    void sync_shape_tab() {
        if (model.tab == TabShape - TabView && !model.current().supports_shape()) {
            pad.cancel();
            model.tab = 0;
        }
    }
    void watch_current() {
        update_demo();
        if (model.spaces.empty()) {
            folder_watch.reset();
            return;
        }
        sync_shape_tab();
        if (!isolated && window)
            folder_watch.watch(window, model.current());
    }
    void select_space(size_t index) {
        finish_numeric();
        if (index >= model.spaces.size())
            return;
        preview_row = preview_delta = 0;
        model.selected = index;

        status.clear();
        ensure_selected_visible();
        watch_current();
        invalidate();
    }
    int space_at(float x, float y) const {
        if (x < 12 || x > 318 || y < 155)
            return -1;
        const int visible = static_cast<int>((y - 155) / 76);
        if (visible >= visible_spaces || y >= 155 + static_cast<float>(visible) * 76 + 70)
            return -1;
        const int index = space_offset + visible;
        return index < static_cast<int>(model.spaces.size()) ? index : -1;
    }
    void context_menu(POINT point) {
        if (model.spaces.empty())
            return;
        finish_rename();
        SetFocus(window);
        const bool keyboard = point.x == -1 && point.y == -1;
        if (keyboard) {
            ensure_selected_visible();
            invalidate();
            point = {
                static_cast<LONG>(110 * sx),
                static_cast<LONG>(
                    (190 + static_cast<float>(static_cast<int>(model.selected) - space_offset) * 76) * sy)};
            ClientToScreen(window, &point);
        } else {
            POINT client = point;
            ScreenToClient(window, &client);
            const int index = space_at(static_cast<float>(client.x) / sx, static_cast<float>(client.y) / sy);
            if (index < 0)
                return;
            select_space(static_cast<size_t>(index));
        }
        if (isolated)
            return;
        HMENU menu = CreatePopupMenu();
        if (!menu)
            return;
        AppendMenuW(menu, MF_STRING, Rename, studio::ui::rename());
        AppendMenuW(menu, MF_STRING, Duplicate, studio::ui::duplicate());
        if (model.phase(model.selected) != Phase::Draft)
            AppendMenuW(menu, MF_STRING, Restore, studio::ui::restore_folder());
        AppendMenuW(menu, MF_STRING, Remove, studio::ui::remove());
        SetForegroundWindow(window);
        const UINT command =
            TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, point.x, point.y, 0, window, nullptr);
        DestroyMenu(menu);
        if (command)
            action(static_cast<int>(command));
    }
    bool key_action(WPARAM key, bool control, bool shift) {
        if (!model.spaces.empty() && key == VK_F4 && !control && !shift) {
            action(StyleMenu);
            return true;
        }
        if (style_menu_open) {
            if (key == VK_ESCAPE || key == VK_TAB) {
                style_menu_open = false;
                invalidate();
            } else if (key == VK_RETURN || key == VK_SPACE)
                action(DropStyle + style_menu_index);
            else if (key == VK_UP || key == VK_DOWN || key == VK_HOME || key == VK_END) {
                style_menu_index = key == VK_HOME ? 0 : key == VK_END ? 3 :
                    (style_menu_index + (key == VK_UP ? 3 : 1)) % 4;
                invalidate();
            }
            return true;
        }
        if (!control && !shift && !model.spaces.empty() &&
            (key == VK_UP || key == VK_DOWN || key == VK_HOME || key == VK_END ||
             key == VK_PRIOR || key == VK_NEXT)) {
            const auto last = static_cast<std::ptrdiff_t>(model.spaces.size() - 1);
            auto next = static_cast<std::ptrdiff_t>(model.selected);
            if (key == VK_HOME)
                next = 0;
            else if (key == VK_END)
                next = last;
            else
                next += key == VK_UP      ? -1
                        : key == VK_DOWN  ? 1
                        : key == VK_PRIOR ? -visible_spaces
                                          : visible_spaces;
            select_space(static_cast<size_t>(std::clamp(next, std::ptrdiff_t{0}, last)));
            return true;
        }
        if (key == 'M' && control)
            action(Monitors);
        else if (key == VK_F1)
            action(Help);
        else if (key == VK_F2)
            action(Rename);
        else if (key == VK_DELETE)
            action(Remove);
        else if (key == 'S' && control)
            action(Apply);
        else if (key == 'D' && control)
            action(Duplicate);
        else if (key == VK_APPS || (key == VK_F10 && shift))
            context_menu({-1, -1});
        else
            return false;
        return true;
    }
    void begin_rename() {
        finish_numeric();
        if (edit)
            return;
        ensure_selected_visible();
        invalidate();
        edit = CreateWindowExW(
            WS_EX_CLIENTEDGE, L"EDIT", model.current().name.c_str(), WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
            static_cast<int>(103 * sx),
            static_cast<int>(
                (168 + static_cast<float>(static_cast<int>(model.selected) - space_offset) * 76) * sy),
            static_cast<int>(164 * sx), static_cast<int>(37 * sy), window, reinterpret_cast<HMENU>(101),
            GetModuleHandleW(nullptr), nullptr);
        SendMessageW(edit, EM_SETLIMITTEXT, 255, 0);
        SendMessageW(edit, EM_SETSEL, 0, -1);
        SetFocus(edit);
    }
    void finish_rename() {
        if (!edit)
            return;
        wchar_t value[256]{};
        GetWindowTextW(edit, value, 256);
        HWND old = edit;
        edit = nullptr;
        if (!model.rename(value))
            status = studio::ui::name_error();
        else
            status.clear();
        DestroyWindow(old);
        invalidate();
    }
    void cancel_rename() {
        if (!edit)
            return;
        HWND old = edit;
        edit = nullptr;
        DestroyWindow(old);
        invalidate();
    }
    void apply() {
        finish_numeric();
        if (isolated) {
            status = studio::ui::test_status();
            model.mark_applied();
            model.dirty = false;
            return;
        }
        studio::ConfigUpdate guard;
        if (!guard) {
            status = studio::ui::save_error();
            return;
        }
        std::error_code error;
        const auto config = studio::config_path();
        const bool exists = std::filesystem::exists(config, error);
        bool loaded = false;
        const auto latest = studio::load_spaces(config, &loaded, model.load_options());
        if (error || (exists && !loaded)) {
            status = studio::ui::save_error();
            return;
        }
        model.preserve_positions(latest);
        const auto volume = studio::storage_volume(studio::desktop_paths().personal, config);
        for (size_t i = 0; i < model.spaces.size(); ++i) {
            if (!model.originals[i].id.empty() || volume.empty())
                continue;
            auto& space = model.spaces[i];
            space.storage_volume = volume;
            if (!studio::prepare_storage(studio::space_folder(space).parent_path())) {
                status = studio::ui::storage_error();
                return;
            }
        }
        if (!studio::save_spaces(model.spaces)) {
            status = studio::ui::save_error();
            return;
        }
        model.mark_applied();
        model.removed.clear();
        watch_current();
        status = studio::launch_peer(true) ? studio::ui::saved() : studio::ui::startup_error();
        model.dirty = false;
    }
    void action(int id) {
        if (id != StyleMenu)
            style_menu_open = false;
        finish_numeric();
        if (model.spaces.empty() && id > 0 && id != Add && id != Apply && id != Help && id != English &&
            id != Russian && id != Monitors && id != StartWithWindows)
            return;
        if (!model.spaces.empty() && !model.current().supports_shape() &&
            (id == TabShape || id == ResetShape || id == InfinityShape ||
             (id >= ShapePresetFirst && id < ShapePresetFirst + static_cast<int>(studio::shape_presets.size()))))
            return;
        if (edit && id != Rename)
            finish_rename();
        if (id != 0)
            status.clear();
        if (id >= Eye && id < Eye + visible_spaces) {
            const size_t n = static_cast<size_t>(space_offset + id - Eye);
            if (n < model.spaces.size()) {
                model.spaces[n].visible = !model.spaces[n].visible;
                model.dirty = true;
            }
        } else if (id >= Row && id < Row + visible_spaces) {
            const size_t n = static_cast<size_t>(space_offset + id - Row);
            if (n < model.spaces.size()) {
                select_space(n);
            }
        } else if (id >= IconFirst && id < IconFirst + 5) {
            preview_row = preview_delta = 0;
            model.current().icon_mode = static_cast<studio::IconMode>(id - IconFirst);
            model.dirty = true;
        } else if (id == IconMenu && !isolated) {
            HMENU menu = CreatePopupMenu();
            if (menu) {
                for (int i = 0; i < 5; ++i)
                    AppendMenuW(
                        menu, MF_STRING | (i == static_cast<int>(model.current().icon_mode) ? MF_CHECKED : 0),
                        IconFirst + i, icon_name(i));
                POINT p{static_cast<LONG>(1360 * sx), static_cast<LONG>(805 * sy)};
                ClientToScreen(window, &p);
                const int choice =
                    TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY, p.x, p.y, 0, window, nullptr);
                DestroyMenu(menu);
                if (choice)
                    action(choice);
            }
        } else if (id == Palette && !isolated) {
            auto& current = model.current();
            const auto rgb = tint_color(current.tint, current.custom_rgb, current.style);
            static COLORREF colors[16]{};
            CHOOSECOLORW dialog{sizeof(dialog)};
            dialog.hwndOwner = window;
            dialog.rgbResult = RGB(rgb >> 16, (rgb >> 8) & 255, rgb & 255);
            dialog.lpCustColors = colors;
            dialog.Flags = CC_FULLOPEN | CC_RGBINIT | CC_ANYCOLOR;
            if (ChooseColorW(&dialog)) {
                current.custom_rgb = (GetRValue(dialog.rgbResult) << 16) |
                                     (GetGValue(dialog.rgbResult) << 8) | GetBValue(dialog.rgbResult);
                model.dirty = true;
            }
        } else if (id == ResetTint) {
            model.current().custom_rgb = -1;
            model.current().tint = 0;
            model.dirty = true;
        } else if (id == ResetShape) {
            pad.cancel();
            outline() = {};
            if (model.current().style == studio::SpaceStyle::Nebula)
                nebula_preset() = studio::NebulaPreset::Classic;
            model.dirty = true;
        } else if (id == InfinityShape && model.current().style == studio::SpaceStyle::Nebula) {
            pad.cancel();
            outline() = studio::Shape::infinity();
            nebula_preset() = studio::NebulaPreset::Classic;
            model.dirty = true;
        } else if (id >= ShapePresetFirst &&
                   id < ShapePresetFirst + static_cast<int>(studio::shape_presets.size())) {
            pad.cancel();
            const auto index = static_cast<size_t>(id - ShapePresetFirst);
            if (model.current().style == studio::SpaceStyle::Nebula) {
                nebula_preset() = static_cast<studio::NebulaPreset>(index);
                if (nebula_preset() == studio::NebulaPreset::Classic)
                    outline() = {};
            } else
                outline() = studio::make_shape_preset(studio::shape_presets[index]);
            model.dirty = true;
        } else if (id >= TabView && id <= TabTitle) {
            model.tab = id - TabView;
            if (id >= TabShape && simulating) {
                simulating = false;
                transition(edit_open);
            }
            status.clear();
        } else
            switch (id) {
            case StartWithWindows:
                if (isolated || autostart.set(!start_with_windows))
                    start_with_windows = !start_with_windows;
                else
                    status = studio::ui::autostart_error();
                break;
            case Monitors:
                if (!isolated) studio::MonitorPanel::show(window);
                break;
            case Add:
            case Duplicate:
                if (id == Add ? model.add() : model.duplicate()) {
                    ensure_selected_visible();

                    watch_current();
                }
                break;
            case Restore:
                if (!isolated && model.phase(model.selected) != Phase::Draft &&
                    studio::confirm_restore(window, model.originals[model.selected])) {
                    PostMessageW(window, studio::reload_message, 0, 0);
                    if (const auto runtime = FindWindowW(studio::runtime_class, nullptr))
                        PostMessageW(runtime, studio::reload_message, 0, 0);
                }
                break;
            case Remove: {
                const auto folder = studio::space_folder(model.current());
                std::error_code error;
                const bool remains = !isolated && !folder.empty() && std::filesystem::exists(folder, error) &&
                                     !std::filesystem::is_empty(folder, error);
                std::wstring prompt = studio::ui::remove_prompt();
                if (remains)
                    prompt += studio::ui::file_location() + folder.wstring();
                if (isolated || MessageBoxW(window, prompt.c_str(), studio::ui::remove_space(),
                                            MB_YESNO | MB_ICONQUESTION) == IDYES) {
                    model.remove();
                    ensure_selected_visible();

                    watch_current();
                    if (remains) {
                        status = studio::ui::kept_prefix() + folder.wstring();
                        MessageBoxW(window, (studio::ui::kept_folder() + folder.wstring()).c_str(),
                                    studio::ui::kept(), MB_OK | MB_ICONINFORMATION);
                    }
                }
                break;
            }
            case Rename:
                begin_rename();
                break;
            case Apply:
                apply();
                break;
            case Closed:
            case Expanded:
            case Simulate:
                simulating = id == Simulate;
                if (!simulating)
                    edit_open = id == Expanded;
                transition(id == Expanded);
                break;
            case LockPosition:
                model.current().position_locked = !model.current().position_locked;
                model.dirty = true;
                break;
            case OpenOnClick:
                model.current().open_on_click = !model.current().open_on_click;
                model.dirty = true;
                break;
            case SnapGrid:
                model.current().snap_to_grid = !model.current().snap_to_grid;
                model.dirty = true;
                break;
            case Ripple:
                model.current().ripple = !model.current().ripple;
                model.dirty = true;
                break;
            case StyleMenu:
                style_menu_open = !style_menu_open;
                style_menu_index = static_cast<int>(model.current().style);
                pad.cancel();
                break;
            case DropStyle:
            case NebulaStyle:
            case NovaStyle:
            case EclipseStyle: {
                const auto style = static_cast<studio::SpaceStyle>(id - DropStyle);
                if (model.current().style != style) {
                    pad.cancel();
                    preview_row = preview_delta = 0;
                    model.current().style = style;
                    sync_shape_tab();
                    model.dirty = true;
                }
                break;
            }
            case English:
            case Russian: {
                const bool english = id == English;
                if (studio::ui::english == english)
                    break;
                studio::ui::use_language(english);
                // Only translate untouched starter names on first launch, never saved user names.
                const std::array starters{studio::ui::starter, studio::ui::personal, studio::ui::projects};
                for (size_t i = 0; i < model.spaces.size(); ++i) {
                    auto& s = model.spaces[i];
                    if (!model.originals[i].id.empty())
                        continue;
                    for (size_t j = 0; j < starters.size(); ++j)
                        if (s.id == L"default-" + std::to_wstring(j) && s.name == model.originals[i].name) {
                            s.name = model.originals[i].name = starters[j]();
                        }
                }
                if (!isolated) {
                    if (!studio::ui::save_language(studio::ui::language_path(), english))
                        status = studio::ui::preference_error();
                    if (!studio::install_explorer_menu())
                        status = studio::ui::folder_menu_error();
                    if (auto peer = FindWindowW(studio::runtime_class, nullptr))
                        PostMessageW(peer, studio::ui::language_message, english, 0);
                }
                break;
            }
            case Help:
                if (!isolated)
                    MessageBoxW(window, studio::ui::help_body(), studio::ui::help(),
                                MB_OK | MB_ICONINFORMATION);
                break;
            case -1:
                ShowWindow(window, SW_MINIMIZE);
                break;
            case -2:
                ShowWindow(window, IsZoomed(window) ? SW_RESTORE : SW_MAXIMIZE);
                break;
            case -3:
                PostMessageW(window, WM_CLOSE, 0, 0);
                break;
            default:
                break;
            }
        invalidate();
    }
};

LRESULT CALLBACK procedure(HWND window, UINT message, WPARAM wp, LPARAM lp) {
    auto* e = reinterpret_cast<Editor*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        e = static_cast<Editor*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
        e->window = window;
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(e));
    }
    if (!e)
        return DefWindowProcW(window, message, wp, lp);
    switch (message) {
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC dc = BeginPaint(window, &ps);
        RECT r{};
        GetClientRect(window, &r);
        if (r.right > 0 && r.bottom > 0) {
            e->display(dc, r.right, r.bottom);
        }
        EndPaint(window, &ps);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_CTLCOLOREDIT:
        if (reinterpret_cast<HWND>(lp) == e->numeric_edit) {
            const auto dc = reinterpret_cast<HDC>(wp);
            SetTextColor(dc, RGB(244, 245, 248));
            SetBkColor(dc, RGB(30, 34, 43));
            SetDCBrushColor(dc, RGB(30, 34, 43));
            return reinterpret_cast<LRESULT>(GetStockObject(DC_BRUSH));
        }
        break;
    case WM_SETCURSOR:
        if (LOWORD(lp) == HTCLIENT && reinterpret_cast<HWND>(wp) == window) {
            POINT point{};
            GetCursorPos(&point);
            ScreenToClient(window, &point);
            if (!e->style_menu_open && e->numeric_at(point.x / e->sx, point.y / e->sy) != NumericField::None) {
                SetCursor(LoadCursorW(nullptr, IDC_IBEAM));
                return TRUE;
            }
        }
        break;
    case studio::icon_ready:
        e->invalidate();
        return 0;
    case studio::animation_frame:
    case WM_TIMER:
        if (message == WM_TIMER && wp == studio::folder_change) {
            KillTimer(window,studio::folder_change);
            if (!e->model.spaces.empty() && studio::refresh_folder(e->model.current())) {
                e->update_demo();
                e->status = studio::ui::folder_update();
                e->invalidate();
            }
            return 0;
        }
        e->sync_preview_pacer();
        if ((message == studio::animation_frame || wp == studio::animation_frame || wp == 1) &&
            e->pacer.active())
            e->tick();
        return 0;
    case WM_SHOWWINDOW:
        if (!wp)
            e->pacer.stop();
        else
            PostMessageW(window, studio::animation_frame, 0, 0);
        break;
    case studio::reload_message:
        if (!e->isolated) {
            bool loaded = false;
            const auto latest = studio::load_spaces(studio::config_path(), &loaded, e->model.load_options());
            if (!loaded)
                return 0;
            if (!e->model.spaces.empty() &&
                std::none_of(latest.begin(), latest.end(),
                             [&](const auto& s) { return s.id == e->model.current().id; }) &&
                e->model.phase(e->model.selected) != Phase::Draft) {
                e->cancel_rename();
                e->finish_numeric();
            }
            e->model.preserve_positions(latest);
            e->folder_watch.reset();
            e->ensure_selected_visible();
            e->watch_current();
            e->invalidate();
        }
        return 0;
    case studio::folder_change:
        studio::FolderWatch::receive(wp, lp);
        if (!e->isolated && !e->model.spaces.empty())
            SetTimer(window,studio::folder_change,100,nullptr);
        return 0;
    case WM_ENTERSIZEMOVE:
        e->sizing = true;
        e->sync_preview_pacer();
        return 0;
    case WM_EXITSIZEMOVE:
        e->sizing = false;
        e->invalidate();
        return 0;
    case WM_SIZE:
        e->finish_numeric();
        e->invalidate();
        return 0;
    case WM_GETMINMAXINFO: {
        auto* info = reinterpret_cast<MINMAXINFO*>(lp);
        info->ptMinTrackSize = {1000, 620};
        return 0;
    }
    case WM_DPICHANGED: {
        const RECT* r = reinterpret_cast<RECT*>(lp);
        SetWindowPos(window, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    }
    case WM_DISPLAYCHANGE:
        e->pacer.refresh();
        e->invalidate();
        return 0;
    case WM_NCHITTEST: {
        const LRESULT standard = DefWindowProcW(window, message, wp, lp);
        if (standard != HTCLIENT)
            return standard;
        POINT p{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        ScreenToClient(window, &p);
        RECT r{};
        GetClientRect(window, &r);
        const int b = 7;
        if (!IsZoomed(window)) {
            if (p.y < b)
                return p.x < b ? HTTOPLEFT : (p.x > r.right - b ? HTTOPRIGHT : HTTOP);
            if (p.y > r.bottom - b)
                return p.x < b ? HTBOTTOMLEFT : (p.x > r.right - b ? HTBOTTOMRIGHT : HTBOTTOM);
            if (p.x < b)
                return HTLEFT;
            if (p.x > r.right - b)
                return HTRIGHT;
        }
        const int action = e->action_at(static_cast<float>(p.x) / e->sx, static_cast<float>(p.y) / e->sy);
        if (action == Monitors || action == StartWithWindows)
            return HTCLIENT;
        if (static_cast<float>(p.y) < 48 * e->sy && static_cast<float>(p.x) < 1478 * e->sx)
            return HTCAPTION;
        return HTCLIENT;
    }
    case WM_LBUTTONDOWN: {
        SetFocus(window);
        const float x = static_cast<float>(GET_X_LPARAM(lp)) / e->sx,
                    y = static_cast<float>(GET_Y_LPARAM(lp)) / e->sy;
        if (e->style_menu_click(x, y))
            return 0;
        if (e->simulating && !e->model.spaces.empty() && e->model.current().open_on_click &&
            x >= 330 && x < 1235 && y >= 48 && y < 849) {
            e->hover_preview({GET_X_LPARAM(lp), GET_Y_LPARAM(lp)}, true);
            return 0;
        }
        if (const auto field = e->numeric_at(x, y); field != NumericField::None) {
            e->begin_numeric(field);
            return 0;
        }
        if (!e->model.spaces.empty() && e->model.tab == TabShape - TabView && e->pad.begin(x, y)) {
            SetCapture(window);
            e->invalidate();
            return 0;
        }
        if (!e->model.spaces.empty() && e->model.tab == TabTitle - TabView) {
            if (x >= 1260 && y >= 261 && y <= 803) {
                if (e->title_panel.click(window, x, y, e->caption(),
                                         e->edit_open ? nullptr : &e->model.current().title_below)) {
                    e->model.dirty = true;
                    e->invalidate();
                }
                if (e->title_panel.dragging())
                    SetCapture(window);
                return 0;
            }
            if (e->place_caption({GET_X_LPARAM(lp), GET_Y_LPARAM(lp)})) {
                e->positioning = true;
                SetCapture(window);
                return 0;
            }
        }
        const int id = e->action_at(x, y);
        if (id == Size || id == OpenSize || id == Opacity || id == Blur || id == Duration) {
            e->dragging = id;
            SetCapture(window);
            e->set_slider(id, x);
        } else
            e->action(id);
        return 0;
    }
    case WM_MOUSELEAVE:
        e->hover_preview({-1, -1});
        return 0;
    case WM_MOUSEMOVE:
        if (e->style_menu_open) {
            const int id = e->action_at(GET_X_LPARAM(lp) / e->sx, GET_Y_LPARAM(lp) / e->sy);
            if (id >= DropStyle && id <= EclipseStyle && e->style_menu_index != id - DropStyle) {
                e->style_menu_index = id - DropStyle;
                e->invalidate();
            }
            return 0;
        }
        if (e->positioning) {
            e->place_caption({GET_X_LPARAM(lp), GET_Y_LPARAM(lp)});
            return 0;
        }
        if (e->title_panel.dragging()) {
            if (e->title_panel.move(GET_X_LPARAM(lp) / e->sx, GET_Y_LPARAM(lp) / e->sy, e->caption())) {
                e->model.dirty = true;
                e->invalidate();
            }
            return 0;
        }
        if (e->pad.drawing()) {
            e->pad.move(GET_X_LPARAM(lp) / e->sx, GET_Y_LPARAM(lp) / e->sy);
            e->invalidate();
            return 0;
        }
        if (e->simulating) {
            TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, window, 0};
            TrackMouseEvent(&track);
            e->hover_preview({GET_X_LPARAM(lp), GET_Y_LPARAM(lp)});
        }
        if (e->dragging)
            e->set_slider(e->dragging, static_cast<float>(GET_X_LPARAM(lp)) / e->sx);
        return 0;
    case WM_LBUTTONUP:
        if (e->positioning || e->title_panel.dragging()) {
            e->positioning = false;
            e->title_panel.end();
            ReleaseCapture();
        }
        if (e->pad.drawing()) {
            e->pad.move(GET_X_LPARAM(lp) / e->sx, GET_Y_LPARAM(lp) / e->sy);
            e->finish_outline();
            ReleaseCapture();
            e->invalidate();
        }
        if (e->dragging) {
            e->dragging = 0;
            ReleaseCapture();
        }
        return 0;
    case WM_CAPTURECHANGED:
        e->pad.cancel();
        e->positioning = false;
        e->title_panel.end();
        e->dragging = 0;
        return 0;
    case WM_MOUSEWHEEL: {
        if (e->style_menu_open)
            return 0;
        POINT point{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        ScreenToClient(window, &point);
        if (point.x >= 330 * e->sx) {
            e->wheel_preview(point, GET_WHEEL_DELTA_WPARAM(wp));
            return 0;
        }
        const int delta = GET_WHEEL_DELTA_WPARAM(wp) > 0 ? -1 : 1;
        if (static_cast<float>(point.x) < 330 * e->sx)
            e->space_offset = std::clamp(e->space_offset + delta, 0,
                                         std::max(0, static_cast<int>(e->model.spaces.size()) - visible_spaces));
        e->invalidate();
        return 0;
    }
    case WM_COMMAND:
        if (LOWORD(wp) == 102 && HIWORD(wp) == EN_KILLFOCUS)
            e->finish_numeric();
        if (LOWORD(wp) == 101 && HIWORD(wp) == EN_KILLFOCUS)
            e->finish_rename();
        return 0;
    case WM_CONTEXTMENU:
        e->style_menu_open = false;
        e->invalidate();
        e->context_menu({GET_X_LPARAM(lp), GET_Y_LPARAM(lp)});
        return 0;
    case WM_ACTIVATE:
        if (LOWORD(wp) == WA_INACTIVE && e->style_menu_open) {
            e->style_menu_open = false;
            e->invalidate();
        }
        break;
    case WM_SYSKEYDOWN:
        if (wp == VK_DOWN && (lp & (1LL << 29)) && !e->model.spaces.empty()) {
            if (!e->style_menu_open)
                e->action(StyleMenu);
            return 0;
        }
        break;
    case WM_KEYDOWN:
        if (e->key_action(wp, (GetKeyState(VK_CONTROL) & 0x8000) != 0, (GetKeyState(VK_SHIFT) & 0x8000) != 0))
            return 0;
        break;
    case WM_CLOSE:
        e->finish_numeric();
        e->finish_rename();
        if (!e->isolated && e->model.dirty) {
            const int result = MessageBoxW(window, studio::ui::close_question(), L"Widget Studio",
                                           MB_YESNOCANCEL | MB_ICONQUESTION);
            if (result == IDCANCEL)
                return 0;
            if (result == IDYES) {
                e->apply();
                if (e->model.dirty)
                    return 0;
            }
        }
        DestroyWindow(window);
        return 0;
    case WM_DESTROY:
        e->pacer.stop();
        e->finish_numeric(false);
        e->folder_watch.reset();
        PostQuitMessage(0);
        return 0;
    default:
        if (message == studio::raise_message) {
            ShowWindow(window, SW_RESTORE);
            SetForegroundWindow(window);
            return 0;
        }
        break;
    }
    return DefWindowProcW(window, message, wp, lp);
}
bool save_snapshot(Editor& editor, const wchar_t* path) {
    Bitmap bitmap(base_width, base_height, PixelFormat32bppARGB);
    Graphics graphics(&bitmap);
    editor.paint(graphics, base_width, base_height);
    CLSID png{};
    if (CLSIDFromString(L"{557cf406-1a04-11d3-9a73-0000f81ef32e}", &png) != S_OK)
        return false;
    return bitmap.Save(path, &png, nullptr) == Ok;
}
bool numeric_tests(Editor& e) {
    e.isolated = true;
    // Exercise the real child EDIT and window messages without showing the editor or saving settings.
    e.model = Model(studio::defaults());
    for (const auto field :
         {NumericField::ClosedDiameter, NumericField::OpenDiameter, NumericField::Opacity, NumericField::Blur,
          NumericField::Duration, NumericField::TitleSize, NumericField::TitleX, NumericField::TitleY}) {
        e.model.tab = field <= NumericField::Blur       ? 0
                      : field == NumericField::Duration ? TabMotion - TabView
                                                        : TabTitle - TabView;
        const auto rect = e.numeric_rect(field);
        if (e.numeric_at(rect.X + rect.Width / 2, rect.Y + rect.Height / 2) != field)
            return false;
        SendMessageW(e.window, WM_LBUTTONDOWN, MK_LBUTTON,
                     MAKELPARAM(static_cast<int>((rect.X + rect.Width / 2) * e.sx),
                                static_cast<int>((rect.Y + rect.Height / 2) * e.sy)));
        if (!e.numeric_edit || e.numeric_field != field)
            return false;
        SendMessageW(e.numeric_edit, WM_KEYDOWN, VK_ESCAPE, 0);
    }
    if (e.model.dirty || e.numeric_at(1600, 800) != NumericField::None)
        return false;
    if (!e.begin_numeric(NumericField::Opacity) || !e.numeric_edit)
        return false;
    SetWindowTextW(e.numeric_edit, L"99999999999999999999999999");
    SendMessageW(e.numeric_edit, WM_KEYDOWN, VK_RETURN, 0);
    if (e.numeric_edit || e.model.current().transparency != 100 || !e.model.dirty ||
        e.model.phase(0) != Phase::Modified)
        return false;
    e.model = Model(studio::defaults());
    const auto opacity = e.model.current().transparency;
    if (!e.begin_numeric(NumericField::Opacity))
        return false;
    SetWindowTextW(e.numeric_edit, L"-900");
    SendMessageW(e.numeric_edit, WM_KEYDOWN, VK_ESCAPE, 0);
    if (e.numeric_edit || e.model.current().transparency != opacity || e.model.dirty)
        return false;
    if (!e.begin_numeric(NumericField::Opacity))
        return false;
    SetWindowTextW(e.numeric_edit, L"12x");
    SendMessageW(e.window, WM_COMMAND, MAKEWPARAM(102, EN_KILLFOCUS),
                 reinterpret_cast<LPARAM>(e.numeric_edit));
    if (e.numeric_edit || e.model.current().transparency != opacity || e.model.dirty || e.status.empty())
        return false;
    if (!e.begin_numeric(NumericField::Blur))
        return false;
    SetWindowTextW(e.numeric_edit, L"-9");
    SendMessageW(e.window, WM_COMMAND, MAKEWPARAM(102, EN_KILLFOCUS),
                 reinterpret_cast<LPARAM>(e.numeric_edit));
    if (e.numeric_edit || e.model.current().blur != 0)
        return false;
    if (!e.begin_numeric(NumericField::Duration))
        return false;
    SetWindowTextW(e.numeric_edit, L"2000");
    e.action(Apply);
    if (e.numeric_edit || e.model.current().duration != 1600 || e.model.dirty ||
        e.model.phase(0) != Phase::Applied)
        return false;
    for (const auto field : {NumericField::ClosedDiameter, NumericField::OpenDiameter}) {
        if (!e.begin_numeric(field))
            return false;
        SetWindowTextW(e.numeric_edit, L"9999999999999999999999999");
        SendMessageW(e.numeric_edit, WM_KEYDOWN, VK_RETURN, 0);
        const auto monitor = studio::Diameters::for_space(e.model.current());
        const int value =
            field == NumericField::ClosedDiameter ? e.model.current().size : e.model.current().expanded_size;
        if (value != monitor.dips(1.f))
            return false;
    }
    if (!e.begin_numeric(NumericField::ClosedDiameter))
        return false;
    SetWindowTextW(e.numeric_edit, L"240");
    SendMessageW(e.numeric_edit, WM_KEYDOWN, VK_RETURN, 0);
    const auto monitor = studio::Diameters::for_space(e.model.current());
    const int pixels = std::min(240, monitor.limit());
    if (e.model.current().size != monitor.dips(static_cast<float>(pixels) / monitor.limit()))
        return false;
    const studio::Diameters scaled{{0, 0, 1800, 1200}, 144};
    const int scaled_dips = scaled.dips(240.f / scaled.limit());
    if (scaled_dips != 160 || scaled.pixels(scaled_dips) != 240)
        return false;
    e.action(TabTitle);
    e.action(Closed);
    const auto open_title = e.model.current().open_title;
    for (const auto field : {NumericField::TitleSize, NumericField::TitleX, NumericField::TitleY}) {
        if (!e.begin_numeric(field))
            return false;
        SetWindowTextW(e.numeric_edit, field == NumericField::TitleX ? L"-10" : L"9999");
        SendMessageW(e.numeric_edit, WM_KEYDOWN, VK_TAB, 0);
    }
    if (e.caption().size != studio::TitleStyle::max_size || e.caption().x != 0 || e.caption().y != 100 ||
        e.model.current().open_title != open_title)
        return false;
    if (!e.begin_numeric(NumericField::TitleX))
        return false;
    SetWindowTextW(e.numeric_edit, L"25");
    e.action(Expanded);
    if (e.numeric_edit || e.model.current().closed_title.x != 25 || e.caption() != open_title)
        return false;
    e.model = Model(studio::defaults());
    e.model.dirty = false;
    if (!e.begin_numeric(NumericField::Opacity))
        return false;
    SetWindowTextW(e.numeric_edit, std::to_wstring(e.model.current().transparency).c_str());
    SendMessageW(e.numeric_edit, WM_KEYDOWN, VK_RETURN, 0);
    return !e.model.dirty;
}
bool nebula_tests(Editor& e) {
    e.model = Model(studio::defaults());
    e.edit_open = true;
    e.simulating = false;
    e.action(Expanded);
    (void)e.advance_preview(2);
    const auto drop = e.model.current();
    e.action(NebulaStyle);
    auto expected = drop;
    expected.style = studio::SpaceStyle::Nebula;
    if (e.model.current() != expected || e.model.phase(0) != Phase::Modified || !e.nebula_flow())
        return false;
    e.model.dirty = false;
    e.flow.pending = 0;
    const auto start = e.flow.seconds;
    if (e.advance_preview(.01) || !e.advance_preview(.03) || e.flow.seconds <= start || e.model.dirty)
        return false;
    e.flow.seconds = 59.99;
    (void)e.advance_preview(.04);
    if (e.flow.seconds < 0 || e.flow.seconds >= .04 ||
        e.preview_frame().nebula_time != static_cast<float>(e.flow.seconds))
        return false;
    const auto visible_time = e.flow.seconds;
    e.sync_preview_pacer();
    e.tick();
    if (e.pacer.active() || e.flow.seconds != visible_time)
        return false; // The isolated test window remains hidden.
    e.action(Ripple);
    const auto frozen = e.flow.seconds;
    if (e.nebula_flow() || e.advance_preview(1) || e.flow.seconds != frozen)
        return false;
    e.action(Ripple);
    e.model.current().blur = 0;
    if (e.nebula_flow() || e.advance_preview(1) || e.flow.seconds != frozen)
        return false;
    e.model.current().blur = drop.blur;
    e.action(Closed);
    (void)e.advance_preview(2);
    if (e.nebula_flow() || e.preview.needs_frame() || e.advance_preview(.1))
        return false;
    e.action(Simulate);
    e.hover_preview({static_cast<LONG>(782 * e.sx), static_cast<LONG>(487 * e.sy)});
    (void)e.advance_preview(2);
    if (!e.nebula_flow())
        return false;
    e.action(TabShape);
    e.action(Expanded);
    (void)e.advance_preview(2);
    e.action(InfinityShape);
    const auto infinite = studio::Shape::infinity();
    if (e.model.current().open_shape != infinite || e.model.current().closed_shape.custom())
        return false;
    e.action(Closed);
    e.action(InfinityShape);
    if (e.model.current().closed_shape != infinite || e.model.current().open_shape != infinite)
        return false;
    e.action(ResetShape);
    if (e.model.current().closed_shape.custom() || e.model.current().open_shape != infinite)
        return false;
    e.action(Expanded);
    e.action(ResetShape);
    e.action(DropStyle);
    if (e.model.current() != drop || e.nebula_flow())
        return false;
    e.action(NebulaStyle);
    e.action(TabView);
    (void)e.advance_preview(2);
    HDC dc = CreateCompatibleDC(nullptr);
    HBITMAP image = CreateBitmap(1440, 776, 1, 32, nullptr);
    const auto previous = SelectObject(dc, image);
    e.display(dc, 1440, 776);
    const auto full = e.paints, partial = e.preview_paints;
    const auto hit_count = e.hits.size();
    bool valid = e.action_at(1340, 90) == StyleMenu && e.action_at(1530, 90) == StyleMenu &&
                 e.action_at(1370, 715) == Ripple;
    e.invalidate_preview();
    e.display(dc, 1440, 776);
    valid = valid && e.paints == full && e.preview_paints == partial + 1 && e.hits.size() == hit_count;
    e.action(TabShape);
    e.display(dc, 1440, 776);
    valid = valid && e.action_at(1360, 780) == InfinityShape && e.action_at(1570, 780) == ResetShape;
    for (int id : {NovaStyle, EclipseStyle}) {
        e.action(id);
        e.display(dc, 1440, 776);
        valid = valid && e.model.tab != TabShape - TabView && e.action_at(1535, 151) == TabTitle &&
                e.action_at(1399, 151) == TabMotion && e.action_at(1360, 780) != InfinityShape;
        e.action(NebulaStyle);
        e.action(TabShape);
    }
    SelectObject(dc, previous);
    DeleteObject(image);
    DeleteDC(dc);
    return valid;
}
bool nebula_preset_tests(Editor& e) {
    e.model = Model(studio::defaults());
    e.edit_open = true;
    e.simulating = false;
    e.action(NebulaStyle);
    e.action(TabShape);
    e.action(Expanded);
    const auto files = e.model.current().items;
    const auto open_outline = studio::make_shape_preset(studio::ShapePreset::Triangle);
    const auto closed_outline = studio::make_shape_preset(studio::ShapePreset::Square);
    e.model.current().open_shape = open_outline;
    e.model.current().closed_shape = closed_outline;
    for (int i = 1; i < 6; ++i) {
        e.action(ShapePresetFirst + i);
        if (e.model.current().open_nebula != static_cast<studio::NebulaPreset>(i) ||
            e.model.current().closed_nebula != studio::NebulaPreset::Classic ||
            e.model.current().open_shape != open_outline || e.model.current().closed_shape != closed_outline ||
            !e.model.dirty || e.model.current().items != files)
            return false;
    }
    e.action(Closed);
    e.action(ShapePresetFirst + 2);
    if (e.model.current().closed_nebula != studio::NebulaPreset::Helix ||
        e.model.current().open_nebula != studio::NebulaPreset::Crab)
        return false;
    e.action(ShapePresetFirst);
    if (e.model.current().closed_nebula != studio::NebulaPreset::Classic ||
        e.model.current().closed_shape.custom() || e.model.current().open_shape != open_outline)
        return false;
    e.action(ShapePresetFirst + 1);
    e.action(InfinityShape);
    if (e.model.current().closed_nebula != studio::NebulaPreset::Classic ||
        e.model.current().closed_shape != studio::Shape::infinity() ||
        e.model.current().open_nebula != studio::NebulaPreset::Crab)
        return false;
    e.action(ShapePresetFirst + 4);
    e.action(ResetShape);
    if (e.model.current().closed_nebula != studio::NebulaPreset::Classic ||
        e.model.current().closed_shape.custom())
        return false;
    e.action(Expanded);
    Bitmap image(1672, 941);
    Graphics graphics(&image);
    e.hits.clear();
    e.paint(graphics, 1672, 941);
    for (size_t i = 0; i < e.nebula_thumbnails.size(); ++i) {
        const auto bounds = studio::nebula_preset_bounds(i);
        if (!e.nebula_thumbnails[i] ||
            e.action_at(bounds.X + bounds.Width / 2.f, bounds.Y + bounds.Height / 2.f) !=
                ShapePresetFirst + static_cast<int>(i) ||
            e.pad.begin(bounds.X + bounds.Width / 2.f, bounds.Y + bounds.Height / 2.f))
            return false;
    }
    const auto thumbnail = e.nebula_thumbnails[0].get();
    e.prepare_nebula_thumbnails();
    if (e.nebula_thumbnails[0].get() != thumbnail)
        return false;
    // The full editor path must finish drawing and release the selected image preset.
    if (!e.pad.begin(1320, 550))
        return false;
    e.pad.move(1570, 555);
    e.pad.move(1460, 670);
    SendMessageW(e.window, WM_LBUTTONUP, 0,
                 MAKELPARAM(static_cast<int>(1320 * e.sx), static_cast<int>(550 * e.sy)));
    if (e.model.current().open_nebula != studio::NebulaPreset::Classic ||
        !e.model.current().open_shape.custom() || e.model.current().closed_shape.custom() ||
        e.model.current().items != files || e.pad.drawing())
        return false;
    e.action(ShapePresetFirst + 3);
    const auto saved = e.model.current().open_shape;
    e.action(DropStyle);
    e.action(ShapePresetFirst + 1);
    if (studio::selected_shape_preset(e.outline()) != studio::ShapePreset::Square ||
        e.model.current().open_nebula != studio::NebulaPreset::CatsEye)
        return false;
    e.model.current().open_shape = saved;
    e.action(NebulaStyle);
    e.action(TabShape);
    e.hits.clear();
    e.paint(graphics, 1672, 941);
    if (e.action_at(1360, 780) != InfinityShape || e.action_at(1570, 780) != ResetShape ||
        e.action_at(1370, 220) != Closed || e.action_at(1550, 220) != Expanded)
        return false;
    e.action(TabMotion);
    if (e.model.tab != TabMotion - TabView || e.model.current().items != files)
        return false;
    e.model = Model(studio::defaults());
    e.edit_open = true;
    return true;
}
bool style_menu_tests(Editor& e) {
    e.model = Model(studio::defaults());
    e.edit_open = true;
    e.simulating = false;
    e.action(Expanded);
    (void)e.advance_preview(2);
    e.model.current().open_shape = studio::make_shape_preset(studio::ShapePreset::Square);
    e.model.current().closed_shape = studio::make_shape_preset(studio::ShapePreset::Triangle);
    e.model.current().custom_rgb = 0x6298c3;
    const auto original = e.model.current();
    for (int i = 0; i < 4; ++i) {
        e.action(DropStyle + i);
        auto expected = original;
        expected.style = static_cast<studio::SpaceStyle>(i);
        if (e.model.current() != expected || e.nebula_flow() != (i != 0))
            return false;
        if (i >= 2) {
            e.action(TabShape);
            e.action(ResetShape);
            e.action(ShapePresetFirst);
            e.action(InfinityShape);
            if (e.model.tab == TabShape - TabView || e.model.current() != expected)
                return false;
        }
    }
    e.action(DropStyle);
    e.model.dirty = false;
    if (!e.key_action(VK_F4, false, false) || !e.style_menu_open || e.style_menu_index != 0 ||
        e.action_at(1400, 150) != DropStyle || e.action_at(1400, 213) != NebulaStyle ||
        e.action_at(1400, 275) != NovaStyle || e.action_at(1400, 337) != EclipseStyle ||
        e.action_at(1540, 428) != 0)
        return false;
    e.key_action(VK_DOWN, false, false);
    e.key_action(VK_DOWN, false, false);
    if (e.style_menu_index != 2 || e.model.current() != original || e.model.dirty)
        return false;
    e.key_action(VK_ESCAPE, false, false);
    if (e.style_menu_open || e.model.current() != original || e.model.dirty)
        return false;
    e.action(StyleMenu);
    e.key_action(VK_END, false, false);
    e.key_action(VK_RETURN, false, false);
    auto expected = original;
    expected.style = studio::SpaceStyle::Eclipse;
    if (e.style_menu_open || e.model.current() != expected || !e.model.dirty)
        return false;
    e.action(StyleMenu);
    e.key_action(VK_HOME, false, false);
    e.key_action(VK_UP, false, false);
    if (e.style_menu_index != 3 || !e.style_menu_click(1540, 428) || e.style_menu_open ||
        e.model.current() != expected)
        return false;
    e.action(StyleMenu);
    if (!e.style_menu_click(1400, 275) || e.style_menu_open ||
        e.model.current().style != studio::SpaceStyle::Nova)
        return false;
    e.action(StyleMenu);
    e.key_action(VK_TAB, false, false);
    if (e.style_menu_open)
        return false;
    HDC dc = CreateCompatibleDC(nullptr);
    HBITMAP image = CreateBitmap(1440, 776, 1, 32, nullptr);
    const auto previous = SelectObject(dc, image);
    e.action(StyleMenu);
    e.display(dc, 1440, 776);
    bool valid = std::all_of(e.style_thumbnails.begin(), e.style_thumbnails.end(),
                             [](const auto& thumbnail) { return thumbnail != nullptr; });
    for (int i = 0; i < 4; ++i) {
        e.action(DropStyle + i);
        e.action(TabShape);
        e.display(dc, 1440, 776);
        if (i < 2)
            valid = valid && e.action_at(1360, 780) == (i == 1 ? InfinityShape : ResetShape);
        else
            valid = valid && e.action_at(1535, 151) == TabTitle && e.action_at(1360, 780) != ResetShape;
    }
    e.action(DropStyle);
    e.action(TabView);
    SelectObject(dc, previous);
    DeleteObject(image);
    DeleteDC(dc);
    return valid;
}
bool tests(Editor& e) {
    {
        Model drafts(studio::defaults());
        for (auto& initial : drafts.originals)
            initial.id.clear();
        drafts.rename(L"Pending");
        studio::Space converted;
        converted.desktop_folder = L"C:\\Desktop\\Games";
        const studio::Spaces applied{converted};
        Model restored(applied);
        restored.add();
        if (!restored.preserve_positions({}) || restored.spaces.size() != 1 || restored.selected != 0 ||
            restored.phase(0) != Phase::Draft)
            return false;
        if (!drafts.preserve_positions(applied) || drafts.current().name != L"Pending" ||
            drafts.spaces.size() != 4 || drafts.phase(3) != Phase::Applied || !drafts.dirty)
            return false;
        drafts.selected = 3;
        if (!drafts.duplicate() || !drafts.current().desktop_folder.empty())
            return false;
        drafts.selected = 3;
        if (!drafts.remove() || !drafts.preserve_positions(applied) || drafts.spaces.size() != 4)
            return false;
    }
    if (!numeric_tests(e) || !nebula_tests(e) || !nebula_preset_tests(e) || !style_menu_tests(e))
        return false;
    e.model = Model(studio::defaults());
    e.model.tab = 0;
    e.edit_open = true;
    HDC dc = CreateCompatibleDC(nullptr);
    HBITMAP image = CreateBitmap(1720, 1000, 1, 32, nullptr);
    auto previous = SelectObject(dc, image);
    e.display(dc, 1200, 680);
    const auto full = e.paints;
    if (e.action_at(90, 885) != Help || !e.key_action(VK_F1, false, false) || e.model.dirty)
        return false;
    if (e.action_at(1320, 24) != Monitors || !e.key_action('M', true, false) || e.model.dirty)
        return false;
    POINT monitor_button{static_cast<LONG>(1320 * e.sx), static_cast<LONG>(24 * e.sy)};
    ClientToScreen(e.window, &monitor_button);
    if (SendMessageW(e.window, WM_NCHITTEST, 0, MAKELPARAM(monitor_button.x, monitor_button.y)) != HTCLIENT)
        return false;
    POINT toggle{static_cast<LONG>(1175 * e.sx), static_cast<LONG>(24 * e.sy)};
    const auto click = MAKELPARAM(toggle.x, toggle.y);
    ClientToScreen(e.window, &toggle);
    if (!e.start_with_windows || e.action_at(1175, 24) != StartWithWindows ||
        SendMessageW(e.window, WM_NCHITTEST, 0, MAKELPARAM(toggle.x, toggle.y)) != HTCLIENT)
        return false;
    SendMessageW(e.window, WM_LBUTTONDOWN, MK_LBUTTON, click);
    if (e.start_with_windows || e.model.dirty)
        return false;
    e.model = Model({});
    e.action(StartWithWindows);
    if (!e.start_with_windows || e.model.dirty || !e.model.spaces.empty())
        return false;
    e.model = Model(studio::defaults());
    e.sizing = true;
    for (int i = 1; i <= 12; ++i)
        e.display(dc, 1200 + i * 20, 680 + i * 8);
    const bool reused = e.paints == full;
    e.sizing = false;
    e.display(dc, 1440, 776);
    SelectObject(dc, previous);
    DeleteObject(image);
    DeleteDC(dc);
    if (!full || !reused || e.paints != full + 1)
        return false;
    e.model = Model(studio::defaults());
    const auto before = e.model.spaces;
    if (e.action_at(275, 887) != English || e.action_at(211, 887) != Russian)
        return false;
    e.action(English);
    if (!studio::ui::english || std::wstring(e.icon_name(3)) != L"Large" || e.model.dirty ||
        e.model.spaces != before)
        return false;
    e.action(Add);
    if (e.model.current().name != L"Space 4")
        return false;
    const auto draft = e.model.current();
    e.action(Russian);
    if (studio::ui::english || !e.model.dirty || e.model.current() != draft ||
        e.model.phase(3) != Phase::Draft)
        return false;
    e.model = Model(studio::defaults());
    e.model.current().icon_mode = studio::IconMode::Large;
    e.wheel_preview({static_cast<LONG>(782 * e.sx), static_cast<LONG>(487 * e.sy)}, -WHEEL_DELTA);
    if (e.preview_row != 1 || e.model.dirty)
        return false;
    e.select_space(0);
    e.model.current().icon_mode = studio::IconMode::Desktop;
    e.action(Simulate);
    (void)e.preview.advance(studio::drop::Motion::Seconds(2));
    if (e.preview.progress() != 0)
        return false;
    e.hover_preview({static_cast<LONG>(782 * e.sx), static_cast<LONG>(487 * e.sy)});
    (void)e.preview.advance(studio::drop::Motion::Seconds(.3));
    const auto middle = e.preview.progress();
    e.hover_preview({-1, -1});
    (void)e.preview.advance(studio::drop::Motion::Seconds(.08));
    if (middle <= 0 || e.preview.progress() >= middle || e.model.dirty)
        return false;
    (void)e.preview.advance(studio::drop::Motion::Seconds(2));
    e.model.current().open_on_click = true;
    const POINT previewPoint{std::lround(782 * e.sx), std::lround(487 * e.sy)};
    e.hover_preview(previewPoint);
    if (e.model.expanded)
        return false;
    e.hover_preview(previewPoint, true);
    (void)e.preview.advance(studio::drop::Motion::Seconds(2));
    e.hover_preview({-1, -1});
    e.hover_preview({-1, -1}, true);
    e.hover_preview(previewPoint, true);
    if (!e.model.expanded)
        return false;
    const auto topOffset = std::lround(studio::reference_radius(e.preview_frame()) * .8f);
    e.hover_preview({previewPoint.x, previewPoint.y - topOffset}, true);
    if (e.model.expanded)
        return false;
    e.model.current().open_on_click = false;
    e.action(Expanded);
    if (e.model.phase(0) != Phase::Applied)
        return false;
    e.model.current().duration += 10;
    if (e.model.phase(0) != Phase::Modified || e.model.phase(1) != Phase::Applied)
        return false;
    e.model.current().duration -= 10;
    if (e.model.phase(0) != Phase::Applied)
        return false;
    const auto original = e.model.spaces.size();
    e.status = L"stale";
    e.action(Add);
    if (e.model.phase(e.model.selected) != Phase::Draft || !e.model.originals.back().id.empty())
        return false;
    if (e.model.spaces.size() != original + 1 || !e.status.empty() || e.model.current().id.empty())
        return false;
    if (!e.model.rename(L"Тест") || e.model.rename(L"") || e.model.rename(L"   ") ||
        e.model.rename(e.model.spaces.front().name))
        return false;
    e.model.current().items = {{L"Reference", L"C:\\reference.txt", -1}};
    e.model.current().x = 433;
    e.model.current().y = 244;
    e.model.current().tint = 3;
    e.model.current().size = 200;

    const auto source = e.model.current();
    if (!e.key_action('D', true, false))
        return false;
    if (e.model.spaces.size() != original + 2 || e.model.current().id == source.id ||
        e.model.current().name == source.name || e.model.current().x != -1 || e.model.current().y != -1 ||
        e.model.current().tint != source.tint || e.model.current().size != source.size ||
        e.model.current().items.size() != 1 ||
        e.model.current().items.front().path != source.items.front().path)
        return false;
    e.model.current().items.front().name = L"Independent";
    if (e.model.spaces[e.model.selected - 1].items.front().name != L"Reference")
        return false;
    e.action(Duplicate);
    const auto another_name = e.model.current().name;
    e.action(Row + static_cast<int>(original));
    e.action(Duplicate);
    if (e.model.current().name == another_name)
        return false;
    e.action(Row + 2);
    POINT context_point{static_cast<LONG>(300 * e.sx), static_cast<LONG>(165 * e.sy)};
    ClientToScreen(e.window, &context_point);
    e.context_menu(context_point);
    if (e.model.selected != 0 || !e.key_action(VK_APPS, false, false) || !e.key_action(VK_F10, false, true))
        return false;
    if (e.space_at(300, 160) != 0 || e.space_at(20, 230) != -1 || e.space_at(400, 160) != -1)
        return false;
    e.select_space(0);
    if (!e.key_action(VK_F2, false, false) || !e.edit)
        return false;
    SetWindowTextW(e.edit, L"Keyboard rename");
    e.finish_rename();
    if (e.model.current().name != L"Keyboard rename" || e.edit)
        return false;
    if (e.model.selected)
        return false;
    e.action(Eye + static_cast<int>(e.model.selected));
    if (e.model.current().visible)
        return false;
    e.model.current().custom_rgb = 0x336699;
    e.action(IconFirst + 3);
    if (e.model.current().icon_mode != studio::IconMode::Large || !e.preview_frame().grid.columns)
        return false;
    e.action(IconFirst + 4);
    if (e.model.current().icon_mode != studio::IconMode::Adaptive || !e.preview_frame().grid.columns)
        return false;
    e.action(ResetTint);
    e.set_slider(Size, 1644);
    if (e.model.current().custom_rgb != -1 || e.model.current().tint != 0 ||
        e.model.current().size != studio::Diameters::for_space(e.model.current()).dips(1.f))
        return false;
    const int closed = e.model.current().size;
    e.set_slider(OpenSize, 1459);
    if (e.model.current().size != closed || e.model.current().expanded_size == closed)
        return false;
    const auto files = e.model.current().items;
    e.action(TabTitle);
    e.action(Closed);
    (void)e.preview.advance(studio::drop::Motion::Seconds(2));
    if (e.caption().visible || !e.title_panel.click(e.window, 1605, 280, e.caption()) || !e.caption().visible)
        return false;
    if (!e.place_caption({static_cast<LONG>(789 * e.sx), static_cast<LONG>(486 * e.sy)}) ||
        e.caption().x <= 50)
        return false;
    if (!e.title_panel.click(e.window, 1605, 280, e.caption()) || e.caption().visible)
        return false;
    auto& below = e.model.current().title_below;
    const auto internal_x = e.caption().x;
    if (!e.title_panel.click(e.window, 1605, 594, e.caption(), &below) || !below ||
        !e.caption().visible || e.numeric_at(1600, 633) != NumericField::None ||
        e.preview_frame().caption.bottom <= 0 || e.place_caption({0, 0}))
        return false;
    if (!e.title_panel.click(e.window, 1605, 594, e.caption(), &below) || below ||
        e.caption().x != internal_x)
        return false;
    e.caption().visible = false;
    e.action(Expanded);
    if (!e.caption().visible || e.caption().x != 50)
        return false;
    e.action(TabShape);
    Bitmap presetImage(1672, 941);
    Graphics presetGraphics(&presetImage);
    e.action(TabMotion);
    e.hits.clear();
    e.paint(presetGraphics, 1672, 941);
    if (e.action_at(1605, 390) != OpenOnClick || e.action_at(1605, 545) != LockPosition)
        return false;
    e.action(OpenOnClick);
    e.action(LockPosition);
    if (!e.model.current().open_on_click || !e.model.current().position_locked ||
        e.model.originals[e.model.selected].position_locked)
        return false;
    e.action(OpenOnClick);
    e.action(LockPosition);
    if (e.action_at(1605, 633) != SnapGrid)
        return false;
    e.action(SnapGrid);
    if (!e.model.current().snap_to_grid || e.model.originals[e.model.selected].snap_to_grid)
        return false;
    e.action(SnapGrid);
    e.action(TabShape);
    e.hits.clear();
    e.paint(presetGraphics, 1672, 941);
    for (size_t i = 0; i < studio::shape_presets.size(); ++i) {
        const auto bounds = studio::shape_preset_bounds(i);
        const int id = e.action_at(bounds.X + bounds.Width / 2, bounds.Y + bounds.Height / 2);
        if (id != ShapePresetFirst + static_cast<int>(i))
            return false;
        e.action(id);
        if (studio::selected_shape_preset(e.outline()) != studio::shape_presets[i] ||
            e.model.current().closed_shape.custom() || !e.model.dirty)
            return false;
        e.paint(presetGraphics, 1672, 941);
        for (size_t j = 0; j < studio::shape_presets.size(); ++j) {
            const auto card = studio::shape_preset_bounds(j);
            Color fill;
            if (presetImage.GetPixel(static_cast<INT>(card.X + 10), static_cast<INT>(card.Y + 20), &fill) !=
                    Ok ||
                fill.GetValue() != (i == j ? Color(255, 43, 74, 96) : Color(255, 44, 51, 63)).GetValue())
                return false;
        }
    }
    const auto open_preset = e.outline();
    e.action(Closed);
    e.action(ShapePresetFirst);
    if (studio::selected_shape_preset(e.outline()) != studio::ShapePreset::Circle ||
        e.model.current().open_shape != open_preset)
        return false;
    e.action(ResetShape);
    if (studio::selected_shape_preset(e.outline()) || e.model.current().open_shape != open_preset)
        return false;
    e.action(Expanded);
    Bitmap padImage(1672, 941);
    Graphics pg(&padImage);
    e.pad.paint(pg, e.outline(), {1270, 450, 377, 248});
    if (!e.pad.begin(1320, 480))
        return false;
    e.pad.move(1570, 488);
    e.pad.move(1460, 670);
    if (!e.pad.finish(e.outline()) || studio::selected_shape_preset(e.outline()) ||
        !e.model.current().open_shape.custom() || e.model.current().closed_shape.custom())
        return false;
    e.action(ResetShape);
    if (e.outline().custom())
        return false;
    e.action(TabMotion);
    if (e.model.current().items != files || e.model.tab != TabMotion - TabView)
        return false;
    e.action(Closed);
    if (e.model.expanded)
        return false;
    e.action(Expanded);
    studio::Spaces latest = e.model.spaces;
    latest[0].x = 433;
    latest[0].y = 244;
    latest[0].snap_to_grid = true;
    latest[0].position_locked = latest[0].open_on_click = true;
    e.model.spaces[1].position_locked = true; // An unsaved edit must survive a desktop update.
    latest[0].items = {{L"Заметка", L"C:\\notes.txt", -1}};
    e.model.rename(L"Renamed before reload");
    e.model.spaces[0].tint = 4;
    if (!e.model.preserve_positions(latest) || !e.model.spaces[0].snap_to_grid ||
        !e.model.spaces[0].position_locked || !e.model.spaces[0].open_on_click ||
        !e.model.spaces[1].position_locked || e.model.originals[1].position_locked ||
        e.model.spaces[0].x != 433 || e.model.spaces[0].tint != 4 ||
        e.model.spaces[0].items.size() != 1 || e.model.spaces[0].items.front().name != L"Заметка")
        return false;
    const auto before_remove = e.model.spaces.size();
    if (!e.key_action(VK_DELETE, false, false))
        return false;
    if (e.model.spaces.size() != before_remove - 1)
        return false;
    while (e.model.spaces.size() < 256)
        if (!e.model.duplicate())
            return false;
    e.ensure_selected_visible();
    e.action(Duplicate);
    if (e.model.spaces.size() != 257 || e.model.phase(256) != Phase::Draft ||
        e.model.selected < static_cast<size_t>(e.space_offset) ||
        e.model.selected >= static_cast<size_t>(e.space_offset + 8))
        return false;
    e.action(Add);
    if (e.model.spaces.size() != 258)
        return false;
    e.select_space(240);
    const auto visible = e.model.spaces[240].visible;
    e.action(Eye + static_cast<int>(240 - e.space_offset));
    if (e.model.spaces[240].visible == visible || e.model.selected != 240)
        return false;
    e.action(Row + static_cast<int>(241 - e.space_offset));
    if (e.model.selected != 241)
        return false;
    e.key_action(VK_END, false, false);
    if (e.model.selected != 257 || e.space_offset != 250)
        return false;
    e.key_action(VK_PRIOR, false, false);
    if (e.model.selected != 249 || e.space_offset != 249)
        return false;
    e.key_action(VK_HOME, false, false);
    if (e.model.selected != 0 || e.space_offset != 0)
        return false;
    e.key_action(VK_UP, false, false);
    if (e.model.selected != 0)
        return false;
    e.action(Apply);
    e.model.current().items.push_back({L"Folder update", L"C:\\folder-update.txt", -1});
    if (e.model.phase(0) != Phase::Applied)
        return false;
    e.model.current().blur += 1;
    if (e.model.phase(0) != Phase::Modified)
        return false;
    e.model.current().blur -= 1;
    {
        studio::Spaces saved(256);
        Model merged(saved);
        merged.selected = 201;
        merged.dirty = true;
        studio::Spaces bulk_latest;
        for (size_t i = 0; i < saved.size(); i += 2)
            bulk_latest.push_back(saved[i]);
        for (int i = 0; i < 128; ++i) {
            studio::Space s;
            s.restore_path = L"C:\\restored";
            bulk_latest.push_back(std::move(s));
        }
        merged.preserve_positions(bulk_latest);
        if (merged.spaces.size() != 256 || merged.selected != 101 ||
            merged.current().id != saved[202].id || merged.spaces.back().id != bulk_latest.back().id ||
            merged.phase(255) != Phase::Applied)
            return false;
        merged.add();
        const auto surviving_draft = merged.current().id;
        merged.preserve_positions({});
        if (merged.spaces.size() != 1 || merged.current().id != surviving_draft ||
            merged.phase(0) != Phase::Draft)
            return false;
    }
    while (e.model.spaces.size() > 1)
        e.action(Remove);
    const auto final_id = e.model.current().id;
    e.action(Remove);
    if (!e.model.spaces.empty())
        return false;
    e.action(English);
    if (!studio::ui::english || !e.model.spaces.empty())
        return false;
    e.action(Russian);
    e.action(Duplicate);
    if (!e.model.spaces.empty())
        return false;
    e.action(Add);
    if (e.model.spaces.size() != 1 || e.model.current().id == final_id)
        return false;
    e.action(Apply);
    return !e.model.dirty && e.model.phase(0) == Phase::Applied;
}
const wchar_t* convert_from_explorer(const std::filesystem::path& source) {
    if (!studio::valid_package())
        return studio::ui::package_error();
    const auto result = studio::convert_folder(source, studio::desktop_paths(), studio::config_path());
    if (const auto error = studio::conversion_error(result))
        return error;
    if (const auto editor = FindWindowW(studio::studio_class, nullptr))
        PostMessageW(editor, studio::reload_message, 0, 0);
    return studio::launch_peer(true) ? nullptr : studio::ui::startup_error();
}
} // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, LPWSTR, int show) {
    struct OleApartment {
        HRESULT result = OleInitialize(nullptr);
        ~OleApartment() {
            if (SUCCEEDED(result))
                OleUninitialize();
        }
    } apartment;
    if (FAILED(apartment.result)) {
        MessageBoxW(nullptr, studio::ui::ole_error(), L"Widget Studio", MB_OK | MB_ICONERROR);
        return 1;
    }
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    GdiplusStartupInput input;
    ULONG_PTR token = 0;
    if (GdiplusStartup(&token, &input, nullptr) != Ok)
        return 1;
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    int result = 0;
    const bool test = argc > 1 && std::wstring(argv[1]) == L"--test";
    const bool snapshot = argc > 2 && std::wstring(argv[1]) == L"--snapshot";
    if (!test && !snapshot)
        studio::ui::use_language(studio::ui::load_language(studio::ui::language_path()));
    const std::wstring option = argc > 1 ? argv[1] : L"";
    if (option == L"--convert-folder" || option == L"--remove-folder-menu") {
        const wchar_t* error = nullptr;
        if (option == L"--convert-folder")
            error = argc == 3 ? convert_from_explorer(argv[2]) : studio::ui::folder_invalid();
        else if (!studio::remove_explorer_menu())
            error = studio::ui::preference_error();
        if (error)
            MessageBoxW(nullptr, error, L"Widget Studio", MB_OK | MB_ICONERROR);
        LocalFree(argv);
        GdiplusShutdown(token);
        return error ? 7 : 0;
    }
    if (snapshot && std::wstring(argv[argc - 1]) == L"en")
        studio::ui::use_language(true);
    studio::EditorStartup startup;
    if (!test && !snapshot) {
        const auto action = startup.begin();
        if (action == studio::Startup::RuntimeFailed)
            MessageBoxW(nullptr, studio::ui::startup_error(), L"Widget Studio", MB_OK | MB_ICONERROR);
        else if (action != studio::Startup::Open) {
            startup.ready();
            if (action != studio::Startup::Handled) {
                const auto text = action == studio::Startup::InvalidPackage ? studio::ui::package_error()
                                                                            : studio::ui::upgrade_error();
                MessageBoxW(nullptr, text, L"Widget Studio", MB_OK | MB_ICONERROR);
                result = 6;
            }
            LocalFree(argv);
            GdiplusShutdown(token);
            return result;
        }
    }
    {
        Editor editor(test || snapshot ? studio::defaults() : studio::load_spaces());
        if (!test && !snapshot)
            editor.desktop_size = studio::desktop_icon_size();
        std::error_code config_error;
        if (!test && !snapshot && !std::filesystem::exists(studio::config_path(), config_error))
            for (auto& initial : editor.model.originals)
                initial.id.clear();
        if (snapshot) {
            editor.model.spaces[1].blur += 1;
            editor.model.originals[2].id.clear();
            if (argc > 3) {
                const std::wstring style = argv[3];
                if (style == L"style-menu")
                    editor.action(StyleMenu);
                if (style == L"nova" || style == L"nova-rest" || style == L"eclipse" || style == L"eclipse-rest") {
                    editor.model.current().style = style.starts_with(L"nova") ? studio::SpaceStyle::Nova :
                                                                                 studio::SpaceStyle::Eclipse;
                    editor.flow.seconds = 10;
                    if (style.ends_with(L"-rest")) {
                        editor.model.expanded = editor.edit_open = false;
                        editor.preview.set_expanded(false);
                        (void)editor.preview.advance(studio::drop::Motion::Seconds(2));
                    }
                }
                for (size_t i = 0; i < studio::nebula_preset_ids.size(); ++i) {
                    const auto name = std::wstring(L"nebula-") + studio::nebula_preset_ids[i];
                    if (style != name && style != name + L"-rest")
                        continue;
                    auto& sample = editor.model.current();
                    sample.style = studio::SpaceStyle::Nebula;
                    sample.open_nebula = sample.closed_nebula = static_cast<studio::NebulaPreset>(i);
                    editor.model.tab = TabShape - TabView;
                    editor.flow.seconds = 10;
                    if (style.ends_with(L"-rest")) {
                        editor.model.expanded = editor.edit_open = false;
                        editor.preview.set_expanded(false);
                        (void)editor.preview.advance(studio::drop::Motion::Seconds(2));
                    }
                }
                if (style == L"nebula" || style == L"nebula-motion" || style == L"nebula-shape" ||
                    style == L"nebula-rest" || style == L"infinity-rest" ||
                    style == L"infinity") {
                    editor.model.current().style = studio::SpaceStyle::Nebula;
                    editor.flow.seconds = 10;
                    if (style == L"nebula-motion")
                        editor.model.tab = TabMotion - TabView;
                    if (style == L"nebula-shape" || style == L"infinity")
                        editor.model.tab = TabShape - TabView;
                    if (style == L"infinity")
                        editor.model.current().open_shape = studio::Shape::infinity();
                    if (style == L"nebula-rest" || style == L"infinity-rest") {
                        editor.model.expanded = editor.edit_open = false;
                        if (style == L"infinity-rest") {
                            editor.model.tab = TabShape - TabView;
                            editor.model.current().closed_shape = studio::Shape::infinity();
                        }
                        editor.preview.set_expanded(false);
                        (void)editor.preview.advance(studio::drop::Motion::Seconds(2));
                    }
                }
            }
            if (argc > 3 && std::wstring(argv[3]) == L"motion")
                editor.model.tab = TabMotion - TabView;
            if (argc > 3 && std::wstring(argv[3]) == L"shape")
                editor.model.tab = TabShape - TabView;
            if (argc > 3 && (std::wstring(argv[3]) == L"title" || std::wstring(argv[3]) == L"caption")) {
                if (std::wstring(argv[3]) == L"caption") {
                    auto& sample = editor.model.current();
                    sample.closed_title.visible = sample.title_below = true;
                    sample.closed_shape = studio::make_shape_preset(studio::ShapePreset::Square);
                }
                editor.model.tab = TabTitle - TabView;
                editor.model.expanded = editor.edit_open = false;
                editor.preview.set_expanded(false);
                (void)editor.preview.advance(studio::drop::Motion::Seconds(2));
            }
        }
        if (snapshot)
            result = save_snapshot(editor, argv[2]) ? 0 : 2;
        else {
            WNDCLASSEXW wc{};
            wc.cbSize = sizeof(wc);
            wc.lpfnWndProc = procedure;
            wc.hInstance = instance;
            wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
            wc.lpszClassName = test ? L"WidgetStudio.Editor.Test" : studio::studio_class;
            wc.style = CS_DBLCLKS;
            if (!studio::set_app_icons(wc, instance) || !RegisterClassExW(&wc))
                result = 3;
            else {
                RECT area{};
                SystemParametersInfoW(SPI_GETWORKAREA, 0, &area, 0);
                const int width = std::min<int>(base_width, area.right - area.left);
                const int height = std::min<int>(base_height, area.bottom - area.top);
                HWND window = CreateWindowExW(WS_EX_APPWINDOW, wc.lpszClassName, L"Widget Studio",
                                              WS_POPUP | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX,
                                              (area.left + area.right - width) / 2,
                                              (area.top + area.bottom - height) / 2, width, height, nullptr,
                                              nullptr, instance, &editor);
                if (!window)
                    result = 4;
                else if (test) {
                    result = tests(editor) && studio::MonitorPanel::test(window) && GetClassLongPtrW(window, GCLP_HICON) &&
                                     GetClassLongPtrW(window, GCLP_HICONSM)
                                 ? 0
                                 : 5;
                    DestroyWindow(window);
                } else {
                    startup.ready();
                    if (option != L"--no-folder-menu") {
                        if (!studio::install_explorer_menu())
                            editor.status = studio::ui::folder_menu_error();
                        const auto enabled = editor.autostart.initialize();
                        editor.start_with_windows = enabled.value_or(false);
                        if (!enabled)
                            editor.status = studio::ui::autostart_error();
                    }
                    editor.watch_current();
                    ShowWindow(window, show);
                    UpdateWindow(window);
                    MSG message{};
                    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
                        if (editor.edit && message.message == WM_KEYDOWN &&
                            (message.wParam == VK_RETURN || message.wParam == VK_ESCAPE)) {
                            if (message.wParam == VK_ESCAPE)
                                editor.cancel_rename();
                            else
                                editor.finish_rename();
                            SetFocus(window);
                            continue;
                        }
                        TranslateMessage(&message);
                        DispatchMessageW(&message);
                    }
                }
            }
        }
    }
    if (argv)
        LocalFree(argv);
    GdiplusShutdown(token);
    return result;
}
