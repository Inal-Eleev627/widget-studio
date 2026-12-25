#include "metrics.hpp"
// Use the hidden test host, including real desktop window creation and DirectComposition.
#include "runtime/runtime.cpp"

void bench::runtime(bool stress) {
    App app(GetModuleHandleW(nullptr), true);
    check(app.initialize(), "runtime setup");
    studio::Space demo = studio::defaults().front();
    app.spaces.resize(16);
    for (auto& space : app.spaces)
        space.items = demo.items;
    app.reload();
    check(app.widgets.size() == 16, "runtime count");
    value("warp", app.renderer.software());
#ifdef STUDIO_CACHE_STATS
    value("collapsed_layer_pixels", app.renderer.cache_stats().layer_pixels);
#else
    size_t area = 0;
    for (const auto& w : app.widgets)
        area += static_cast<size_t>(w->frame.side) * w->frame.side;
    value("collapsed_layer_pixels", area);
#endif
    value("dcomp", app.widgets.front()->composed);
    value("side_px", app.widgets.front()->frame.side);
    auto first = app.widgets.front()->window;
    measure("reload_16_unchanged", 15, 1, [&] {
        app.reload();
        check(app.widgets.size() == 16, "reload");
    });
    value("same_window_after_reload", app.widgets.front()->window == first);
    auto& widget = *app.widgets.front();
    widget.motion.set_expanded(true);
    widget.advance(2.);
    measure("present_open_9", 101, 1, [&] {
        const auto frames = widget.frames;
        widget.render();
        check(widget.frames == frames + 1, "render");
    });
    measure("transition_step", 161, 1, [&] {
        if (!widget.motion.needs_frame())
            widget.motion.set_expanded(widget.motion.progress() < .5);
        widget.advance(1. / 60);
    });
    for (auto& space : app.spaces)
        space.visible = false;
    app.reload();
    check(app.widgets.empty(), "inactive windows");
#ifdef STUDIO_CACHE_STATS
    value("inactive_layers", app.renderer.cache_stats().layers);
    check(!app.renderer.cache_stats().layers, "inactive layers");
#endif
    if (stress) {
        app.spaces.clear();
        app.spaces.resize(48);
        app.reload();
        check(app.widgets.size() == 48, "48 visible spaces");
        value("visible_windows", app.widgets.size());
        app.spaces[5].tint = 1;
        app.reload();
        check(app.widgets.size() == 48 && app.widgets[5]->space.tint == 1, "one change");
    }
}
