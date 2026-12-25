#pragma once
#include "core/language.hpp"
#include "core/title_style.hpp"
#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>
#include <commdlg.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <utility>

namespace studio {
// Coordinates use the editor's existing 1672 by 941 logical canvas.
class TitlePanel {
  public:
    static constexpr float horizontal_y(bool expanded) { return expanded ? 577.f : 623.f; }
    static constexpr float vertical_y(bool expanded) { return horizontal_y(expanded) + 74; }

    void paint(Gdiplus::Graphics& g, const TitleStyle& style, const bool* below) {
        const auto state = g.Save();
        g.SetClip(bounds(), Gdiplus::CombineModeIntersect);
        label(g, studio::ui::show_title(), {1270, 267, 300, 34}, 20);
        toggle(g, {1591, 268, 55, 30}, style.visible);
        label(g, studio::ui::font(), {1270, 309, 377, 27}, 19, muted());
        button(g, font_rect(), style.font + L"  …", false, 20);
        button(g, bold_rect(), studio::ui::bold(), style.bold, 17);
        button(g, italic_rect(), studio::ui::italic(), style.italic, 17);
        button(g, underline_rect(), studio::ui::underline(), style.underline, 17);

        shape(g, color_rect(), color(0x343a47), color(0x454c59));
        shape(g, {1281, 458, 24, 21}, color(style.color), color(0xa6adbb), 4);
        label(g, L"#" + hex_color(style.color), {1313, 448, 131, 41}, 19);
        button(g, shadow_rect(), style.shadow ? studio::ui::shadow_on() : studio::ui::shadow(), style.shadow,
               19);

        slider(g, 503, studio::ui::size(), std::to_wstring(style.size),
               static_cast<float>(style.size - TitleStyle::min_size) /
                   (TitleStyle::max_size - TitleStyle::min_size));
        if (!below || !*below) {
            slider(g, horizontal_y(!below), studio::ui::horizontal(), std::to_wstring(style.x) + L"%",
                   style.x / 100.f);
            slider(g, vertical_y(!below), studio::ui::vertical(), std::to_wstring(style.y) + L"%",
                   style.y / 100.f);
        }
        if (below) {
            label(g, studio::ui::below_title(), {1270, 577, 300, 34}, 20);
            toggle(g, {1591, 579, 55, 30}, *below);
            label(g, *below ? studio::ui::below_hint() : studio::ui::title_drag(),
                  {1270, *below ? 619.f : 767.f, 377, 25}, 16, muted());
        } else {
            label(g, studio::ui::title_drag(), {1270, 735, 377, 25}, 16, muted());
            label(g, studio::ui::title_position(), {1270, 761, 377, 25}, 16, muted());
        }
        g.Restore(state);
    }

    bool click(HWND window, float x, float y, TitleStyle& style, bool* below = nullptr) {
        end();
        if (!bounds().Contains(x, y))
            return false;
        const auto before = style;
        if (below && Gdiplus::RectF(1270, 573, 377, 42).Contains(x, y)) {
            *below = !*below;
            if (*below)
                style.visible = true;
            return true;
        }
        if (Gdiplus::RectF(1270, 267, 377, 34).Contains(x, y))
            style.visible = !style.visible;
        else if (font_rect().Contains(x, y))
            choose_font(window, style);
        else if (bold_rect().Contains(x, y))
            style.bold = !style.bold;
        else if (italic_rect().Contains(x, y))
            style.italic = !style.italic;
        else if (underline_rect().Contains(x, y))
            style.underline = !style.underline;
        else if (color_rect().Contains(x, y))
            choose_color(window, style);
        else if (shadow_rect().Contains(x, y))
            style.shadow = !style.shadow;
        else {
            if (slider_rect(503).Contains(x, y))
                drag_ = Drag::Size;
            else if (below && *below)
                return false;
            else if (slider_rect(horizontal_y(!below)).Contains(x, y))
                drag_ = Drag::X;
            else if (slider_rect(vertical_y(!below)).Contains(x, y))
                drag_ = Drag::Y;
            return move(x, y, style);
        }
        return style != before;
    }

