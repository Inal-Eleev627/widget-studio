#pragma once
#include "core/spaces.hpp"
#include <windows.h>
#include <memory>
#include <bitset>

namespace studio {
inline constexpr UINT icon_ready = WM_APP + 76;
// Square canvas. Surface pixels are premultiplied BGRA, transparent outside water.
// At scale 1, closed diameter = 0.35*side, expanded width = 0.95*side.
struct Frame {
    int side = 0;
    float progress = 0;
    POINT hover = {-1, -1}; // local pixels
    float ripple = 1;       // 0..1 normalized lifetime, 1 means none
    RECT backdrop = {};     // corresponding screen rect for desktop sampling, empty = preview
    HWND notify = nullptr;
    std::bitset<max_items> selected{};
    std::bitset<max_items> cut{};
    RECT marquee{};
    std::array<float, 128> contour{};
    bool custom = false;
    float zoom = 1.f;
    float content_zoom = 1.f;
    float position(float value) const { return (400.f + (value - 400.f) * content_zoom) * side / 800.f; }
};
void set_diameters(Frame& frame, float closed, float opened, const Space* space = nullptr);
float radius(const Frame& f, int index);
class Renderer {
  public:
    Renderer();
    ~Renderer();
    // Caller owns the returned HBITMAP (DeleteObject). No background outside drop.
    HBITMAP draw(const Space& space, const Frame& frame);
    bool present(HWND window, const Space& space, const Frame& frame);
    void detach(HWND window);
    void reset_background();
    bool software() const;

  private:
    struct Impl;
    std::unique_ptr<Impl> p;
};
POINT fit_center(const Frame& f, RECT work, POINT rest);
float reference_radius(const Frame& f);
POINT anchor_point(const Frame& f);
float anchor_size(const Frame& f);
bool on_anchor(const Frame& f, POINT p);
bool inside(const Frame& frame, POINT pt);
int item_at(const Space& space, const Frame& frame, POINT pt); // -1 when none
} // namespace studio
