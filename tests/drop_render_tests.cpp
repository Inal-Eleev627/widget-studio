#include "graphics/drop_renderer.hpp"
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
        if (argc > 1) {
            std::ofstream out(std::filesystem::path(argv[1]) / (std::to_wstring(t) + L".bgra"),
                              std::ios::binary);
            if (!out.write(reinterpret_cast<const char*>(pixels), 800 * 800 * 4))
                return 3;
        }
        DeleteObject(h);
    }
    return 0;
}
