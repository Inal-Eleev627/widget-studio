#include "core/spaces.hpp"
#include "resize_cache.hpp"
#include "core/folder_drop.hpp"
#include "graphics/drop_renderer.hpp"
#include "widgets/drop/motion.hpp"
#include <windows.h>
#include <windowsx.h>
#include <objidl.h>
#include <ole2.h>
#include <gdiplus.h>
#include <commdlg.h>
#include <shellapi.h>
#include <algorithm>
#include <cmath>
#include <memory>
#include <string>
#include <vector>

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
    OpenFolder,
    Apply,
    Settings,
    Closed,
    Expanded,
    TabView,
    TabFiles,
    TabMotion,
    AddFile,
    RemoveFile,
    Ripple,
    Size,
    Opacity,
    Blur,
    Duration,
    Accent = 100,
    Row = 200,
    Eye = 300,
    File = 400
};
struct Model {
    studio::Spaces spaces;
    studio::Spaces originals;
    size_t selected = 0;
    int tab = 0, selected_file = -1;
    bool expanded = true, dirty = false;
    explicit Model(studio::Spaces value) : spaces(std::move(value)), originals(spaces) {}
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
        selected_file = -1;
        dirty = true;
    }
    bool duplicate() {
        if (spaces.size() >= studio::max_spaces)
            return false;
        auto copy = current();
        const auto stem = copy.name;
        size_t number = 1;
        do {
            const auto suffix = number == 1 ? L" — копия" : L" — копия " + std::to_wstring(number);
            copy.name = stem.substr(0, 48 - suffix.size()) + suffix;
            ++number;
        } while (name_exists(copy.name));
        copy.id = studio::new_space_id();
        copy.x = copy.y = -1;
        append(std::move(copy));
        return true;
    }
    bool add() {
        if (spaces.size() >= studio::max_spaces)
            return false;
        studio::Space s;
        size_t suffix = spaces.size() + 1;
        do {
            s.name = L"Пространство " + std::to_wstring(suffix++);
        } while (name_exists(s.name));
        s.id = studio::new_space_id();
        append(std::move(s));
        return true;
    }
    bool remove() {
        if (spaces.empty())
            return false;
        spaces.erase(spaces.begin() + static_cast<std::ptrdiff_t>(selected));
        originals.erase(originals.begin() + static_cast<std::ptrdiff_t>(selected));
        selected = spaces.empty() ? 0 : std::min(selected, spaces.size() - 1);
        selected_file = -1;
        dirty = true;
        return true;
    }
    bool rename(const std::wstring& value) {
        const auto first = value.find_first_not_of(L" \t\r\n");
        if (first == std::wstring::npos)
            return false;
        const auto name = value.substr(first, value.find_last_not_of(L" \t\r\n") - first + 1);
        if (name.size() > 48 || name_exists(name, &current()) ||
            std::any_of(name.begin(), name.end(), [](wchar_t c) { return c < L' '; }))
            return false;
        current().name = name;
        dirty = true;
        return true;
    }
    bool preserve_positions(const studio::Spaces& latest) {
        auto merged = spaces;
        auto base_snapshot = originals;
        auto contains = [](const auto& items, const studio::Item& item) {
            return std::any_of(items.begin(), items.end(), [&](const auto& other) {
                return other.sample == item.sample && !_wcsicmp(other.path.c_str(), item.path.c_str());
            });
        };
        for (size_t i = 0; i < spaces.size(); ++i) {
            const auto old = std::find_if(latest.begin(), latest.end(), [&](const auto& s) {
                return !originals[i].id.empty() && s.id == originals[i].id;
            });
            if (old != latest.end()) {
                merged[i].x = old->x;
                merged[i].y = old->y;
                // Include changes made on the desktop since this editing session began.
                const auto& base = originals[i].items;
                auto& items = merged[i].items;
                std::erase_if(
                    items, [&](const auto& it) { return contains(base, it) && !contains(old->items, it); });
                for (const auto& item : old->items)
                    if (!contains(base, item) && !contains(items, item))
                        items.push_back(item);
                if (items.size() > studio::max_items)
                    return false;
                base_snapshot[i].items = old->items;
            }
        }
        // Preserve Space addresses while OLE holds the destination during before_drop.
        for (size_t i = 0; i < spaces.size(); ++i)
            spaces[i] = std::move(merged[i]);
        originals = std::move(base_snapshot);
        return true;
    }
};
struct Editor {
    Model model;
    studio::Renderer renderer;
    std::unique_ptr<Bitmap> landscape;
    HWND window = nullptr, edit = nullptr;
    std::vector<Hit> hits;
    float sx = 1, sy = 1;
    int dragging = 0;
    int space_offset = 0, file_offset = 0;
    std::wstring status;
    bool isolated = false;
    studio::FolderDrop folder_drop;
    studio::FolderWatch folder_watch;
    studio::drop::Motion preview;
    ULONGLONG last_tick = 0;
    void tick() {
        if (model.spaces.empty()) {
            KillTimer(window, 1);
            return;
        }
        const auto now = GetTickCount64();
        const double elapsed = static_cast<double>(now - last_tick) / 1000.;
        last_tick = now;
        if (preview.advance(studio::drop::Motion::Seconds(elapsed * 840 / model.current().duration)))
            invalidate();
        if (!preview.needs_frame())
            KillTimer(window, 1);
    }
    explicit Editor(studio::Spaces spaces) : model(std::move(spaces)) {
        preview.set_expanded(true);
        (void)preview.advance(studio::drop::Motion::Seconds(2));
        wchar_t path[MAX_PATH]{};
        GetModuleFileNameW(nullptr, path, MAX_PATH);
        const auto asset = std::filesystem::path(path).parent_path() / L"assets" / L"lake.png";
        auto image = std::make_unique<Bitmap>(asset.c_str());
        if (image->GetLastStatus() == Ok)
            landscape = std::move(image);
    }
    void invalidate() {
        if (window)
            InvalidateRect(window, nullptr, FALSE);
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
    void eye(Graphics& g, float x, float y, bool visible) {
        Pen p(visible ? ink : muted, 2);
        g.DrawArc(&p, x, y, 23.f, 15.f, 0.f, 180.f);
        g.DrawArc(&p, x, y, 23.f, 15.f, 180.f, 180.f);
        g.DrawEllipse(&p, x + 8, y + 4, 7.f, 7.f);
        if (!visible)
            g.DrawLine(&p, x, y + 18, x + 24, y - 3);
    }
    void small_drop(Graphics& g, RectF r, int tint) {
        constexpr unsigned colors[]{0x7ab8ee, 0xb3a0e9, 0xf5b89f, 0x71d9bf, 0xf49ab9};
        LinearGradientBrush b(r, color(colors[std::clamp(tint, 0, 4)]), color(0x223952), 45.f);
        g.FillEllipse(&b, r);
        Pen rim(color(0xe0f3ff, 190), 1.6f);
        g.DrawEllipse(&rim, r);
        Pen glint(color(0xffffff, 110), 2.5f);
        g.DrawArc(&glint, r.X + 4, r.Y + 4, r.Width - 9, r.Height - 9, 200, 70);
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
    void draw_preview(Graphics& g) {
        const RectF area(330, 48, 905, 893);
        if (landscape) {
            const float iw = static_cast<float>(landscape->GetWidth()),
                        ih = static_cast<float>(landscape->GetHeight());
            const float scale = std::max(area.Width / iw, area.Height / ih);
            const float cw = area.Width / scale, ch = area.Height / scale;
            g.DrawImage(landscape.get(), area, (iw - cw) / 2, (ih - ch) / 2, cw, ch, UnitPixel);
        } else {
            LinearGradientBrush bg(area, color(0x7f6d99), color(0x153753), 90.f);
            g.FillRectangle(&bg, area);
        }
        studio::Frame f;
        f.notify = window;
        const float fit = std::min(774 * sy, 862 * sx);
        const float side = fit * std::min(1.f + .52f * (1.f - static_cast<float>(preview.progress())),
                                          model.current().size / 144.f);
        f.side = std::max(1, static_cast<int>(side));
        f.progress = static_cast<float>(preview.progress());
        if (model.expanded && preview.needs_frame()) {
            f.hover = {f.side / 2, f.side / 2};
            f.ripple = std::min(1.f, f.progress * 1.35f);
        }
        const HBITMAP image = renderer.draw(model.current(), f);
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
            DeleteObject(image);
        }
        const bool demo = std::any_of(model.current().items.begin(), model.current().items.end(),
                                      [](const auto& item) { return item.path.empty(); });
        if (demo) {
            shape(g, {355, 65, 283, 31}, color(0x182233, 170), 8);
            text(g, L"Предпросмотр · демо-файлы", {369, 65, 260, 31}, 15, ink);
        }
        shape(g, {613, 849, 356, 57}, color(0x28364c, 220), 28, color(0x6e7c96));
        shape(g, {model.expanded ? 784.f : 619.f, 855, model.expanded ? 179.f : 165.f, 44}, blue, 24);
        text(g, L"В покое", {619, 855, 165, 44}, 20, model.expanded ? ink : color(0x0b1624), false,
             StringAlignmentCenter);
        text(g, L"При наведении", {784, 855, 179, 44}, 20, model.expanded ? color(0x0b1624) : ink, false,
             StringAlignmentCenter);
        hit({619, 849, 165, 57}, Closed);
        hit({784, 849, 185, 57}, Expanded);
    }
    bool sizing=false;
    unsigned paints=0;
    studio::ResizeCache cache;
    void display(HDC dc,int width,int height) {
        if(sizing && cache.copy(dc,width,height)) return;
        HDC buffer=cache.prepare(dc,width,height);
        {
            Graphics frame(buffer?buffer:dc);
            paint(frame,width,height);
        }
        if(buffer) cache.copy(dc,width,height);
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
        small_drop(g, {30, 12, 19, 23}, 0);
        text(g, L"Widget Studio", {65, 0, 320, 47}, 20);
        text(g, L"—", {1478, 0, 64, 47}, 23, ink, false, StringAlignmentCenter);
        hit({1478, 0, 64, 47}, -1);
        text(g, L"□", {1542, 0, 64, 47}, 24, ink, false, StringAlignmentCenter);
        hit({1542, 0, 64, 47}, -2);
        text(g, L"×", {1606, 0, 66, 47}, 30, ink, false, StringAlignmentCenter);
        hit({1606, 0, 66, 47}, -3);
        text(g, L"Мои виджеты", {29, 68, 295, 49}, 32, ink, true);
        text(g, L"ПРОСТРАНСТВА", {30, 120, 285, 30}, 13, muted, true);
        for (size_t i = static_cast<size_t>(space_offset);
             i < model.spaces.size() && i < static_cast<size_t>(space_offset + 8); ++i) {
            const float y = 155 + static_cast<float>(static_cast<int>(i) - space_offset) * 76;
            if (i == model.selected) {
                shape(g, {12, y, 306, 70}, color(0x363c48), 11);
                shape(g, {12, y + 9, 5, 52}, blue, 3);
            }
            small_drop(g, {36, y + 10, 50, 50}, model.spaces[i].tint);
            text(g, model.spaces[i].name, {107, y, 164, 70}, 23);
            hit({22, y, 245, 70}, Row + static_cast<int>(i));
            eye(g, 276, y + 28, model.spaces[i].visible);
            hit({269, y + 12, 42, 46}, Eye + static_cast<int>(i));
        }
        const float add_y = 166 + static_cast<float>(std::min<size_t>(model.spaces.size(), 8)) * 76;
        button(g, {28, add_y, 274, 56}, L"＋  Добавить виджет", Add);
        text(g, L"⚙  Настройки", {36, 860, 260, 55}, 21);
        hit({25, 860, 280, 55}, Settings);
        if (model.spaces.empty()) {
            text(g, L"Пространств пока нет", {355, 370, 850, 64}, 32, ink, true, StringAlignmentCenter);
            button(g, {640, 465, 280, 56}, L"Создать каплю", Add, true);
            text(g, status, {1250, 785, 408, 45}, 16, muted);
            button(g, {1270, 845, 377, 56}, L"Применить", Apply, true);
            return;
        }
        draw_preview(g);
        text(g, L"Капля", {1268, 67, 360, 51}, 32, ink, true);
        const wchar_t* tabs[]{L"Вид", L"Файлы", L"Движение"};
        for (int i = 0; i < 3; ++i) {
            RectF r(1267 + static_cast<float>(i) * 120, 126, 120, 47);
            text(g, tabs[i], r, 21, ink, false, StringAlignmentCenter);
            hit(r, TabView + i);
        }
        Pen rule(color(0x303641), 1);
        g.DrawLine(&rule, 1268.f, 174.f, 1647.f, 174.f);
        Pen chosen(blue, 4);
        g.DrawLine(&chosen, 1268.f + static_cast<float>(model.tab) * 120, 170.f,
                   1344.f + static_cast<float>(model.tab) * 120, 170.f);
        auto& s = model.current();
        if (model.tab == 0) {
            text(g, L"Материал", {1270, 198, 350, 34}, 21);
            shape(g, {1270, 238, 377, 47}, color(0x333944), 8, color(0x4a515e));
            text(g, L"Вода", {1288, 238, 300, 47}, 21);
            text(g, L"Оттенок", {1270, 310, 350, 34}, 21);
            constexpr unsigned colors[]{0x72c8fa, 0xb5a0e8, 0xffbb98, 0x78dfc3, 0xf6a0c3};
            for (int i = 0; i < 5; ++i) {
                const float x = 1296 + static_cast<float>(i) * 58;
                SolidBrush b(color(colors[i]));
                g.FillEllipse(&b, x - 19, 357.f, 38.f, 38.f);
                if (s.tint == i) {
                    Pen p(blue, 3);
                    g.DrawEllipse(&p, x - 23, 353.f, 46.f, 46.f);
                }
                hit({x - 25, 351, 50, 50}, Accent + i);
            }
            slider(g, 428, L"Размер", std::to_wstring(s.size) + L" px", Size,
                   static_cast<float>(s.size - 80) / 140);
            slider(g, 513, L"Прозрачность", std::to_wstring(s.transparency) + L"%", Opacity,
                   static_cast<float>(s.transparency) / 100);
            slider(g, 597, L"Размытие", std::to_wstring(s.blur) + L" px", Blur,
                   static_cast<float>(s.blur) / 36);
            text(g, L"Рябь при наведении", {1270, 691, 304, 47}, 21);
            shape(g, {1587, 699, 60, 32}, s.ripple ? blue : color(0x515866), 16);
            SolidBrush b(ink);
            g.FillEllipse(&b, s.ripple ? 1622.f : 1592.f, 705.f, 20.f, 20.f);
            hit({1580, 690, 74, 50}, Ripple);
        } else if (model.tab == 1) {
            text(g, L"Файлы пространства", {1270, 199, 377, 35}, 23, ink, true);
            text(g, L"Перенос в каплю · Ctrl для копирования", {1270, 239, 377, 32}, 16, muted);
            for (size_t i = static_cast<size_t>(file_offset);
                 i < s.items.size() && i < static_cast<size_t>(file_offset + 10); ++i) {
                const float y = 286 + static_cast<float>(static_cast<int>(i) - file_offset) * 43;
                if (static_cast<int>(i) == model.selected_file)
                    shape(g, {1270, y, 377, 40}, color(0x38485e), 7);
                text(g, s.items[i].name, {1282, y, 350, 40}, 18);
                hit({1270, y, 377, 40}, File + static_cast<int>(i));
            }
            button(g, {1270, 746, 227, 48}, L"＋ Добавить ссылку", AddFile);
            const bool disk_item = model.selected_file >= 0 &&
                                   static_cast<size_t>(model.selected_file) < s.items.size() &&
                                   studio::managed_item(s, s.items[static_cast<size_t>(model.selected_file)]);
            button(g, {1507, 746, 140, 48}, disk_item ? L"Проводник" : L"Убрать", RemoveFile);
            text(g, L"Открыть папку пространства", {1270, 798, 377, 27}, 16, blue);
            hit({1270, 796, 377, 31}, OpenFolder);
        } else {
            text(g, L"Движение воды", {1270, 199, 377, 35}, 23, ink, true);
            slider(g, 270, L"Длительность", std::to_wstring(s.duration) + L" мс", Duration,
                   static_cast<float>(s.duration - 300) / 1300);
            text(g, L"Наведение раскрывает пространство.", {1270, 377, 377, 35}, 18, muted);
            text(g, L"Уход курсора собирает каплю.", {1270, 414, 377, 35}, 18, muted);
            text(g, L"В покое анимация не расходует CPU.", {1270, 451, 377, 35}, 17, muted);
        }
        if (!status.empty())
            text(g, status, {1270, 825, 377, 20}, 13, muted);
        button(g, {1270, 845, 377, 56}, L"Применить", Apply, true);
    }
    int action_at(float x, float y) const {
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
        if (id == Size)
            s.size = 80 + static_cast<int>(std::lround(t * 140));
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
        else if (selected >= space_offset + 8)
            space_offset = selected - 7;
        space_offset = std::clamp(space_offset, 0, std::max(0, static_cast<int>(model.spaces.size()) - 8));
    }
    void watch_current() {
        if (model.spaces.empty()) {
            folder_watch.reset();
            return;
        }
        if (!isolated && window)
            folder_watch.watch(window, model.current());
    }
    void select_space(size_t index) {
        if (index >= model.spaces.size())
            return;
        model.selected = index;
        model.selected_file = -1;
        file_offset = 0;
        status.clear();
        ensure_selected_visible();
        watch_current();
        invalidate();
    }
    int space_at(float x, float y) const {
        if (x < 12 || x > 318 || y < 155)
            return -1;
        const int visible = static_cast<int>((y - 155) / 76);
        if (visible >= 8 || y >= 155 + static_cast<float>(visible) * 76 + 70)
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
        AppendMenuW(menu, MF_STRING, Rename, L"Переименовать\tF2");
        AppendMenuW(menu, MF_STRING | (model.spaces.size() >= studio::max_spaces ? MF_GRAYED : 0), Duplicate,
                    L"Дублировать\tCtrl+D");
        AppendMenuW(menu, MF_STRING, Remove, L"Удалить\tDelete");
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(menu, MF_STRING, OpenFolder, L"Открыть папку пространства");
        SetForegroundWindow(window);
        const UINT command =
            TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, point.x, point.y, 0, window, nullptr);
        DestroyMenu(menu);
        if (command)
            action(static_cast<int>(command));
    }
    bool persist_before_disk_action() {
        finish_rename();
        if (isolated)
            return false;
        if (!model.preserve_positions(studio::load_spaces())) {
            status = L"Уберите лишние файлы. Лимит 36";
            invalidate();
            return false;
        }
        if (!studio::save_spaces(model.spaces)) {
            status = L"Не удалось сохранить пространство";
            invalidate();
            return false;
        }
        model.originals = model.spaces;
        model.dirty = false;
        status = L"Настройки сохранены для операции с файлами";
        if (const HWND runtime = FindWindowW(studio::runtime_class, nullptr))
            PostMessageW(runtime, studio::reload_message, 0, 0);
        watch_current();
        invalidate();
        return true;
    }
    void folder_changed() {
        if (isolated)
            return;
        model.tab = 1;
        model.selected_file = -1;
        file_offset = 0;
        // The destination identity was saved before Shell received the drop. Files remain discoverable
        // after a failed settings write or an immediate close because loading always rescans the folder.
        if (studio::save_spaces(model.spaces)) {
            model.originals = model.spaces;
            model.dirty = false;
            status = L"Содержимое папки обновлено";
        } else {
            model.dirty = true;
            status = L"Файлы на диске. Настройки не сохранены";
        }
        if (const HWND runtime = FindWindowW(studio::runtime_class, nullptr))
            PostMessageW(runtime, studio::reload_message, 0, 0);
        watch_current();
        invalidate();
    }
    void attach_drop() {
        if (!folder_drop.attach(
                window, [this]() { return model.spaces.empty() ? nullptr : &model.current(); },
                [this]() { folder_changed(); },
                [this](POINT point) {
                    const float x = static_cast<float>(point.x) / sx;
                    const float y = static_cast<float>(point.y) / sy;
                    return x >= 330 && x < 1235 && y >= 48 && y < 840;
                },
                {}, [this]() { return persist_before_disk_action(); }))
            status = L"Перетаскивание недоступно. Откройте папку пространства";
        watch_current();
    }
    void open_folder() {
        if (isolated)
            return;
        if (!persist_before_disk_action())
            return;
        if (!studio::ensure_folder(model.current())) {
            status = L"Не удалось создать папку пространства";
            return;
        }
        const auto folder = studio::space_folder(model.current());
        if (reinterpret_cast<INT_PTR>(
                ShellExecuteW(window, L"open", folder.c_str(), nullptr, nullptr, SW_SHOWNORMAL)) <= 32)
            status = L"Не удалось открыть папку пространства";
        else
            status.clear();
        watch_current();
    }
    bool key_action(WPARAM key, bool control, bool shift) {
        if (key == VK_F2)
            action(Rename);
        else if (key == VK_DELETE)
            action(model.tab == 1 && model.selected_file >= 0 ? RemoveFile : Remove);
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
    void files_dialog() {
        wchar_t buffer[32768]{};
        OPENFILENAMEW dialog{};
        dialog.lStructSize = sizeof(dialog);
        dialog.hwndOwner = window;
        dialog.lpstrFilter = L"Все файлы\0*.*\0\0";
        dialog.lpstrFile = buffer;
        dialog.nMaxFile = 32768;
        dialog.Flags = OFN_EXPLORER | OFN_ALLOWMULTISELECT | OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR;
        if (!GetOpenFileNameW(&dialog))
            return;
        const std::filesystem::path first(buffer);
        const wchar_t* next = buffer + wcslen(buffer) + 1;
        bool changed = false;
        if (*next == 0)
            changed = studio::add_file(model.current(), first.wstring());
        else
            while (*next) {
                changed = studio::add_file(model.current(), (first / next).wstring()) || changed;
                next += wcslen(next) + 1;
            }
        if (changed) {
            model.dirty = true;
            status.clear();
        } else
            status = L"Ссылка уже добавлена или достигнут лимит 36";
    }
    void begin_rename() {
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
        SendMessageW(edit, EM_SETLIMITTEXT, 48, 0);
        SendMessageW(edit, EM_SETSEL, 0, -1);
        SetFocus(edit);
    }
    void finish_rename() {
        if (!edit)
            return;
        wchar_t value[64]{};
        GetWindowTextW(edit, value, 64);
        HWND old = edit;
        edit = nullptr;
        if (!model.rename(value))
            status = L"Имя пустое или уже используется";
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
        if (isolated) {
            status = L"Тест: изменения проверены";
            model.dirty = false;
            return;
        }
        if (!model.preserve_positions(studio::load_spaces())) {
            status = L"Уберите лишние файлы. Лимит 36";
            return;
        }
        if (!studio::save_spaces(model.spaces)) {
            status = L"Не удалось сохранить настройки";
            return;
        }
        model.originals = model.spaces;
        watch_current();
        status =
            studio::launch_peer(true) ? L"Сохранено. Виджеты обновлены" : L"Не удалось запустить виджеты";
        model.dirty = false;
    }
    void action(int id) {
        if (model.spaces.empty() && id > 0 && id != Add && id != Apply && id != Settings)
            return;
        if (edit && id != Rename)
            finish_rename();
        if (id != 0)
            status.clear();
        if (id >= File && id < File + studio::max_items)
            model.selected_file = id - File;
        else if (id >= Eye && id < Eye + studio::max_spaces) {
            const size_t n = static_cast<size_t>(id - Eye);
            if (n < model.spaces.size()) {
                model.spaces[n].visible = !model.spaces[n].visible;
                model.dirty = true;
            }
        } else if (id >= Row && id < Row + studio::max_spaces) {
            const size_t n = static_cast<size_t>(id - Row);
            if (n < model.spaces.size()) {
                select_space(n);
            }
        } else if (id >= Accent && id < Accent + 5) {
            model.current().tint = id - Accent;
            model.dirty = true;
        } else if (id >= TabView && id <= TabMotion) {
            model.tab = id - TabView;
            status.clear();
        } else
            switch (id) {
            case Add:
            case Duplicate:
                if (id == Add ? model.add() : model.duplicate()) {
                    ensure_selected_visible();
                    file_offset = 0;
                    watch_current();
                } else
                    status = L"Максимум 16 пространств";
                break;
            case Remove: {
                const auto folder = studio::space_folder(model.current());
                std::error_code error;
                const bool remains = !isolated && !folder.empty() && std::filesystem::exists(folder, error) &&
                                     !std::filesystem::is_empty(folder, error);
                std::wstring prompt = L"Удалить пространство из студии? Файлы останутся на диске.";
                if (remains)
                    prompt += L"\n\nПапка с файлами:\n" + folder.wstring();
                if (isolated || MessageBoxW(window, prompt.c_str(), L"Удаление пространства",
                                            MB_YESNO | MB_ICONQUESTION) == IDYES) {
                    model.remove();
                    ensure_selected_visible();
                    file_offset = 0;
                    watch_current();
                    if (remains) {
                        status = L"Файлы сохранены: " + folder.wstring();
                        MessageBoxW(window, (L"Файлы остались в папке:\n\n" + folder.wstring()).c_str(),
                                    L"Файлы сохранены", MB_OK | MB_ICONINFORMATION);
                    }
                }
                break;
            }
            case OpenFolder:
                open_folder();
                break;
            case Rename:
                begin_rename();
                break;
            case Apply:
                apply();
                break;
            case Closed:
            case Expanded:
                model.expanded = id == Expanded;
                preview.set_expanded(model.expanded);
                last_tick = GetTickCount64();
                if (preview.needs_frame())
                    SetTimer(window, 1, 16, nullptr);
                break;
            case Ripple:
                model.current().ripple = !model.current().ripple;
                model.dirty = true;
                break;
            case AddFile:
                if (!isolated)
                    files_dialog();
                break;
            case RemoveFile:
                if (model.selected_file >= 0 &&
                    static_cast<size_t>(model.selected_file) < model.current().items.size()) {
                    const auto& item = model.current().items[static_cast<size_t>(model.selected_file)];
                    if (studio::managed_item(model.current(), item)) {
                        // Managed entries represent actual files. Explorer owns their delete workflow.
                        if (!isolated) {
                            const auto arguments = L"/select,\"" + item.path + L"\"";
                            if (reinterpret_cast<INT_PTR>(ShellExecuteW(window, L"open", L"explorer.exe",
                                                                        arguments.c_str(), nullptr,
                                                                        SW_SHOWNORMAL)) <= 32)
                                status = L"Не удалось открыть Проводник";
                            else
                                status = L"Удаляйте файл через Проводник";
                        }
                    } else {
                        model.current().items.erase(model.current().items.begin() + model.selected_file);
                        model.selected_file = -1;
                        file_offset = std::min(
                            file_offset, std::max(0, static_cast<int>(model.current().items.size()) - 10));
                        model.dirty = true;
                    }
                }
                break;
            case Settings:
                if (!isolated)
                    MessageBoxW(window,
                                L"Widget Studio\n\nПространства → Капля\nНастройки сохраняются в профиле "
                                L"Windows.\nОбразцы без пути служат для демонстрации.\n\nF2 — переименовать; "
                                L"Delete — удалить; Ctrl+D — дублировать; Ctrl+S — применить.\n"
                                L"Apps или Shift+F10 — действия пространства.",
                                L"Настройки", MB_OK | MB_ICONINFORMATION);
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
            e->display(dc,r.right,r.bottom);
        }
        EndPaint(window, &ps);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case studio::icon_ready:
        e->invalidate();
        return 0;
    case WM_TIMER:
        if (wp == 1)
            e->tick();
        return 0;
    case studio::reload_message:
        if (!e->isolated && e->model.preserve_positions(studio::load_spaces())) {
            e->model.selected_file = -1;
            e->file_offset = 0;
            e->watch_current();
            e->invalidate();
        }
        return 0;
    case studio::folder_change:
        studio::FolderWatch::receive(wp, lp);
        if (!e->isolated && !e->model.spaces.empty() && studio::refresh_folder(e->model.current())) {
            for (auto& original : e->model.originals)
                if (original.id == e->model.current().id)
                    studio::refresh_folder(original);
            e->model.selected_file = -1;
            e->file_offset = 0;
            e->status = L"Содержимое папки обновлено";
            e->invalidate();
        }
        return 0;
    case WM_ENTERSIZEMOVE:
        e->sizing=true;
        return 0;
    case WM_EXITSIZEMOVE:
        e->sizing=false;
        e->invalidate();
        return 0;
    case WM_SIZE:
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
        if (static_cast<float>(p.y) < 48 * e->sy && static_cast<float>(p.x) < 1478 * e->sx)
            return HTCAPTION;
        return HTCLIENT;
    }
    case WM_LBUTTONDOWN: {
        SetFocus(window);
        const float x = static_cast<float>(GET_X_LPARAM(lp)) / e->sx,
                    y = static_cast<float>(GET_Y_LPARAM(lp)) / e->sy;
        const int id = e->action_at(x, y);
        if (id == Size || id == Opacity || id == Blur || id == Duration) {
            e->dragging = id;
            SetCapture(window);
            e->set_slider(id, x);
        } else
            e->action(id);
        return 0;
    }
    case WM_MOUSEMOVE:
        if (e->dragging)
            e->set_slider(e->dragging, static_cast<float>(GET_X_LPARAM(lp)) / e->sx);
        return 0;
    case WM_LBUTTONUP:
        if (e->dragging) {
            e->dragging = 0;
            ReleaseCapture();
        }
        return 0;
    case WM_CAPTURECHANGED:
        e->dragging = 0;
        return 0;
    case WM_MOUSEWHEEL: {
        POINT point{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        ScreenToClient(window, &point);
        const int delta = GET_WHEEL_DELTA_WPARAM(wp) > 0 ? -1 : 1;
        if (static_cast<float>(point.x) < 330 * e->sx)
            e->space_offset = std::clamp(e->space_offset + delta, 0,
                                         std::max(0, static_cast<int>(e->model.spaces.size()) - 8));
        else if (!e->model.spaces.empty() && e->model.tab == 1 && static_cast<float>(point.x) > 1235 * e->sx)
            e->file_offset = std::clamp(e->file_offset + delta, 0,
                                        std::max(0, static_cast<int>(e->model.current().items.size()) - 10));
        e->invalidate();
        return 0;
    }
    case WM_COMMAND:
        if (LOWORD(wp) == 101 && HIWORD(wp) == EN_KILLFOCUS)
            e->finish_rename();
        return 0;
    case WM_CONTEXTMENU:
        e->context_menu({GET_X_LPARAM(lp), GET_Y_LPARAM(lp)});
        return 0;
    case WM_KEYDOWN:
        if (e->key_action(wp, (GetKeyState(VK_CONTROL) & 0x8000) != 0, (GetKeyState(VK_SHIFT) & 0x8000) != 0))
            return 0;
        break;
    case WM_CLOSE:
        e->finish_rename();
        if (!e->isolated && e->model.dirty) {
            const int result = MessageBoxW(window, L"Применить изменения перед закрытием?", L"Widget Studio",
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
        e->folder_drop.detach();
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
bool tests(Editor& e) {
    e.isolated = true;
    HDC dc=CreateCompatibleDC(nullptr);
    HBITMAP image=CreateBitmap(1720,1000,1,32,nullptr);
    auto previous=SelectObject(dc,image);
    e.display(dc,1200,680);
    const auto full=e.paints;
    e.sizing=true;
    for(int i=1;i<=12;++i) e.display(dc,1200+i*20,680+i*8);
    const bool reused=e.paints==full;
    e.sizing=false;
    e.display(dc,1440,776);
    SelectObject(dc,previous);
    DeleteObject(image);
    DeleteDC(dc);
    if(!full || !reused || e.paints!=full+1) return false;
    e.model = Model(studio::defaults());
    const auto original = e.model.spaces.size();
    e.status = L"stale";
    e.action(Add);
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
    e.model.selected_file = 0;
    const auto source = e.model.current();
    if (!e.key_action('D', true, false))
        return false;
    if (e.model.spaces.size() != original + 2 || e.model.current().id == source.id ||
        e.model.current().name == source.name || e.model.current().x != -1 || e.model.current().y != -1 ||
        e.model.current().tint != source.tint || e.model.current().size != source.size ||
        e.model.current().items.size() != 1 ||
        e.model.current().items.front().path != source.items.front().path || e.model.selected_file != -1)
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
    POINT context_point{static_cast<LONG>(300*e.sx), static_cast<LONG>(165*e.sy)};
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
    if (e.model.selected || e.file_offset || e.model.selected_file != -1)
        return false;
    e.action(Eye + static_cast<int>(e.model.selected));
    if (e.model.current().visible)
        return false;
    e.action(Accent + 3);
    e.set_slider(Size, 1644);
    if (e.model.current().tint != 3 || e.model.current().size != 220)
        return false;
    e.action(TabFiles);
    e.model.current().items = {{L"Sample", L"", 0}};
    e.model.selected_file = 0;
    e.action(RemoveFile);
    if (!e.model.current().items.empty())
        return false;
    e.action(Closed);
    if (e.model.expanded)
        return false;
    e.action(Expanded);
    studio::Spaces latest = e.model.spaces;
    latest[0].x = 433;
    latest[0].y = 244;
    latest[0].items = {{L"Заметка", L"C:\\notes.txt", -1}};
    e.model.rename(L"Renamed before reload");
    e.model.spaces[0].tint = 4;
    if (!e.model.preserve_positions(latest) || e.model.spaces[0].x != 433 || e.model.spaces[0].tint != 4 ||
        e.model.spaces[0].items.size() != 1 || e.model.spaces[0].items.front().name != L"Заметка")
        return false;
    const auto before_remove = e.model.spaces.size();
    if (!e.key_action(VK_DELETE, false, false))
        return false;
    if (e.model.spaces.size() != before_remove - 1)
        return false;
    while (e.model.spaces.size() < studio::max_spaces)
        e.action(Duplicate);
    const auto last_id = e.model.current().id;
    e.action(Duplicate);
    if (e.model.spaces.size() != studio::max_spaces || e.model.current().id != last_id || e.status.empty() ||
        e.model.selected < static_cast<size_t>(e.space_offset) ||
        e.model.selected >= static_cast<size_t>(e.space_offset + 8))
        return false;
    e.action(Add);
    if (e.model.spaces.size() != studio::max_spaces)
        return false;
    while (e.model.spaces.size() > 1)
        e.action(Remove);
    const auto final_id = e.model.current().id;
    e.action(Remove);
    if (!e.model.spaces.empty())
        return false;
    e.action(Duplicate);
    if (!e.model.spaces.empty())
        return false;
    e.action(Add);
    if (e.model.spaces.size() != 1 || e.model.current().id == final_id)
        return false;
    e.action(Apply);
    return !e.model.dirty;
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
        MessageBoxW(nullptr, L"Не удалось инициализировать Windows OLE для работы с файлами.",
                    L"Widget Studio", MB_OK | MB_ICONERROR);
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
    if (!test && !snapshot && FindWindowW(studio::studio_class, nullptr)) {
        studio::launch_peer(false);
        LocalFree(argv);
        GdiplusShutdown(token);
        return 0;
    }
    {
        Editor editor(test || snapshot ? studio::defaults() : studio::load_spaces());
        if (snapshot)
            result = save_snapshot(editor, argv[2]) ? 0 : 2;
        else {
            WNDCLASSEXW wc{};
            wc.cbSize = sizeof(wc);
            wc.lpfnWndProc = procedure;
            wc.hInstance = instance;
            wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
            wc.lpszClassName = studio::studio_class;
            wc.style = CS_DBLCLKS;
            if (!RegisterClassExW(&wc))
                result = 3;
            else {
                RECT area{};
                SystemParametersInfoW(SPI_GETWORKAREA, 0, &area, 0);
                const int width = std::min<int>(base_width, area.right - area.left);
                const int height = std::min<int>(base_height, area.bottom - area.top);
                HWND window = CreateWindowExW(WS_EX_APPWINDOW, studio::studio_class, L"Widget Studio",
                                              WS_POPUP | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX,
                                              (area.left + area.right - width) / 2,
                                              (area.top + area.bottom - height) / 2, width, height, nullptr,
                                              nullptr, instance, &editor);
                if (!window)
                    result = 4;
                else if (test) {
                    result = tests(editor) ? 0 : 5;
                    DestroyWindow(window);
                } else {
                    editor.attach_drop();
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
