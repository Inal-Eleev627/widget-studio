#include <windows.h>
#include <array>
#include <cstdio>
#include <vector>

#pragma pack(push, 2)
struct IconEntry {
    BYTE width, height, colors, reserved;
    WORD planes, bits;
    DWORD bytes;
    WORD id;
};
#pragma pack(pop)

bool check(const char* path) {
    HMODULE module = LoadLibraryExA(path, nullptr, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
    if (!module)
        return false;
    const HRSRC resource = FindResourceW(module, MAKEINTRESOURCEW(101), RT_GROUP_ICON);
    bool valid = resource != nullptr;
    if (valid) {
        const auto* group = static_cast<const WORD*>(LockResource(LoadResource(module, resource)));
        const DWORD length = SizeofResource(module, resource);
        valid = group && length >= 6 && group[0] == 0 && group[1] == 1 &&
                length >= 6 + group[2] * sizeof(IconEntry);
        for (const int size : {16, 32, 48, 256}) {
            bool present = false;
            if (valid) {
                const auto* entries = reinterpret_cast<const IconEntry*>(group + 3);
                for (WORD i = 0; i < group[2]; ++i)
                    present |= (entries[i].width ? entries[i].width : 256) == size &&
                               (entries[i].height ? entries[i].height : 256) == size;
            }
            valid &= present;
            HICON icon = static_cast<HICON>(LoadImageW(module, MAKEINTRESOURCEW(101), IMAGE_ICON, size, size, 0));
            ICONINFO info{};
            bool pixels_valid = icon && GetIconInfo(icon, &info);
            if (pixels_valid) {
                BITMAP bitmap{};
                GetObjectW(info.hbmColor, sizeof(bitmap), &bitmap);
                BITMAPINFO dib{};
                dib.bmiHeader = {sizeof(BITMAPINFOHEADER), size, -size, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
                std::vector<DWORD> pixels(static_cast<size_t>(size) * size);
                HDC dc = GetDC(nullptr);
                pixels_valid = bitmap.bmWidth == size && bitmap.bmHeight == size &&
                               GetDIBits(dc, info.hbmColor, 0, size, pixels.data(), &dib, DIB_RGB_COLORS) == size;
                ReleaseDC(nullptr, dc);
                unsigned clear = 0, translucent = 0, blue = 0;
                for (DWORD pixel : pixels) {
                    const DWORD alpha = pixel >> 24;
                    clear += alpha == 0;
                    translucent += alpha > 0 && alpha < 255;
                    blue += alpha > 128 && (pixel & 255) > ((pixel >> 16) & 255);
                }
                pixels_valid &= clear > pixels.size() / 4 && translucent > 0 && blue > pixels.size() / 10;
                DeleteObject(info.hbmColor);
                DeleteObject(info.hbmMask);
            }
            if (icon)
                DestroyIcon(icon);
            valid &= pixels_valid;
        }
    }
    FreeLibrary(module);
    if (!valid)
        std::fprintf(stderr, "Missing multiresolution transparent blue app icon: %s\n", path);
    return valid;
}
int main(int argc, char** argv) {
    return argc == 3 && check(argv[1]) && check(argv[2]) ? 0 : 1;
}
