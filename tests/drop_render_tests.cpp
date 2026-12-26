#include "graphics/drop_renderer.hpp"
#include "core/shape_presets.hpp"
#include "graphics/lru_cache.hpp"
#include "graphics/nebula_contour.hpp"
#include <numbers>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <stdexcept>

static bool check_nebula(studio::Renderer& renderer, studio::Space space) {
    space.style = studio::SpaceStyle::Nebula;
    space.ripple = true;
    space.blur = 18;
    space.items.resize(1);
    space.open_title.visible = false;
    studio::Frame frame{400, 1};
    frame.custom = true;
    frame.contour.fill(360.f);
    auto sample = [&](float time) {
        frame.nebula_time = time;
        auto image = renderer.draw(space, frame);
        BITMAP bitmap{};
        if (!image || !GetObjectW(image, sizeof(bitmap), &bitmap))
            throw std::runtime_error("Nebula draw failed");
        const auto* pixels = static_cast<const DWORD*>(bitmap.bmBits);
        std::vector<DWORD> result(pixels, pixels + frame.side * frame.side);
        DeleteObject(image);
        return result;
    };
    const auto first = sample(0), later = sample(.48f);
    int moving[4]{}, inner = 0, visible = 0;
    for (int y = 0; y < frame.side; ++y)
        for (int x = 0; x < frame.side; ++x) {
            const int i = y * frame.side + x;
            const auto r = std::hypot(x - 199.5, y - 199.5) / 180;
            if (r > 1.01 && first[i])
                return false;
            if (first[i] != later[i]) {
                // Allow half a percent for sampling at the edge of the 16% path.
                const double angle = 128 + std::atan2(y - 199.5, x - 199.5) * 64 / std::numbers::pi;
                const int ray = static_cast<int>(angle);
                const auto& band = studio::nebula::band_percent;
                const double ridge = .01 * std::lerp(band[ray % 128], band[(ray + 1) % 128], angle - ray);
                if (r < ridge - .11 || r > ridge + .06)
                    return false;
                for (int shift : {0, 8, 16}) {
                    const int a = (first[i] >> shift) & 255, b = (later[i] >> shift) & 255;
                    if (std::abs(a - b) >= 12) {
                        ++visible;
                        break;
                    }
                }
                if (r < .72)
                    ++inner;
                if (r < .84)
                    ++moving[(x >= 200) + 2 * (y >= 200)];
            }
        }
    if (visible < 8000) {
        std::fprintf(stderr, "Only %d pixels show clear filament motion.\n", visible);
        return false;
    }
    if (inner < 2500)
        return false;
    for (int count : moving)
        if (count < 1000)
            return false;
    // Removing the static component reveals which direction the gas travels.
    const auto early = sample(.14f), late = sample(.28f);
    double inward = 0, outward = 0;
    auto intensity = [](DWORD pixel) { return static_cast<double>(pixel & 255); };
    for (int y = 16; y < 384; ++y)
        for (int x = 16; x < 384; ++x) {
            const auto r = std::hypot(x - 199.5, y - 199.5);
            if (r < 90 || r > 151)
                continue;
            const int i = y * 400 + x;
            const int step = std::lround((x - 199.5) * 2 / r) + 400 * std::lround((y - 199.5) * 2 / r);
            const double change = intensity(early[i]) - intensity(first[i]);
            inward += change * (intensity(late[i - step]) - intensity(early[i - step]));
            outward += change * (intensity(late[i + step]) - intensity(early[i + step]));
        }
    if (inward <= 0 || inward <= outward * 1.2)
        return false;
    space.ripple = false;
    if (sample(0) != sample(.48f))
        return false;
    space.ripple = true;
    frame.progress = 0;
    frame.contour.fill(140.f);
    if (sample(0) != sample(.48f))
        return false;
    const auto grip = studio::anchor_point(frame);
    const auto center = sample(0)[grip.y * 400 + grip.x];
    if (((center >> 16) & 255) < 225 || (center & 255) < 225 || !studio::on_anchor(frame, grip))
        return false;
    space.position_locked = true;
    if (sample(0)[grip.y * 400 + grip.x] == center)
        return false;
    space.position_locked = false;
    space.closed_shape = studio::Shape::infinity();
    for (auto& point : space.closed_shape.stroke)
        point.x = point.x * .7f + .2f;
    frame.contour.fill(145.17f);
    const auto crossed = sample(0);
    // A translated crossing must move the flare away from the origin.
    return (crossed[200 * 400 + 214] & 255) > 210 && (crossed[200 * 400 + 200] & 255) < 190;
}

