#include "graphics/drop_renderer.hpp"
#include "core/shape_presets.hpp"
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <stdexcept>

int wmain(int argc, wchar_t** argv) {
    studio::Renderer renderer;
    const auto spaces = studio::defaults();
    const auto& drop = spaces.front();
    for (int t : {0, 40, 100}) {
        studio::Frame f{800, t / 100.f};
        HBITMAP h = renderer.draw(drop, f);
        DIBSECTION dib{};
        if (!h || !GetObjectW(h, sizeof(dib), &dib))
            return 1;
        const auto* pixels = static_cast<const unsigned char*>(dib.dsBm.bmBits);
        if (!pixels || pixels[3] != 0 || pixels[(400 * 800 + 400) * 4 + 3] < 120)
            return 2;
        if (t == 0) {
            const auto grip = studio::anchor_point(f);
            const auto* center = pixels + (grip.y * 800 + grip.x) * 4;
            if (center[2] > center[0] + 40)
                return 16; // No opaque red marker over the water.
            bool glint = false;
            for (int y = -7; y < 0; ++y)
                for (int x = -7; x < 0; ++x) {
                    const auto* p = center + (800 * y + x) * 4;
                    if (p[0] > 205 && p[1] > 190 && p[2] > 170)
                        glint = true;
                }
            if (!glint)
                return 17;
        }
        if (argc > 1) {
            std::ofstream out(std::filesystem::path(argv[1]) / (std::to_wstring(t) + L".bgra"),
                              std::ios::binary);
            if (!out.write(reinterpret_cast<const char*>(pixels), 800 * 800 * 4))
                return 3;
        }
        DeleteObject(h);
    }
    auto tinted = drop;
    tinted.custom_rgb = 0xf32913;
    HBITMAP warm = renderer.draw(tinted, {256, 0});
    BITMAP mode{};
    if (!warm || !GetObjectW(warm, sizeof(mode), &mode))
        return 8;
    const auto* center = static_cast<BYTE*>(mode.bmBits) + (128 * 256 + 128) * 4;
    if (center[2] <= center[0])
        return 9;
    DeleteObject(warm);
    HWND recipient =
        CreateWindowExW(0, L"STATIC", L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, nullptr, nullptr);
    studio::Space real;
    if (!recipient || !studio::add_file(real, std::filesystem::absolute(argv[0]).wstring()))
        return 4;
    studio::Frame open{420, 1.f};
    open.notify = recipient;
    auto sample = [&]() {
        HBITMAP image = renderer.draw(real, open);
        BITMAP bitmap{};
        if (!image || !GetObjectW(image, sizeof(bitmap), &bitmap))
            return std::vector<BYTE>{};
        const auto* data = static_cast<BYTE*>(bitmap.bmBits);
        std::vector<BYTE> result(data, data + bitmap.bmWidthBytes * bitmap.bmHeight);
        DeleteObject(image);
        return result;
    };
    const auto pending = sample();
    MSG msg{};
    const auto start = GetTickCount64();
    while (!PeekMessageW(&msg, recipient, studio::icon_ready, studio::icon_ready, PM_REMOVE)) {
        if (GetTickCount64() - start > 5000)
            return 5;
        MsgWaitForMultipleObjects(0, nullptr, FALSE, 50, QS_POSTMESSAGE);
    }
    const auto resolved = sample();
    real.open_shape.radii.fill(.5f);
    studio::set_diameters(open, 144, 400, &real);
    const auto custom = sample();
    const int alpha = (210 * 420 + 360) * 4 + 3;
    if (custom.empty() || !resolved.at(alpha) || custom.at(alpha))
        return 10;
    open = {420, 0.f};
    real.name = L"Hidden";
    const auto hidden = sample();
    real.name = L"Label";
    if (sample() != hidden || real.closed_title.visible)
        return 11;
    real.closed_title.visible = true;
    real.closed_title.color = 0x00ff00;
    real.closed_title.italic = true;
    real.closed_title.underline = true;
    const auto visible = sample();
    if (visible.empty() || visible == hidden)
        return 12;
    real.closed_title.x = 74;
    if (sample() == visible)
        return 13;
    real.closed_title.visible = false;
    if (sample() != hidden)
        return 14;
    open.progress = 1;
    const auto titled = sample();
    real.open_title.visible = false;
    if (sample() == titled)
        return 15;
    const auto real_file = sample();
    studio::ui::use_language(true);
    if (sample() != real_file)
        return 18;
    real.items.clear();
    const auto english = sample();
    studio::ui::use_language(false);
    if (sample() == english)
        return 19;
    real = studio::defaults().front();
    const auto demo = real.items;
    for (int i = 0; i < 30; ++i)
        real.items.push_back(demo[(i + 2) % 8]);
    open = {420, 1.f};
    studio::set_diameters(open, 144, 392, &real);
    studio::configure_icons(open, real, 392, 1, 48);
    const auto first_page = sample();
    if (!open.wheel(-120, 39) || sample() == first_page)
        return 20;
    if (!open.wheel(120, 39) || sample() != first_page)
        return 21;
    real.items.resize(7);
    studio::set_diameters(open, 62, 400, &real);
    studio::configure_icons(open, real, 400, .625f, 48);
    const auto automatic = sample();
    real.items[0].placement = {125, 370, false};
    studio::configure_icons(open, real, 400, .625f, 48);
    const auto moved = sample();
    if (automatic.empty() || moved.empty() || moved == automatic)
        return 22;
    real.name = L"stash";
    real.items.clear();
    for (int i = 0; i < 40; ++i)
        real.items.push_back(demo[i % 9]);
    for (auto shape : {studio::ShapePreset::Square, studio::ShapePreset::Triangle}) {
        const bool square = shape == studio::ShapePreset::Square;
        real.open_shape = studio::make_shape_preset(shape);
        real.open_title.y = square ? 19 : 15;
        open = {956, 1};
        studio::set_diameters(open, 144, 953, &real);
        studio::configure_icons(open, real, 953, 1.5f, 48);
        const auto page = sample();
        if (page.empty() || !open.wheel(-120, 40) || page == sample())
            return 23;
        if (argc > 1) {
            std::ofstream out(std::filesystem::path(argv[1]) / (square ? L"square.bgra" : L"triangle.bgra"),
                              std::ios::binary);
            if (!out.write(reinterpret_cast<const char*>(page.data()), page.size()))
                return 24;
        }
    }
    DestroyWindow(recipient);
    if (pending.empty() || resolved.empty() || pending == resolved)
        return 6;
    std::printf("D3D11: %s\n", renderer.software() ? "WARP" : "hardware");
    return 0;
}
