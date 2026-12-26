#pragma once
#include "core/spaces.hpp"
#include "core/desktop_grid.hpp"
#include <windows.h>
#include <memory>
#include <cstdint>
#include "item_flags.hpp"

namespace studio {
inline constexpr float title_radius_scale(SpaceStyle style) {
    return style == SpaceStyle::Nova ? .65f : style == SpaceStyle::Eclipse ? .74f : 1.f;
}
inline constexpr UINT icon_ready = WM_APP + 76;
// Square canvas. Surface pixels are premultiplied BGRA, transparent outside water.
// At scale 1, closed diameter = 0.35*side, expanded width = 0.95*side.
struct IconPlan;
struct IconGrid {
    int columns = 0, rows = 0;
    float icon = 82, width = 166, height = 152, font = 19;
    float lift() const { return (height - icon) * .40f; }
    std::shared_ptr<const IconPlan> plan;
};
struct Frame {
    int side = 0;
    float progress = 0;
    POINT hover = {-1, -1}; // local pixels
    float ripple = 1;       // 0..1 normalized lifetime, 1 means none
    RECT backdrop = {};     // corresponding screen rect for desktop sampling, empty = preview
    HWND notify = nullptr;
    ItemFlags selected{};
    ItemFlags cut{};
    RECT marquee{};
    IconGrid grid;
    std::vector<ShapePoint> centers;
    POINT drag_delta{}; // Transient screen pixels, never used for hit testing.
    int row = 0, wheel_delta = 0;
    int columns(int count) const;
    int overflow(int count) const;
    int first(int count) const;
    int last(int count) const;
    bool wheel(int delta, int count);
    void reveal(int index, int count);
    int adjacent(int index, int count, int direction);
    std::array<float, 128> contour{};
    bool custom = false;
    float zoom = 1.f;
    float content_zoom = 1.f;
    RECT caption{}; // Local pixels reserved below the collapsed shape.
    float caption_em = 0;
    float nebula_time = 0; // Seconds of visible flow, independent of the opening transition.
    float position(float value) const { return (400.f + (value - 400.f) * content_zoom) * side / 800.f; }
};
struct SurfaceSize {
    int closed, side;
};
SurfaceSize surface_size(const Space& space, int closed, int opened, float dpi_scale, int limit);
void set_diameters(Frame& frame, float closed, float opened, const Space* space = nullptr,
                   float dpi_scale = 1.f);
void configure_icons(Frame& f, const Space& space, float open_pixels, float pixels_per_dip, int desktop_size);
float radius(const Frame& f, int index);
class Renderer {
  public:
    Renderer();
    ~Renderer();
    // Caller owns the returned HBITMAP (DeleteObject). No background outside drop.
    HBITMAP draw(const Space& space, const Frame& frame);
    // Borrowed until the next render. Deselect it before returning to the message loop.
    HBITMAP draw_transient(const Space& space, const Frame& frame);
    bool present(HWND window, const Space& space, const Frame& frame, POINT origin = {});
    void detach(HWND window);
    void reset_background();
    bool software() const;
    struct CacheStats {
        size_t icons = 0, pending = 0, layers = 0;
        uint64_t hits = 0, misses = 0, evictions = 0;
        size_t layer_pixels = 0;
        size_t text_layouts = 0;
    };
    CacheStats cache_stats() const;

  private:
    struct Impl;
    std::unique_ptr<Impl> p;
};
POINT fit_center(const Frame& f, RECT work, POINT rest);
POINT bottom_point(const Frame& f);
POINT snap_center(const Frame& f, RECT work, POINT rest, DesktopGrid grid);
float reference_radius(const Frame& f);
POINT anchor_point(const Frame& f);
float anchor_size(const Frame& f);
bool on_anchor(const Frame& f, POINT p);
bool toggle_target(const Space& space, const Frame& frame, POINT point, bool expanded);
bool inside(const Frame& frame, POINT pt);
int item_at(const Space& space, const Frame& frame, POINT pt); // -1 when none
} // namespace studio