// Time the same synchronous draw and DIB readback used by the desktop window.
// Warm up each size first. No disk I/O, file generation or frame pacing in the sample.
static int solar_benchmark(studio::Renderer& renderer, studio::Space s) {
    using Clock = std::chrono::steady_clock;
    std::printf("D3D11: %s\n", renderer.software() ? "WARP" : "hardware");
    s.ripple = true;
    s.blur = 18;
    s.items.resize(6);
    for (int side : {640, 1280}) {
        for (auto style : {studio::SpaceStyle::Nova, studio::SpaceStyle::Eclipse}) {
            s.style = style;
            studio::Frame f{side, 1.f};
            studio::set_diameters(f, 224, float(side - 10), &s);
            studio::configure_icons(f, s, float(side - 10), 1.5f, 48);
            std::array<double, 180> ms{};
            for (int i = -20; i < int(ms.size()); ++i) {
                f.nebula_time = (i + 20) / 30.f;
                const auto start = Clock::now();
                const auto image = renderer.draw_transient(s, f);
                if (!image)
                    return 64;
                if (i >= 0)
                    ms[i] = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
            }
            std::sort(ms.begin(), ms.end());
            std::printf("%s %d median %.3f ms p95 %.3f ms\n",
                        style == studio::SpaceStyle::Nova ? "Nova" : "Eclipse", side, ms[90], ms[170]);
        }
    }
    return 0;
}