    bool move(float x, float /*y*/, TitleStyle& style) {
        if (drag_ == Drag::None || !std::isfinite(x))
            return false;
        const float fraction = std::clamp((x - track_left) / (track_right - track_left), 0.f, 1.f);
        int* target = nullptr;
        int value = 0;
        switch (drag_) {
        case Drag::Size:
            target = &style.size;
            value = TitleStyle::min_size +
                    static_cast<int>(std::lround(fraction * (TitleStyle::max_size - TitleStyle::min_size)));
            break;
        case Drag::X:
            target = &style.x;
            value = static_cast<int>(std::lround(fraction * 100));
            break;
        case Drag::Y:
            target = &style.y;
            value = static_cast<int>(std::lround(fraction * 100));
            break;
        case Drag::None:
            return false;
        }
        if (*target == value)
            return false;
        *target = value;
        return true;
    }

    void end() { drag_ = Drag::None; }
    bool dragging() const { return drag_ != Drag::None; }

  private:
    enum class Drag { None, Size, X, Y };
    Drag drag_ = Drag::None;
    std::array<COLORREF, 16> custom_colors_{};
    static constexpr float track_left = 1280, track_right = 1637;

    static Gdiplus::RectF bounds() { return {1270, 267, 377, 527}; }
    static Gdiplus::RectF font_rect() { return {1270, 342, 377, 43}; }
    static Gdiplus::RectF bold_rect() { return {1270, 397, 119, 38}; }
    static Gdiplus::RectF italic_rect() { return {1398, 397, 119, 38}; }
    static Gdiplus::RectF underline_rect() { return {1526, 397, 121, 38}; }
    static Gdiplus::RectF color_rect() { return {1270, 448, 181, 41}; }
    static Gdiplus::RectF shadow_rect() { return {1463, 448, 184, 41}; }
    static Gdiplus::RectF slider_rect(float y) { return {1270, y + 26, 377, 36}; }
    static Gdiplus::Color color(unsigned rgb, BYTE alpha = 255) {
        return {alpha, static_cast<BYTE>(rgb >> 16), static_cast<BYTE>(rgb >> 8), static_cast<BYTE>(rgb)};
    }
    static Gdiplus::Color ink() { return color(0xf4f5f8); }
    static Gdiplus::Color muted() { return color(0xa6adbb); }
    static Gdiplus::Color blue() { return color(0x72c8fa); }

    static std::wstring hex_color(unsigned rgb) {
        constexpr wchar_t digits[] = L"0123456789ABCDEF";
        std::wstring result(6, L'0');
        for (std::size_t i = 0; i < result.size(); ++i) {
            result[result.size() - i - 1] = digits[rgb & 15u];
            rgb >>= 4;
        }
        return result;
    }

    static void shape(Gdiplus::Graphics& g, Gdiplus::RectF rect, Gdiplus::Color fill,
                      Gdiplus::Color stroke = Gdiplus::Color(0, 0, 0, 0), float radius = 8) {
        Gdiplus::GraphicsPath path;
        const float diameter = radius * 2;
        path.AddArc(rect.X, rect.Y, diameter, diameter, 180, 90);
        path.AddArc(rect.GetRight() - diameter, rect.Y, diameter, diameter, 270, 90);
        path.AddArc(rect.GetRight() - diameter, rect.GetBottom() - diameter, diameter, diameter, 0, 90);
        path.AddArc(rect.X, rect.GetBottom() - diameter, diameter, diameter, 90, 90);
        path.CloseFigure();
        Gdiplus::SolidBrush brush(fill);
        g.FillPath(&brush, &path);
        if (stroke.GetA()) {
            Gdiplus::Pen pen(stroke, 1.2f);
            g.DrawPath(&pen, &path);
        }
    }

    static void label(Gdiplus::Graphics& g, const std::wstring& text, Gdiplus::RectF rect, float size = 20,
                      Gdiplus::Color tint = ink(), bool bold = false,
                      Gdiplus::StringAlignment alignment = Gdiplus::StringAlignmentNear) {
        Gdiplus::Font font(L"Segoe UI", size, bold ? Gdiplus::FontStyleBold : Gdiplus::FontStyleRegular,
                           Gdiplus::UnitPixel);
        Gdiplus::StringFormat format;
        format.SetAlignment(alignment);
        format.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        format.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
        format.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
        Gdiplus::SolidBrush brush(tint);
        g.DrawString(text.c_str(), -1, &font, rect, &format, &brush);
    }

    static void button(Gdiplus::Graphics& g, Gdiplus::RectF rect, const std::wstring& text, bool selected,
                       float size) {
        shape(g, rect, color(selected ? 0x354d61 : 0x343a47), selected ? blue() : color(0x454c59));
        label(g, text, rect, size, selected ? blue() : ink(), selected, Gdiplus::StringAlignmentCenter);
    }