static bool solar_frames(studio::Renderer& renderer, studio::Space s, std::ofstream* output, float start) {
    const bool nova = s.style == studio::SpaceStyle::Nova;
    const int diameter = nova ? 1280 : 1160;
    s.items.resize(1);
    s.open_title.visible = false;
    s.ripple = true;
    auto sample = [&](bool open, float time) {
        studio::Frame f{open ? diameter : 300, open ? 1.f : 0.f};
        f.nebula_time = time;
        studio::set_diameters(f, 300, static_cast<float>(diameter), &s);
        const auto image = renderer.draw(s, f);
        BITMAP bitmap{};
        if (!image || !GetObjectW(image, sizeof(bitmap), &bitmap))
            throw std::runtime_error("Solar draw failed");
        const auto* pixels = static_cast<const DWORD*>(bitmap.bmBits);
        std::vector<DWORD> frame(pixels, pixels + f.side * f.side);
        DeleteObject(image);
        return frame;
    };
    studio::Frame repeated{300, 0.f};
    studio::set_diameters(repeated, 300, float(diameter), &s);
    const auto buffer = renderer.draw_transient(s, repeated);
    if (!buffer || renderer.draw_transient(s, repeated) != buffer)
        return false;
    const auto rest = sample(false, 0);
    if (output) {
        output->write(reinterpret_cast<const char*>(rest.data()), rest.size() * sizeof(DWORD));
        for (int step = 0; step < 12; ++step) {
            const auto open = sample(true, start + step * .5f);
            output->write(reinterpret_cast<const char*>(open.data()), open.size() * sizeof(DWORD));
        }
        return output->good();
    }
    if (rest.front() || rest != sample(false, 1.5f))
        return false;
    const auto first = sample(true, 0), second = sample(true, 1.5f);
    // The six-second light cycle must not reset the independent filament motion.
    const auto later = sample(true, 6);
    int displaced[4]{};
    int above = 0;
    for (int i = 0; i < diameter * diameter; ++i) {
        const int x = i % diameter - diameter / 2, y = i / diameter - diameter / 2;
        if (nova && y < -495 && (first[i] >> 24) > 10)
            ++above;
        if (std::abs(int(GetGValue(first[i])) - int(GetGValue(later[i]))) > 24 &&
            std::hypot(x, y) > (nova ? 460 : 415))
            ++displaced[(x > 0) + 2 * (y > 0)];
    }
    if ((nova && above < 250) || *std::min_element(displaced, displaced + 4) < 30 ||
        later == first) {
        std::fprintf(stderr, "Solar style %d, top %d, displaced pixels %d %d %d %d\n",
                     int(s.style), above, displaced[0], displaced[1], displaced[2], displaced[3]);
        return false;
    }
    int rim = 0, loops = 0, flare = 0, surface = 0;
    for (int i = 0; i < diameter * diameter; ++i) {
        const int x = i % diameter - diameter / 2, y = i / diameter - diameter / 2;
        const auto radius = std::hypot(x, y);
        if (first[i] == second[i])
            continue;
        if (radius < (nova ? 128 : 320))
            return false;
        if (radius < 320)
            ++surface;
        if (radius > 410 && radius < 470)
            ++rim;
        if (radius > 490)
            ++loops;
        if (std::hypot(x + 312, y + 318) < 65)
            ++flare;
    }
    if (rim < 4000 || (nova ? (loops < 2000 || surface < 5000) : flare < 1000))
        return false;
    if (!nova) {
        // A traveling highlight alone should not pass the slow pulse check.
        const auto brightness = [diameter](const std::vector<DWORD>& pixels) {
            unsigned total = 0;
            for (int y = -40; y < 40; ++y)
                for (int x = -40; x < 40; ++x) {
                    const auto pixel = pixels[(diameter / 2 - 318 + y) * diameter + diameter / 2 - 312 + x];
                    total += GetRValue(pixel) + GetGValue(pixel) + GetBValue(pixel);
                }
            return total / (80 * 80 * 3);
        };
        const auto middle = brightness(first);
        if (brightness(second) < middle + 10 || brightness(sample(true, 4.5f)) + 10 > middle)
            return false;
    }
    s.ripple = false;
    if (sample(true, 0) != sample(true, 1.5f))
        return false;
    s.ripple = true;
    s.blur = 0;
    return sample(true, 0) == sample(true, 1.5f);
}

static bool gallery_frames(studio::Renderer& renderer, studio::Space s, std::ofstream* output) {
    s.style = studio::SpaceStyle::Nebula;
    s.closed_title.visible = s.open_title.visible = false;
    s.items.resize(1);
    s.ripple = true;
    s.blur = 18;
    for (size_t i = 0; i < studio::nebula_profiles.size(); ++i) {
        s.open_nebula = s.closed_nebula = static_cast<studio::NebulaPreset>(i + 1);
        const int size = output ? 2 * studio::nebula_profiles[i].half : 400;
        auto sample = [&](float progress, float time) {
            studio::Frame f{size, progress};
            f.nebula_time = time;
            studio::set_diameters(f, float(size), float(size), &s);
            auto image = renderer.draw_transient(s, f);
            BITMAP bitmap{};
            if (!image || !GetObjectW(image, sizeof(bitmap), &bitmap))
                throw std::runtime_error("Nebula preset draw failed");
            const auto* pixels = static_cast<const DWORD*>(bitmap.bmBits);
            return std::vector<DWORD>(pixels, pixels + size * size);
        };
        if (output) {
            for (int step = -1; step < 8; ++step) {
                const auto frame = sample(step < 0 ? 0.f : 1.f, step * .25f);
                output->write(reinterpret_cast<const char*>(frame.data()), frame.size() * sizeof(DWORD));
            }
            continue;
        }
        const auto rest = sample(0,0), first = sample(1,0), next = sample(1,.75f);
        if (rest.front() || first.front() || rest != sample(0,1))
            return false;
        int moving = 0;
        for (int j = 0; j < size * size; ++j) {
            if (first[j] == next[j])
                continue;
            const int x = j % size - size/2, y = j / size - size/2;
            if (std::hypot(x,y) < size * .08)
                return false;
            ++moving;
        }
        if (moving < 500)
            return false;
        s.ripple = false;
        if (sample(1,0) != sample(1,1))
            return false;
        s.ripple = true;
    }
    return !output || output->good();
}

static bool migrating_loops(studio::Renderer& renderer, studio::Space s) {
    s.style = studio::SpaceStyle::Nova;
    s.ripple = true;
    s.blur = 18;
    studio::Frame f{640,1.f};
    studio::set_diameters(f, 224, 640, &s);
    // Outer loops must appear and completely clear. A second moving copy
    // over the original cannot clear the peak light in the fixed sectors.
    std::array<int, 16> lit{}, dark{};
    for (int step = 0; step < 24; ++step) {
        f.nebula_time = step * .5f;
        BITMAP bitmap{};
        auto image = renderer.draw_transient(s, f);
        if (!image || !GetObjectW(image, sizeof(bitmap), &bitmap))
            return false;
        const auto* pixels = static_cast<const DWORD*>(bitmap.bmBits);
        std::array<int,16> peak{};
        for (int ray = 0; ray < 256; ++ray) {
            const double a = ray * std::numbers::pi / 128;
            for (int r = 258; r < 310; ++r) {
                const int x = 320 + std::lround(r*std::cos(a)), y = 320 + std::lround(r*std::sin(a));
                peak[ray/16] = std::max(peak[ray/16], int(GetGValue(pixels[640*y+x])));
            }
        }
        for (int j = 0; j < 16; ++j) {
            lit[j] += peak[j] > 80;
            dark[j] += peak[j] < 8;
        }
    }
    int changed = 0;
    for (int j = 0; j < 16; ++j)
        changed += lit[j] && dark[j];
    std::printf("Nova: full loop birth and extinction in %d/16 sectors over 12 s\n", changed);
    return changed >= 9;
}