    static void toggle(Gdiplus::Graphics& g, Gdiplus::RectF rect, bool active) {
        shape(g, rect, active ? blue() : color(0x515866), Gdiplus::Color(0, 0, 0, 0), 15);
        Gdiplus::SolidBrush brush(ink());
        const float x = active ? rect.GetRight() - 26 : rect.X + 4;
        g.FillEllipse(&brush, x, rect.Y + 4, 22.f, 22.f);
    }

    static void slider(Gdiplus::Graphics& g, float y, const std::wstring& text, const std::wstring& value,
                       float fraction) {
        label(g, text, {1270, y, 275, 27}, 19);
        label(g, value, {1545, y, 102, 27}, 19, ink(), false, Gdiplus::StringAlignmentFar);
        const float cy = y + 44;
        const float thumb = track_left + (track_right - track_left) * std::clamp(fraction, 0.f, 1.f);
        Gdiplus::Pen track(color(0x555b67), 5);
        track.SetStartCap(Gdiplus::LineCapRound);
        track.SetEndCap(Gdiplus::LineCapRound);
        g.DrawLine(&track, track_left, cy, track_right, cy);
        Gdiplus::Pen active(blue(), 5);
        active.SetStartCap(Gdiplus::LineCapRound);
        active.SetEndCap(Gdiplus::LineCapRound);
        g.DrawLine(&active, track_left, cy, thumb, cy);
        Gdiplus::SolidBrush brush(blue());
        g.FillEllipse(&brush, thumb - 9, cy - 9, 18.f, 18.f);
    }

    static void choose_font(HWND window, TitleStyle& style) {
        LOGFONTW logical{};
        int dpi = 96;
        if (const HDC dc = GetDC(window)) {
            dpi = GetDeviceCaps(dc, LOGPIXELSY);
            ReleaseDC(window, dc);
        }
        logical.lfHeight = -MulDiv(style.size, dpi, 96);
        logical.lfWeight = style.bold ? FW_BOLD : FW_NORMAL;
        logical.lfItalic = static_cast<BYTE>(style.italic);
        logical.lfUnderline = static_cast<BYTE>(style.underline);
        logical.lfCharSet = DEFAULT_CHARSET;
        const auto count = (std::min)(style.font.size(), static_cast<std::size_t>(LF_FACESIZE - 1));
        std::copy_n(style.font.data(), count, logical.lfFaceName);
        CHOOSEFONTW dialog{};
        dialog.lStructSize = sizeof(dialog);
        dialog.hwndOwner = window;
        dialog.lpLogFont = &logical;
        dialog.iPointSize = MulDiv(style.size, 720, 96);
        dialog.rgbColors = RGB((style.color >> 16) & 255, (style.color >> 8) & 255, style.color & 255);
        dialog.Flags = CF_SCREENFONTS | CF_INITTOLOGFONTSTRUCT | CF_FORCEFONTEXIST | CF_NOSCRIPTSEL;
        if (!ChooseFontW(&dialog))
            return;
        auto candidate = style;
        candidate.font = logical.lfFaceName;
        candidate.size =
            std::clamp(MulDiv(dialog.iPointSize, 96, 720), TitleStyle::min_size, TitleStyle::max_size);
        candidate.bold = logical.lfWeight >= FW_SEMIBOLD;
        candidate.italic = logical.lfItalic != 0;
        if (candidate.valid())
            style = std::move(candidate);
    }

    void choose_color(HWND window, TitleStyle& style) {
        CHOOSECOLORW dialog{};
        dialog.lStructSize = sizeof(dialog);
        dialog.hwndOwner = window;
        dialog.rgbResult = RGB((style.color >> 16) & 255, (style.color >> 8) & 255, style.color & 255);
        dialog.lpCustColors = custom_colors_.data();
        dialog.Flags = CC_FULLOPEN | CC_RGBINIT;
        if (ChooseColorW(&dialog))
            style.color = (static_cast<unsigned>(GetRValue(dialog.rgbResult)) << 16) |
                          (static_cast<unsigned>(GetGValue(dialog.rgbResult)) << 8) |
                          static_cast<unsigned>(GetBValue(dialog.rgbResult));
    }
};
} // namespace studio