int wmain(int argc, wchar_t** argv) {
    studio::LruCache<int, int> cache(3);
    cache.insert(1, 10);
    cache.insert(2, 20);
    cache.insert(3, 30);
    if (!cache.find(1) || *cache.find(1) != 10)
        return 40;
    cache.insert(4, 40);
    if (cache.find(2) || !cache.find(1) || !cache.find(3) || cache.size() != 3 || cache.evictions() != 1)
        return 41;
    cache.insert(1, 11);
    if (*cache.find(1) != 11 || cache.size() != 3)
        return 42;
    cache.clear();
    if (cache.size() || cache.find(1))
        return 43;
    std::unordered_set<int> visible_keys;
    for (int i = 0; i < 600; ++i)
        visible_keys.insert(i);
    cache.protect(visible_keys);
    for (int i = 0; i < 600; ++i)
        cache.insert(i, i);
    // Every visible key survives even when the viewport exceeds the history budget.
    for (int i = 0; i < 600; ++i)
        if (!cache.find(i) || *cache.find(i) != i)
            return 44;
    cache.protect({});
    if (cache.size() != 3)
        return 45;
    studio::Renderer renderer;
    const auto spaces = studio::defaults();
    const auto& drop = spaces.front();
    const std::wstring_view option = argc >= 3 ? argv[1] : L"";
    if (argc == 2 && std::wstring_view(argv[1]) == L"--solar-bench")
        return solar_benchmark(renderer, drop);
    const bool nova = option == L"--nova" || option == L"--nova-empty";
    const bool eclipse = option == L"--eclipse" || option == L"--eclipse-empty";
    if (option == L"--nebula" || option == L"--nebula-samples" || option == L"--nebula-empty" ||
        nova || eclipse) {
        const bool compare = option == L"--nebula-samples";
        const bool empty = option.ends_with(L"-empty");
        auto demo = drop;
        demo.style = nova ? studio::SpaceStyle::Nova : eclipse ? studio::SpaceStyle::Eclipse :
                                                                studio::SpaceStyle::Nebula;
        demo.name = nova ? L"Nova" : eclipse ? L"Eclipse" : empty ? L"Space 4" : L"Туманность";
        demo.items.resize(empty ? 0 : compare ? 1 : 6);
        demo.open_title.visible = !compare;
        demo.ripple = true;
        studio::Frame f{640};
        std::ofstream out(std::filesystem::path(argv[2]), std::ios::binary);
        const int frames = compare ? 4 : nova ? 360 : empty && !eclipse ? 60 : 180;
        for (int i = 0; i < frames; ++i) {
            if (compare) {
                f.side = i ? 1424 : 320;
                f.progress = i ? 1.f : 0.f;
                f.nebula_time = i * .61f;
                studio::set_diameters(f, 320, 1424, &demo);
            } else {
                f.progress = (empty || nova || eclipse) ? 1.f : std::clamp((i - 15) / 25.f, 0.f, 1.f);
                f.nebula_time = i / 30.f;
                studio::set_diameters(f, 224, 630, &demo);
                studio::configure_icons(f, demo, 630, 1.5f, 48);
            }
            auto image = renderer.draw(demo, f);
            BITMAP bitmap{};
            if (!image || !GetObjectW(image, sizeof(bitmap), &bitmap) ||
                !out.write(static_cast<const char*>(bitmap.bmBits), f.side * f.side * 4))
                return 64;
            DeleteObject(image);
        }
        return 0;
    }
    if (option == L"--gallery") {
        std::ofstream samples(std::filesystem::path(argv[2]), std::ios::binary);
        return gallery_frames(renderer, drop, &samples) ? 0 : 66;
    }
    const bool solar = option == L"--solar-samples" || option == L"--solar-static";
    std::ofstream frames;
    if (solar)
        frames.open(std::filesystem::path(argv[2]), std::ios::binary);
    for (auto style : {studio::SpaceStyle::Nova, studio::SpaceStyle::Eclipse}) {
        auto demo = drop;
        demo.style = style;
        if (option == L"--solar-static" && style == studio::SpaceStyle::Nova)
            demo.blur = 0;
        if (!solar_frames(renderer, demo, solar ? &frames : nullptr, solar && argc == 4 ? float(_wtoi(argv[3])) : 0.f)) {
            std::fprintf(stderr, "Expected independent solar rim, loops and eclipse pulse.\n");
            return 65;
        }
    }
    if (solar)
        return 0;
    if (!migrating_loops(renderer, drop) || !gallery_frames(renderer, drop, nullptr))
        return 66;
    if (!check_nebula(renderer, drop)) {
        std::fprintf(stderr, "Expected inward flow across the luminous band with a still halo and center.\n");
        return 63;
    }
    for (int t : {0, 40, 100}) {
        studio::Frame f{800, t / 100.f};
        HBITMAP h = renderer.draw(drop, f);
        DIBSECTION dib{};
        if (!h || !GetObjectW(h, sizeof(dib), &dib))
            return 1;
        const auto* pixels = static_cast<const unsigned char*>(dib.dsBm.bmBits);
        if (!pixels || pixels[3] != 0 || pixels[(400 * 800 + 400) * 4 + 3] < 120) {
            std::fprintf(stderr, "Frame %d alpha corner=%u center=%u\n", t, pixels ? pixels[3] : 0,
                         pixels ? pixels[(400 * 800 + 400) * 4 + 3] : 0);
            return 2;
        }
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
    if (sample().empty() || renderer.cache_stats().pending != 1)
        return 46;
    renderer.detach(recipient);
    if (renderer.cache_stats().pending || renderer.cache_stats().icons)
        return 47;
    const auto pending = sample();
    if (pending.empty())
        return 48;
    MSG msg{};
    const auto start = GetTickCount64();
    auto resolved = pending;
    // A notification from before detach can still be queued. Wait for the current request.
    while (renderer.cache_stats().pending) {
        if (GetTickCount64() - start > 5000)
            return 5;
        if (PeekMessageW(&msg, recipient, studio::icon_ready, studio::icon_ready, PM_REMOVE))
            resolved = sample();
        else
            MsgWaitForMultipleObjects(0, nullptr, FALSE, 50, QS_POSTMESSAGE);
    }
    if (resolved.empty() || pending == resolved)
        return 6;
    // A successful first draw used to turn back into a question mark on the next cache hit.
    const auto loaded = renderer.cache_stats();
    for (int repeat = 1; repeat <= 3; ++repeat) {
        const auto redraw = sample();
        const auto stats = renderer.cache_stats();
        if (redraw != resolved || stats.hits != loaded.hits + repeat || stats.misses != loaded.misses ||
            stats.pending || stats.icons != 1) {
            std::fprintf(stderr, "Cached Shell icon changed on redraw %d (placeholder=%d)\n", repeat,
                         redraw == pending);
            return 62;
        }
    }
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
    real.title_below = true;
    studio::set_diameters(open, 144, 392, &real);
    const auto below = sample();
    int ink = 0;
    for (int y = open.caption.top; y < open.caption.bottom; ++y)
        for (int x = open.caption.left; x < open.caption.right; ++x) {
            const auto offset = (y * 420 + x) * 4;
            if (below.at(offset + 1) > 100 && below.at(offset + 3) > 100)
                ++ink;
        }
    if (ink < 10 || open.caption.top <= studio::bottom_point(open).y)
        return 61;
    real.title_below = false;
    open = {420, 0.f};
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
    const auto layouts = renderer.cache_stats().text_layouts;
    if (!layouts || sample() != first_page || renderer.cache_stats().text_layouts != layouts)
        return 58;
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
    real.items.clear();
    for (int i = 0; i < 5000; ++i)
        real.items.push_back({L"File", L"C:/WidgetStudio-nonexistent-render-test/" + std::to_wstring(i), -1});
    open = {420, 1};
    open.notify = recipient;
    studio::set_diameters(open, 144, 392, &real);
    studio::configure_icons(open, real, 392, 1, 48);
    if (sample().empty() || renderer.cache_stats().pending > static_cast<size_t>(open.last(5000)))
        return 49;
    open.reveal(4999, 5000);
    if (sample().empty())
        return 50;
    const auto viewport = static_cast<size_t>(open.last(5000) - open.first(5000));
    if (renderer.cache_stats().pending > viewport)
        return 51;
    open.progress = 0;
    if (sample().empty() || renderer.cache_stats().pending || renderer.cache_stats().icons)
        return 52;
    real.open_shape = studio::make_shape_preset(studio::ShapePreset::Square);
    real.open_title.visible = false;
    real.icon_mode = studio::IconMode::Small;
    open = {1800, 1};
    open.notify = recipient;
    studio::set_diameters(open, 144, 1800, &real);
    studio::configure_icons(open, real, 1800, 1, 48);
    if (open.last(5000) <= 256 || sample().empty() || renderer.cache_stats().pending != 256)
        return 53;
    HWND waiting = CreateWindowExW(0, L"STATIC", L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, nullptr, nullptr);
    studio::Space other;
    other.items.push_back({L"Other", std::filesystem::absolute(argv[0]).wstring(), -1});
    studio::Frame other_frame{420, 1};
    other_frame.notify = waiting;
    HBITMAP waiting_image = renderer.draw(other, other_frame);
    if (!waiting || !waiting_image || renderer.cache_stats().pending != 256)
        return 54;
    DeleteObject(waiting_image);
    // Releasing one viewport must wake a different viewport denied by the queue budget.
    renderer.detach(recipient);
    if (!PeekMessageW(&msg, waiting, studio::icon_ready, studio::icon_ready, PM_REMOVE))
        return 55;
    waiting_image = renderer.draw(other, other_frame);
    if (!waiting_image || renderer.cache_stats().pending != 1)
        return 56;
    DeleteObject(waiting_image);
    renderer.detach(waiting);
    if (renderer.cache_stats().pending || renderer.cache_stats().icons)
        return 57;
    DestroyWindow(waiting);
    DestroyWindow(recipient);
    std::printf("D3D11: %s\n", renderer.software() ? "WARP" : "hardware");
    return 0;
}
