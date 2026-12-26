#include "drop_renderer.hpp"
#include "layout.hpp"
#include "icon_plan.hpp"
#include "lights.hpp"
#include "contour.hpp"
#include "lru_cache.hpp"
#include "nebula_field.hpp"
#include "nebula_contour.hpp"
#include "solar_contour.hpp"
#include <list>
#include <type_traits>
#include <d3d11.h>
#include <dcomp.h>
#include <d2d1_1.h>
#include <dwrite.h>
#include <shellapi.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <stdexcept>
#include <unordered_map>
#include <thread>
#include <condition_variable>
#include <deque>
#include <mutex>
#include "drop_vs.h"
#include "drop_ps.h"
#include "drop_nebula.h"
#include "drop_solar.h"
#include "drop_solarBake.h"

using Microsoft::WRL::ComPtr;
namespace studio {
namespace {
void require(HRESULT hr) {
    if (FAILED(hr))
        throw hr;
}
struct Apartment {
    HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    ~Apartment() {
        if (SUCCEEDED(hr))
            CoUninitialize();
    }
};
std::filesystem::path assets() {
    wchar_t file[32768]{};
    GetModuleFileNameW(nullptr, file, 32768);
    return std::filesystem::path(file).parent_path() / L"assets";
}
float smooth(float begin, float end, float x) {
    float q = std::clamp((x - begin) / (end - begin), 0.f, 1.f);
    return q * q * (3 - 2 * q);
}
struct Vec4 {
    float x = 0, y = 0, z = 0, w = 0;
};
struct Blob {
    Vec4 box, shade, rotation;
};
struct Params {
    Vec4 state, pointer, accent, mapping, geometry;
    Blob lights[9];
    std::array<float, 128> contour;
};
struct Pose {
    float x, y, scale, opacity, angle;
};
float icon_progress(int index, float progress) {
    const int phase = ((index % 9) * 5) % 9;
    return smooth(.04f + .019f * phase, .77f + .018f * phase, progress);
}
Pose pose(int i, int n, float t, const Frame* frame = nullptr) {
    auto [x, y, k] = frame ? water::slot(*frame, n, i) : water::slot(n, i);
    auto a = water::pigments[i % 9];
    const float u = icon_progress(i, t);
    const float arc = std::sin(u * 3.141593f), turn = arc * (.49f + .07f * (i % 5));
    const float px = std::lerp(a.x, x - 400, u), py = std::lerp(a.y, y - 400, u);
    return {400 + px * std::cos(turn) - py * std::sin(turn), 400 + py * std::cos(turn) + px * std::sin(turn),
            std::lerp(.24f, k, u), smooth(.39f, .94f, u), (1 - u) * a.angle + .45f * arc};
}
struct Image {
    UINT w = 0, h = 0;
    std::vector<BYTE> pixels;
};
// Shell extensions can be slow. Only the UI thread touches D2D resources.
class ShellIcons {
    using Icon = std::unique_ptr<std::remove_pointer_t<HICON>, decltype(&DestroyIcon)>;
    struct Request {
        std::vector<HWND> listeners;
        Icon icon{nullptr, DestroyIcon};
        bool ready = false;
        uint64_t generation = 0;
    };
    struct Work {
        std::wstring path;
        uint64_t generation;
    };
    mutable std::mutex mutex;
    std::condition_variable_any available;
    std::unordered_map<std::wstring, Request> requests;
    std::unordered_set<HWND> capacity_waiters;
    std::deque<Work> work;
    uint64_t next_generation = 0;
    std::jthread worker;
    void capacity_available() {
        if (requests.size() >= 256)
            return;
        for (auto window : capacity_waiters)
            PostMessageW(window, icon_ready, 0, 0);
        capacity_waiters.clear();
    }
    void process(std::stop_token stop) {
        Apartment com;
        while (!stop.stop_requested()) {
            std::unique_lock lock(mutex);
            if (!available.wait(lock, stop, [&] { return !work.empty(); }))
                return;
            auto current = std::move(work.front());
            work.pop_front();
            lock.unlock();
            SHFILEINFOW data{};
            SHGetFileInfoW(current.path.c_str(), 0, &data, sizeof(data), SHGFI_ICON | SHGFI_LARGEICON);
            Icon image(data.hIcon, DestroyIcon);
            lock.lock();
            auto it = requests.find(current.path);
            // A cancelled path may already have a newer request for another viewport.
            if (it == requests.end() || it->second.generation != current.generation)
                continue;
            it->second.icon = std::move(image);
            it->second.ready = true;
            for (auto window : it->second.listeners)
                PostMessageW(window, icon_ready, 0, 0);
        }
    }

  public:
    bool take(const std::wstring& path, HWND window, HICON& icon) {
        std::lock_guard lock(mutex);
        if (requests.size() >= 256 && !requests.contains(path)) {
            capacity_waiters.insert(window);
            return false;
        }
        auto [it, inserted] = requests.try_emplace(path);
        auto& pending = it->second;
        if (pending.ready) {
            icon = pending.icon.release();
            requests.erase(it);
            capacity_available();
            return true;
        }
        auto& waiting = pending.listeners;
        if (std::find(waiting.begin(), waiting.end(), window) == waiting.end())
            waiting.push_back(window);
        if (inserted) {
            pending.generation = ++next_generation;
            work.push_back({path, pending.generation});
            if (!worker.joinable())
                worker = std::jthread([this](std::stop_token stop) { process(stop); });
            available.notify_one();
        }
        return false;
    }
    void retain(HWND window, const std::unordered_set<std::wstring>& visible) {
        std::lock_guard lock(mutex);
        if (visible.empty())
            capacity_waiters.erase(window);
        std::erase_if(requests, [&](auto& entry) {
            if (!visible.contains(entry.first))
                std::erase(entry.second.listeners, window);
            return entry.second.listeners.empty();
        });
        std::erase_if(work, [&](const Work& queued) {
            const auto it = requests.find(queued.path);
            return it == requests.end() || it->second.generation != queued.generation;
        });
        capacity_available();
    }
    size_t size() const {
        std::lock_guard lock(mutex);
        return requests.size();
    }
    void clear() {
        std::lock_guard lock(mutex);
        requests.clear();
        work.clear();
        capacity_waiters.clear();
    }
};
Image decode(IWICImagingFactory* codec, IWICBitmapSource* src, UINT limit = 2048) {
    UINT w, h;
    require(src->GetSize(&w, &h));
    ComPtr<IWICBitmapScaler> scaler;
    if (std::max(w, h) > limit) {
        UINT longest = std::max(w, h);
        w = std::max(1u, w * limit / longest);
        h = std::max(1u, h * limit / longest);
        require(codec->CreateBitmapScaler(&scaler));
        require(scaler->Initialize(src, w, h, WICBitmapInterpolationModeLinear));
        src = scaler.Get();
    }
    ComPtr<IWICFormatConverter> convert;
    require(codec->CreateFormatConverter(&convert));
    require(convert->Initialize(src, GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0,
                                WICBitmapPaletteTypeCustom));
    Image result{w, h, std::vector<BYTE>(w * h * 4)};
    require(convert->CopyPixels(nullptr, w * 4, w * h * 4, result.pixels.data()));
    return result;
}
} // namespace

struct Renderer::Impl {
    Apartment apartment;
    ComPtr<IWICImagingFactory> codec;
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<ID3D11VertexShader> vertex;
    ComPtr<ID3D11PixelShader> pixel, nebula, solar;
    ComPtr<ID3D11ShaderResourceView> nova_map, eclipse_map;
    std::array<ComPtr<ID3D11ShaderResourceView>, nebula_profiles.size()> gallery;
    ComPtr<ID3D11Buffer> constants;
    ComPtr<ID3D11SamplerState> sampler;
    ComPtr<ID3D11ShaderResourceView> lut, scene, cloud, core, emission;
    struct StrokeMap {
        std::vector<ShapePoint> path;
        ComPtr<ID3D11ShaderResourceView> map;
    };
    std::list<StrokeMap> strokes;
    ComPtr<ID3D11Texture2D> target, stage;
    struct Layer {
        ComPtr<IDCompositionTarget> tree;
        ComPtr<IDCompositionVisual> visual;
        ComPtr<IDCompositionSurface> pixels;
        int width = 0, height = 0;
        LONG left = 0, top = 0;
        float spread = -1.f;
        RECT caption{};
    };
    ComPtr<IDCompositionDevice> compositor;
    std::unordered_map<HWND, Layer> layers;
    ComPtr<ID3D11RenderTargetView> view;
    ComPtr<ID2D1DeviceContext> canvas;
    ComPtr<ID2D1Bitmap1> surface;
    ComPtr<ID2D1SolidColorBrush> brush;
    ComPtr<IDWriteFactory> write;
    ComPtr<IDWriteTextFormat> title, label, empty, file_label;
    ComPtr<ID2D1Bitmap> samples;
    LruCache<std::wstring, ComPtr<ID2D1Bitmap>> icons{512};
    std::unordered_map<HWND, std::unordered_set<std::wstring>> visible_icons;
    uint64_t icon_hits = 0, icon_misses = 0;
    void visibility(HWND window, std::unordered_set<std::wstring> visible) {
        // Requests belong to the viewport that asked for them, never to the directory.
        auto found = visible_icons.find(window);
        if (found == visible_icons.end() && visible.empty())
            return;
        if (found != visible_icons.end() && found->second == visible)
            return;
        shell.retain(window, visible);
        if (visible.empty())
            visible_icons.erase(window);
        else
            visible_icons[window] = std::move(visible);
        std::unordered_set<std::wstring> protected_paths;
        for (const auto& entry : visible_icons)
            protected_paths.insert(entry.second.begin(), entry.second.end());
        icons.protect(std::move(protected_paths));
        if (visible_icons.empty())
            icons.clear();
    }
    ShellIcons shell;
    bool software = false;
    int side = 0;
    bool desktop = false;
    float aspect = 1;

    Image read(const std::filesystem::path& path, UINT limit = 2048) {
        ComPtr<IWICBitmapDecoder> file;
        require(codec->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ,
                                                 WICDecodeMetadataCacheOnDemand, &file));
        ComPtr<IWICBitmapFrameDecode> frame;
        require(file->GetFrame(0, &frame));
        return decode(codec.Get(), frame.Get(), limit);
    }
    ComPtr<ID2D1Bitmap> bitmap(const Image& img) {
        ComPtr<ID2D1Bitmap> result;
        auto bp = D2D1::BitmapProperties(
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
        require(canvas->CreateBitmap(D2D1::SizeU(img.w, img.h), img.pixels.data(), 4 * img.w, &bp, &result));
        return result;
    }
    ComPtr<ID3D11ShaderResourceView> texture(UINT w, UINT h, DXGI_FORMAT format, const void* ptr,
                                             UINT pitch) {
        D3D11_TEXTURE2D_DESC cfg{};
        cfg.Width = w;
        cfg.Height = h;
        cfg.MipLevels = cfg.ArraySize = cfg.SampleDesc.Count = 1;
        cfg.Format = format;
        cfg.Usage = D3D11_USAGE_IMMUTABLE;
        cfg.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        D3D11_SUBRESOURCE_DATA data{ptr, pitch, 0};
        ComPtr<ID3D11Texture2D> tex;
        ComPtr<ID3D11ShaderResourceView> resource;
        require(device->CreateTexture2D(&cfg, &data, &tex));
        require(device->CreateShaderResourceView(tex.Get(), nullptr, &resource));
        return resource;
    }
    void background(bool useDesktop) {
        if (scene && useDesktop == desktop)
            return;
        Image img;
        if (useDesktop) {
            wchar_t path[32768]{};
            if (SystemParametersInfoW(SPI_GETDESKWALLPAPER, 32768, path, 0) && path[0]) {
                try {
                    img = read(path, 1024);
                } catch (HRESULT) {
                }
            }
        }
        if (!img.w)
            img = read(assets() / L"lake.png", 1024);
        aspect = static_cast<float>(img.w) / img.h;
        desktop = useDesktop;
        scene = texture(img.w, img.h, DXGI_FORMAT_B8G8R8A8_UNORM, img.pixels.data(), img.w * 4);
    }
    ID3D11ShaderResourceView* solar_map(SpaceStyle style) {
        if (!solar)
            require(device->CreatePixelShader(drop_solar, sizeof(drop_solar), nullptr, &solar));
        const bool eclipse = style == SpaceStyle::Eclipse;
        auto& map = eclipse ? eclipse_map : nova_map;
        if (!map) {
            const auto img = read(assets() / (eclipse ? L"eclipse.png" : L"nova.png"), 1536);
            auto plate = texture(img.w, img.h, DXGI_FORMAT_B8G8R8A8_UNORM, img.pixels.data(), img.w * 4);
            // Cache both states in one premultiplied atlas. The gallery and temporary
            // render target view are released after a single GPU pass, without readback.
            D3D11_TEXTURE2D_DESC cfg{};
            cfg.Width = 1536;
            cfg.Height = 1088;
            cfg.MipLevels = cfg.ArraySize = cfg.SampleDesc.Count = 1;
            cfg.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
            cfg.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
            ComPtr<ID3D11Texture2D> atlas;
            ComPtr<ID3D11RenderTargetView> output;
            ComPtr<ID3D11PixelShader> bake;
            require(device->CreateTexture2D(&cfg, nullptr, &atlas));
            require(device->CreateRenderTargetView(atlas.Get(), nullptr, &output));
            require(device->CreatePixelShader(drop_solarBake, sizeof(drop_solarBake), nullptr, &bake));
            Params data{};
            data.mapping.w = eclipse ? 1.f : 0.f;
            ID3D11ShaderResourceView* inputs[]{nullptr, plate.Get()};
            pass(data, bake.Get(), output.Get(), cfg.Width, cfg.Height, inputs, ARRAYSIZE(inputs));
            require(device->CreateShaderResourceView(atlas.Get(), nullptr, &map));
        }
        return map.Get();
    }
    void prepare_nebula(bool classic) {
        if (!nebula)
            require(device->CreatePixelShader(drop_nebula, sizeof(drop_nebula), nullptr, &nebula));
        if (!classic || core)
            return;
        auto map = [&](const wchar_t* name, UINT size) {
            const auto img = read(assets() / name, size);
            return texture(img.w, img.h, DXGI_FORMAT_B8G8R8A8_UNORM, img.pixels.data(), img.w * 4);
        };
        cloud = map(L"nebula.png", 1536);
        emission = map(L"nebula-emission.png", 1536);
        core = map(L"nebula-rest.png", 640);
    }
    ID3D11ShaderResourceView* nebula_map(NebulaPreset preset, const Shape& shape) {
        if (preset == NebulaPreset::Classic)
            return stroke_map(shape);
        auto index = static_cast<size_t>(preset);
        auto& resource = gallery.at(index - 1);
        if (!resource) {
            const auto file = std::wstring(L"nebula-") + nebula_preset_ids[index] + L".png";
            const auto img = read(assets() / file, 1254);
            resource = texture(img.w, img.h, DXGI_FORMAT_B8G8R8A8_UNORM, img.pixels.data(), img.w * 4);
        }
        return resource.Get();
    }
    ID3D11ShaderResourceView* stroke_map(const Shape& shape) {
        if (shape.stroke.empty())
            return nullptr;
        for (auto it = strokes.begin(); it != strokes.end(); ++it)
            if (it->path == shape.stroke) {
                strokes.splice(strokes.begin(), strokes, it);
                return strokes.front().map.Get();
            }
        constexpr auto size = studio::nebula::resolution;
        auto pixels = studio::nebula::field(shape);
        strokes.push_front({shape.stroke, texture(size, size, DXGI_FORMAT_R8G8_UNORM, pixels.data(),
                                                  size * sizeof(studio::nebula::Distances))});
        if (strokes.size() > 16)
            strokes.pop_back();
        return strokes.front().map.Get();
    }
    void resize(int size) {
        if (side == size)
            return;
        canvas->SetTarget(nullptr);
        surface.Reset();
        view.Reset();
        target.Reset();
        stage.Reset();
        D3D11_TEXTURE2D_DESC cfg{};
        cfg.Width = cfg.Height = static_cast<UINT>(size);
        cfg.MipLevels = cfg.ArraySize = cfg.SampleDesc.Count = 1;
        cfg.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        cfg.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        require(device->CreateTexture2D(&cfg, nullptr, &target));
        require(device->CreateRenderTargetView(target.Get(), nullptr, &view));
        ComPtr<IDXGISurface> dx;
        require(target.As(&dx));
        auto bp = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
                                          D2D1::PixelFormat(cfg.Format, D2D1_ALPHA_MODE_PREMULTIPLIED));
        require(canvas->CreateBitmapFromDxgiSurface(dx.Get(), &bp, &surface));
        canvas->SetTarget(surface.Get());
        side = size;
    }
    ComPtr<IDWriteTextFormat> format(float size, DWRITE_FONT_WEIGHT weight) {
        ComPtr<IDWriteTextFormat> style;
        require(write->CreateTextFormat(L"Segoe UI", nullptr, weight, DWRITE_FONT_STYLE_NORMAL,
                                        DWRITE_FONT_STRETCH_NORMAL, size, L"ru-RU", &style));
        style->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        style->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        style->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        ComPtr<IDWriteInlineObject> dots;
        require(write->CreateEllipsisTrimmingSign(style.Get(), &dots));
        DWRITE_TRIMMING trimming{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
        style->SetTrimming(&trimming, dots.Get());
        return style;
    }
    Impl() {
        require(
            CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&codec)));
        constexpr D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
        auto create = [&](D3D_DRIVER_TYPE type) {
            return D3D11CreateDevice(nullptr, type, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, &level, 1,
                                     D3D11_SDK_VERSION, &device, nullptr, &context);
        };
        if (FAILED(create(D3D_DRIVER_TYPE_HARDWARE))) {
            software = true;
            require(create(D3D_DRIVER_TYPE_WARP));
        }
        require(device->CreateVertexShader(drop_vs, sizeof(drop_vs), nullptr, &vertex));
        require(device->CreatePixelShader(drop_ps, sizeof(drop_ps), nullptr, &pixel));
        D3D11_BUFFER_DESC cb{};
        cb.ByteWidth = sizeof(Params);
        cb.Usage = D3D11_USAGE_DYNAMIC;
        cb.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        cb.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        require(device->CreateBuffer(&cb, nullptr, &constants));
        D3D11_SAMPLER_DESC ss{};
        ss.Filter = D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT;
        ss.AddressU = D3D11_TEXTURE_ADDRESS_WRAP;
        ss.AddressV = ss.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        ss.MaxLOD = 0;
        ss.ComparisonFunc = D3D11_COMPARISON_NEVER;
        require(device->CreateSamplerState(&ss, &sampler));
        auto colors = std::make_unique<Vec4[]>(128 * 96);
        std::ifstream in(assets() / L"water.lut", std::ios::binary);
        if (!in.read(reinterpret_cast<char*>(colors.get()), 128 * 96 * sizeof(Vec4)))
            throw E_FAIL;
        for (int i = 0; i < 128; ++i) {
            colors[i].w = water::rest[i];
            colors[48 * 128 + i].w = water::open[i];
            colors[128 + i].w = studio::nebula::rest[i];
            colors[49 * 128 + i].w = studio::nebula::open[i];
            // The first two LUT rows are reserved for the original contours.
            for (size_t j = 0; j < nebula_profiles.size(); ++j) {
                colors[(2 + j) * 128 + i].w = nebula_profiles[j].edge[i] / 627.f;
                colors[(7 + j) * 128 + i].w = nebula_profiles[j].band[i] * .01f;
            }
            colors[50 * 128 + i].w = studio::nebula::band_percent[i] * .01f;
            colors[51 * 128 + i].w = studio::solar::boundary(SpaceStyle::Nova, false, i);
            colors[52 * 128 + i].w = studio::solar::boundary(SpaceStyle::Nova, true, i);
            colors[53 * 128 + i].w = studio::solar::boundary(SpaceStyle::Eclipse, false, i);
            colors[54 * 128 + i].w = studio::solar::boundary(SpaceStyle::Eclipse, true, i);
        }
        // Cyclic random field for independent bends along the circumference.
        // Tile 32 angular knots across the spare alpha channel. Duplicate
        // the first row at the time seam for linear filtering on both axes.
        unsigned seed = 0xa39e1u;
        for (int row = 55; row < 95; ++row)
            for (int i = 0; i < 128; ++i) {
                seed = seed * 1664525u + 1013904223u;
                colors[row * 128 + i].w = i < 32 ? float(seed >> 16) / 32767.5f - 1.f
                                                 : colors[row * 128 + (i % 32)].w;
            }
        for (int i = 0; i < 128; ++i)
            colors[95 * 128 + i].w = colors[55 * 128 + i].w;
        lut = texture(128, 96, DXGI_FORMAT_R32G32B32A32_FLOAT, colors.get(), 128 * sizeof(Vec4));
        ComPtr<IDXGIDevice> dxgi;
        require(device.As(&dxgi));
        require(D2D1CreateDeviceContextForDxgiDevice(dxgi.Get()));
        require(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                    reinterpret_cast<IUnknown**>(write.GetAddressOf())));
        title = format(39.f, DWRITE_FONT_WEIGHT_SEMI_BOLD);
        label = format(20.f, DWRITE_FONT_WEIGHT_SEMI_BOLD);
        file_label = format(19.f, DWRITE_FONT_WEIGHT_NORMAL);
        file_label->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
        file_label->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
        require(file_label->SetLineSpacing(DWRITE_LINE_SPACING_METHOD_UNIFORM, 22.f, 17.f));
        empty = format(24.f, DWRITE_FONT_WEIGHT_NORMAL);
        require(canvas->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1, 1), &brush));
        canvas->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
        samples = bitmap(read(assets() / L"samples.png"));
    }
    HRESULT D2D1CreateDeviceContextForDxgiDevice(IDXGIDevice* dxgi) {
        ComPtr<ID2D1Device> d2d;
        require(D2D1CreateDevice(dxgi, nullptr, &d2d));
        return d2d->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &canvas);
    }
    ID2D1Bitmap* icon(const std::wstring& path, HWND window) {
        if (auto* cached = icons.find(path)) {
            ++icon_hits;
            return cached->Get();
        }
        ++icon_misses;
        ComPtr<ID2D1Bitmap> image;
        HICON handle{};
        if (!window || !shell.take(path, window, handle))
            return nullptr;
        if (handle) {
            ComPtr<IWICBitmap> src;
            auto hr = codec->CreateBitmapFromHICON(handle, &src);
            DestroyIcon(handle);
            if (SUCCEEDED(hr))
                image = bitmap(decode(codec.Get(), src.Get()));
        }
        auto* result = image.Get();
        icons.insert(path, std::move(image));
        return result;
    }
    struct TextBlock {
        IDWriteTextFormat* style;
        float width;
        ComPtr<IDWriteTextLayout> layout;
    };
    LruCache<std::wstring, TextBlock> labels_cache{256};
    size_t text_layouts = 0;
    void text(const std::wstring& name, IDWriteTextFormat* style, float x, float y, float width,
              float alpha) {
        if (alpha <= 0)
            return;
        const bool file = style == file_label.Get();
        const auto* cached = labels_cache.find(name);
        if (!cached || cached->style != style || cached->width != width) {
            TextBlock block{style, width, {}};
            require(write->CreateTextLayout(name.c_str(), static_cast<UINT>(name.size()), style, width,
                                            file ? 44.f : 62.f, &block.layout));
            labels_cache.insert(name, std::move(block));
            cached = labels_cache.find(name);
            ++text_layouts;
        }
        auto output = [&](float offset) {
            canvas->DrawTextLayout({x - width / 2, y - (file ? 12.f : 31.f) + offset}, cached->layout.Get(),
                                   brush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
        };
        brush->SetColor(D2D1::ColorF(.06f, .11f, .18f, .65f * alpha));
        output(2.f);
        brush->SetColor(D2D1::ColorF(1.f, 1.f, 1.f, alpha));
        output(0.f);
    }
    struct Caption {
        TitleStyle style;
        std::wstring name;
        ComPtr<IDWriteTextLayout> layout;
        DWRITE_TEXT_METRICS metrics{};
    } captions_cache[2];

    RECT caption_bounds{};
    void draw_title(const Space& s, const Frame& f, bool expanded, float opacity) {
        const auto& style = expanded ? s.open_title : s.closed_title;
        if (!style.visible || opacity <= 0 || s.name.empty())
            return;
        if (expanded && style == TitleStyle{} && !f.custom) {
            text(s.name, title.Get(), 398.f, 147.f, 355, opacity);
            return;
        }
        auto& entry = captions_cache[expanded ? 1 : 0];
        if (!entry.layout || entry.name != s.name || entry.style.font != style.font ||
            entry.style.size != style.size || entry.style.bold != style.bold ||
            entry.style.italic != style.italic || entry.style.underline != style.underline) {
            ComPtr<IDWriteTextFormat> format;
            require(write->CreateTextFormat(
                style.font.c_str(), nullptr, style.bold ? DWRITE_FONT_WEIGHT_BOLD : DWRITE_FONT_WEIGHT_NORMAL,
                style.italic ? DWRITE_FONT_STYLE_ITALIC : DWRITE_FONT_STYLE_NORMAL,
                DWRITE_FONT_STRETCH_NORMAL, static_cast<float>(style.size), L"ru-RU", &format));
            require(format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP));
            ComPtr<IDWriteTextLayout> layout;
            const auto length = static_cast<UINT32>(s.name.size());
            require(write->CreateTextLayout(s.name.c_str(), length, format.Get(), 16384, 512, &layout));
            if (style.underline)
                require(layout->SetUnderline(TRUE, {0, length}));
            require(layout->GetMetrics(&entry.metrics));
            entry.layout = layout;
            entry.name = s.name;
            entry.style = style;
        }
        const float r = reference_radius(f);
        const float w = std::max(1.f, entry.metrics.width), h = entry.metrics.height;
        float scale, x, y;
        if (!expanded && s.title_below) {
            const auto& box = f.caption;
            if (IsRectEmpty(&box))
                return;
            scale = std::min({f.caption_em / style.size, (box.right - box.left) / (w + .4f * style.size),
                              (box.bottom - box.top) / (h + .1f * style.size)});
            x = (box.left + box.right - w * scale) * .5f;
            y = static_cast<float>(box.top);
            const auto pad = std::lround(.2f * style.size * scale) + 1;
            caption_bounds = {std::max(box.left, std::lround(x) - pad), box.top,
                              std::min(box.right, std::lround(x + w * scale) + pad), box.bottom};
        } else if (expanded && f.grid.plan && !f.grid.plan->title.empty()) {
            const auto& bounds = f.grid.plan->title;
            scale = (bounds.bottom - bounds.top) * f.content_zoom * side / (800.f * h);
            x = f.position(bounds.left);
            y = f.position(bounds.top);
        } else {
            scale = std::min(r / (expanded ? 384.f : 145.f), r * 1.65f / w);
            const float dx = (style.x - 50) * r / 50, dy = (style.y - 50) * r / 50;
            // Move the entire label inward near a rim, including hand-drawn indentations.
            const float center = side * .5f;
            auto fits = [&](float t) {
                for (int j : {-1, 1})
                    for (int i = -4; i <= 4; ++i) {
                        const POINT p{static_cast<LONG>(std::lround(center + dx * t + i * w * scale * .133f)),
                                      static_cast<LONG>(std::lround(center + dy * t + j * h * scale * .55f))};
                        if (!inside(f, p))
                            return false;
                    }
                return true;
            };
            for (int i = 0; i < 12 && !fits(0); ++i)
                scale *= .85f;
            float position = 1;
            if (!fits(1)) {
                float low = 0, high = 1;
                for (int i = 0; i < 10; ++i) {
                    const float mid = (low + high) * .5f;
                    if (fits(mid))
                        low = mid;
                    else
                        high = mid;
                }
                position = low;
            }
            x = center + dx * position - w * scale * .5f;
            y = center + dy * position - h * scale * .5f;
        }
        canvas->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale) * D2D1::Matrix3x2F::Translation(x, y));
        if (style.shadow) {
            brush->SetColor(D2D1::ColorF(0x07121f, .85f * opacity));
            canvas->DrawTextLayout({0, style.size * .07f}, entry.layout.Get(), brush.Get());
        }
        brush->SetColor(D2D1::ColorF(style.color, opacity));
        canvas->DrawTextLayout({0, 0}, entry.layout.Get(), brush.Get());
    }
    void content(const Space& s, const Frame& f) {
        caption_bounds = {};
        const float u = f.progress;
        const int count = static_cast<int>(s.items.size());
        if (f.notify) {
            const auto prior = visible_icons.find(f.notify);
            size_t visible_count = 0;
            bool unchanged = true;
            auto each_visible = [&](auto visit) {
                if (u > .24f)
                    for (int i = f.first(count), end = f.last(count); i < end; ++i)
                        if (s.items[i].sample < 0 && smooth(.39f, .94f, icon_progress(i, u)) > 0)
                            visit(s.items[i].path);
            };
            each_visible([&](const std::wstring& path) {
                ++visible_count;
                unchanged = unchanged && prior != visible_icons.end() && prior->second.contains(path);
            });
            const size_t previous_count = prior == visible_icons.end() ? 0 : prior->second.size();
            if (!unchanged || visible_count != previous_count) {
                std::unordered_set<std::wstring> visible;
                visible.reserve(visible_count);
                each_visible([&](const std::wstring& path) { visible.insert(path); });
                visibility(f.notify, std::move(visible));
            }
        }
        if (u <= .24f) {
            canvas->BeginDraw();
            canvas->SetTransform(D2D1::Matrix3x2F::Identity());
            draw_title(s, f, false, 1.f - smooth(.02f, .24f, u));
            if (s.cosmic() || s.position_locked) {
                require(canvas->EndDraw());
                return;
            }
            canvas->SetTransform(D2D1::Matrix3x2F::Identity());
            const auto point = anchor_point(f);
            const float size = anchor_size(f), a = 1.f - smooth(.08f, .23f, u);
            auto dot = D2D1::Ellipse(D2D1::Point2F(static_cast<float>(point.x), static_cast<float>(point.y)),
                                     size, size);
            // The tinted water remains visible through the grip. Light catches its upper-left rim.
            auto highlight = [&](float dx, float dy, float rx, float ry, unsigned color, float opacity) {
                const auto p = D2D1::Point2F(dot.point.x + size * dx, dot.point.y + size * dy);
                brush->SetColor(D2D1::ColorF(color, a * opacity));
                canvas->FillEllipse(D2D1::Ellipse(p, size * rx, size * ry), brush.Get());
            };
            highlight(0, .10f, 1.08f, 1.08f, 0x0c2341, .28f);
            highlight(0, 0, 1, 1, 0x95dcff, .20f);
            highlight(.07f, .54f, .56f, .23f, 0xb8edff, .36f);
            brush->SetColor(D2D1::ColorF(0xd7f2ff, .76f * a));
            canvas->DrawEllipse(dot, brush.Get(), std::clamp(size * .14f, .8f, 1.3f));
            highlight(-.31f, -.41f, .29f, .22f, 0xf6fdff, .95f);
            highlight(.24f, -.56f, .10f, .10f, 0xffffff, .72f);
            require(canvas->EndDraw());
            return;
        }
        const int n = static_cast<int>(s.items.size());
        const int hovered = item_at(s, f, f.hover);
        const auto scale = D2D1::Matrix3x2F::Scale(f.content_zoom, f.content_zoom, D2D1::Point2F(400, 400)) *
                           D2D1::Matrix3x2F::Scale(side / 800.f, side / 800.f);
        canvas->BeginDraw();
        canvas->SetTransform(scale);
        const float captions = smooth(.72f, .98f, u);
        if (!n)
            text(studio::ui::drop_here(), empty.Get(), 400, 400, 485, captions);
        const auto& grid = f.grid;
        for (int i = f.first(n), end = f.last(n); i < end; ++i) {
            const auto& item = s.items[i];
            const auto& name = item.sample >= 0 && item.sample < 9 ? sample_name(item.sample) : item.name;
            auto v = pose(i, n, u, &f);
            const bool dragging = f.selected[i] && (f.drag_delta.x || f.drag_delta.y);
            if (dragging) {
                v.x += f.drag_delta.x * 800.f / (side * f.content_zoom);
                v.y += f.drag_delta.y * 800.f / (side * f.content_zoom);
                v.opacity *= .85f;
            }
            if (v.opacity <= 0)
                continue;
            const auto local = D2D1::Matrix3x2F::Rotation(v.angle * 57.29578f) *
                               D2D1::Matrix3x2F::Scale(v.scale, v.scale) *
                               D2D1::Matrix3x2F::Translation(v.x, v.y) * scale;
            canvas->SetTransform(local);
            const float size = hovered == i ? 1.06f : 1;
            if (f.selected[i] && captions > 0) {
                auto rect = D2D1::RectF(-83, -52, 83, 98);
                if (grid.columns) {
                    const float k = 82 / grid.icon, x = grid.width * .48f * k, y = grid.height * .48f * k,
                                dy = grid.lift() * k;
                    rect = D2D1::RectF(-x, dy - y, x, dy + y);
                }
                const auto box = D2D1::RoundedRect(rect, 8, 8);
                brush->SetColor(D2D1::ColorF(.31f, .68f, 1.f, .31f * captions));
                canvas->FillRoundedRectangle(box, brush.Get());
                brush->SetColor(D2D1::ColorF(.76f, .9f, 1.f, .82f * captions));
                canvas->DrawRoundedRectangle(box, brush.Get(), 1.5f);
            }
            if (item.sample >= 0 && item.sample < 9) {
                const float left = item.sample * 128.f;
                const auto from = D2D1::RectF(left, 0, left + 128, 96);
                const float art = grid.plan ? size * std::min(.85f, grid.width / grid.icon * .58f) : size;
                const auto to = D2D1::RectF(-64 * art, -48 * art, 64 * art, 48 * art);
                canvas->DrawBitmap(samples.Get(), to, v.opacity, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, from);
            } else if (auto* img = icon(item.path, f.notify)) {
                const auto bounds = D2D1::RectF(-41 * size, -41 * size, 41 * size, 41 * size);
                canvas->DrawBitmap(img, bounds, v.opacity * (f.cut[i] ? .5f : 1.f),
                                   D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
            } else
                text(L"?", title.Get(), 0, 0, 100, v.opacity);
            if (grid.columns) {
                const float label_scale = grid.font / 19.f;
                const float y = v.y + grid.icon * .5f + grid.font * .2f;
                canvas->SetTransform(D2D1::Matrix3x2F::Scale(label_scale, label_scale) *
                                     D2D1::Matrix3x2F::Translation(v.x, y) * scale);
                text(name, file_label.Get(), 0, 12, grid.width * .93f / label_scale, captions);
                continue;
            }
            constexpr float labels[]{213, 405, 603, 214, 405, 602, 214, 405, 602};
            const bool original = n == 9 && !dragging && f.centers.empty();
            const float baseline = (original ? (i < 3 ? 315.5f : i < 6 ? 470.5f : 631.f) : v.y + 65.f);
            const float shift = original ? labels[i] - v.x : 0;
            if (item.sample < 0)
                text(name, file_label.Get(), 0, 60, 164, captions);
            else
                text(name, label.Get(), shift, (baseline - v.y) / v.scale, 163, captions);
        }
        canvas->SetTransform(scale);
        if (f.overflow(n) && captions > 0 && grid.plan && grid.plan->track.size() > 1) {
            const auto& track = grid.plan->track;
            const int stops = f.overflow(n) + 1, ticks = std::min(7, stops);
            auto at = [&](float t) {
                const auto& v = track[static_cast<size_t>(std::lround((track.size() - 1) * t))];
                return D2D1::Point2F(v.x, v.y);
            };
            brush->SetColor(D2D1::ColorF(0x1b436b, .65f * captions));
            for (size_t j = 1; j < track.size(); ++j)
                canvas->DrawLine({track[j - 1].x, track[j - 1].y}, {track[j].x, track[j].y}, brush.Get(),
                                 2.f);
            brush->SetColor(D2D1::ColorF(0xe4f6ff, .87f * captions));
            for (int j = 0; j < ticks; ++j)
                canvas->FillEllipse(D2D1::Ellipse(at(static_cast<float>(j) / (ticks - 1)), 2.6f, 2.6f),
                                    brush.Get());
            const auto point = at(static_cast<float>(std::clamp(f.row, 0, stops - 1)) / (stops - 1));
            brush->SetColor(D2D1::ColorF(0x1689dd, .95f * captions));
            canvas->FillEllipse(D2D1::Ellipse(point, 5, 5), brush.Get());
            brush->SetColor(D2D1::ColorF(0xf1fbff, .98f * captions));
            canvas->FillEllipse(D2D1::Ellipse(point, 3.5f, 3.5f), brush.Get());
        }
        draw_title(s, f, true, captions);
        canvas->SetTransform(D2D1::Matrix3x2F::Identity());
        if (!IsRectEmpty(&f.marquee)) {
            const auto r =
                D2D1::RectF(static_cast<float>(f.marquee.left), static_cast<float>(f.marquee.top),
                            static_cast<float>(f.marquee.right), static_cast<float>(f.marquee.bottom));
            brush->SetColor(D2D1::ColorF(.23f, .58f, 1.f, .21f));
            canvas->FillRectangle(r, brush.Get());
            brush->SetColor(D2D1::ColorF(.6f, .85f, 1.f, .9f));
            canvas->DrawRectangle(r, brush.Get());
        }
        require(canvas->EndDraw());
    }
    // Each angular sector launches independent prominences. New seeds are
    // selected only while dark. Integer cycle counts close the 60-second loop.
    static void nova_waves(Params& values, float seconds) {
        for (unsigned i = 0; i < 8; ++i) {
            const unsigned cycles = 7 + (i * 3) % 5;
            const float clock = (seconds / 60.f) * cycles + .381966f * i + .13f;
            const unsigned cycle = static_cast<unsigned>(clock);
            const float age = clock - cycle;
            unsigned seed = (i + 1) * 73856093u ^ (cycle % cycles + 1) * 19349663u;
            auto random = [&] {
                seed = seed * 1664525u + 1013904223u;
                return float(seed >> 8) / 16777216.f;
            };
            const float life = age / (.56f + .29f * random());
            const float fade = smooth(.02f, .29f, life) * (1 - smooth(.58f, 1, life));
            const float rise = smooth(0, .66f, life);
            const float offset = .19f * (random() - .5f) + .08f * (rise - .5f);
            const float width = (.34f + .115f * random()) * (.78f + .22f * rise);
            const float height = (.17f + .14f * random()) * (.24f + .76f * rise);
            auto& loop = values.lights[i];
            loop.box = {offset, 1.f / width, 1.f / height, fade};
            loop.shade = {random(), random() > .5f ? 1.f : -1.f, .12f * (random() - .5f), rise};
        }
    }
    Params params(const Space& s, const Frame& f) {
        Params values{};
        const float u = f.progress, m = 800.f / side;
        values.state = {water::spread(u), u, (s.transparency - 65) / 65.f, s.blur / 18.f};
        constexpr float closed = *std::max_element(water::rest.begin(), water::rest.end());
        constexpr float open = *std::max_element(water::open.begin(), water::open.end());
        const auto outer = f.custom ? *std::max_element(f.contour.begin(), f.contour.end())
                                    : std::lerp(closed, open, values.state.x);
        values.geometry = {f.zoom, f.custom ? 1.f : 0.f, outer, 0};
        if (f.custom)
            values.contour = f.contour;
        values.pointer = {(f.hover.x * m - 400) / f.zoom, (f.hover.y * m - 400) / f.zoom,
                          s.ripple ? f.ripple : 1, m / f.zoom};
        constexpr Vec4 tints[] = {{0, 0, 0, 1},
                                  {.115f, .01f, .13f, 1},
                                  {.24f, .033f, -.05f, 1},
                                  {-.06f, .16f, .044f, 1},
                                  {.19f, -.01f, .075f, 1}};
        values.accent = tints[std::clamp(s.tint, 0, 4)];
        if (s.custom_rgb >= 0) {
            const auto rgb = s.custom_rgb;
            values.accent = {.55f * ((rgb >> 16) / 255.f - .26f), .55f * (((rgb >> 8) & 255) / 255.f - .37f),
                             .55f * ((rgb & 255) / 255.f - .55f), 1};
        }
        if (s.cosmic()) {
            values.geometry.w = f.nebula_time;
            values.state.w = s.ripple ? values.state.w : 0;
            if (u < .23f) {
                const auto grip = anchor_point(f);
                values.pointer = {grip.x + .5f, grip.y + .5f, s.position_locked ? 0.f : anchor_size(f),
                                  m / f.zoom};
            }
            if (s.style != SpaceStyle::Nebula) {
                if (s.style == SpaceStyle::Nova && values.state.w > 0 && u > .06f)
                    nova_waves(values, f.nebula_time);
                const float t = f.nebula_time * 1.04719755f;
                values.mapping = {0, 0, s.style == SpaceStyle::Eclipse && values.state.w > 0
                                           ? .24f * std::sin(t) + .04f * std::sin(2 * t) : 0.f,
                                  s.style == SpaceStyle::Eclipse ? 1.f : 0.f};
                return values;
            }
            auto field = [](NebulaPreset preset, const Shape& shape) {
                return preset == NebulaPreset::Classic ? (shape.stroke.empty() ? 0.f : 1.f)
                                                        : -float(static_cast<int>(preset));
            };
            values.mapping = {field(s.closed_nebula, s.closed_shape), field(s.open_nebula, s.open_shape),
                              s.closed_shape.custom() ? 1.f : 0.f, 0.f};
            return values;
        }
        values.mapping = {.22f, 0, .56f, 1};
        if (desktop) {
            MONITORINFO info{};
            info.cbSize = sizeof(info);
            if (GetMonitorInfoW(MonitorFromRect(&f.backdrop, MONITOR_DEFAULTTONEAREST), &info)) {
                const RECT r = info.rcMonitor;
                const float w = static_cast<float>(r.right - r.left),
                            h = static_cast<float>(r.bottom - r.top);
                const float sh = std::max(h, w / aspect), sw = sh * aspect;
                values.mapping = {(f.backdrop.left - r.left + (sw - w) * .5f) / sw,
                                  (f.backdrop.top - r.top + (sh - h) * .5f) / sh, side / sw, side / sh};
            }
        }
        static const auto rotations = [] {
            std::array<Vec4, 9> result{};
            for (size_t i = 0; i < result.size(); ++i) {
                const auto angle = water::pigments[i].angle;
                result[i] = {std::sin(angle), std::cos(angle), 0, 0};
            }
            return result;
        }();
        const int n = static_cast<int>(s.items.size());
        for (int i = 0; i < 9; ++i) {
            const auto& a = water::pigments[i];
            const auto v = pose(i, std::max(n, 9), u);
            const float k = .7f + .3f * values.state.w;
            const float power = (i < n ? 1.f : .0f) * (1 - v.opacity);
            values.lights[i] = {{v.x - 400, v.y - 400, a.w * k, a.h * k},
                                {a.r * power, a.g * power, a.b * power, 0}, rotations[i]};
        }
        return values;
    }
    void pass(const Params& data, ID3D11PixelShader* shader, ID3D11RenderTargetView* output,
              UINT width, UINT height, ID3D11ShaderResourceView** textures, UINT count) {
        D3D11_MAPPED_SUBRESOURCE mapped{};
        require(context->Map(constants.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped));
        std::memcpy(mapped.pData, &data, sizeof(data));
        context->Unmap(constants.Get(), 0);
        const D3D11_VIEWPORT viewport{0, 0, float(width), float(height), 0, 1};
        context->RSSetViewports(1, &viewport);
        context->OMSetRenderTargets(1, &output, nullptr);
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        context->VSSetShader(vertex.Get(), nullptr, 0);
        context->PSSetShader(shader, nullptr, 0);
        context->PSSetSamplers(0, 1, sampler.GetAddressOf());
        context->PSSetConstantBuffers(0, 1, constants.GetAddressOf());
        context->PSSetShaderResources(0, count, textures);
        context->Draw(3, 0);
        context->OMSetRenderTargets(0, nullptr, nullptr);
    }
    void paint(const Space& s, const Frame& f) {
        resize(f.side);
        const bool mist = s.style == SpaceStyle::Nebula;
        const bool star = s.cosmic() && !mist;
        if (mist)
            prepare_nebula((f.progress < 1 && s.closed_nebula == NebulaPreset::Classic) ||
                           (f.progress > 0 && s.open_nebula == NebulaPreset::Classic));
        else if (!star)
            background(f.backdrop.right > f.backdrop.left);
        auto* material = star ? solar_map(s.style) : mist ? cloud.Get() : scene.Get();
        ID3D11ShaderResourceView* textures[] = {lut.Get(), material, mist ? core.Get() : nullptr,
                                               mist && f.progress < 1 ? nebula_map(s.closed_nebula, s.closed_shape) : nullptr,
                                               mist && f.progress > 0 ? nebula_map(s.open_nebula, s.open_shape) : nullptr,
                                               mist ? emission.Get() : nullptr};
        pass(params(s, f), star ? solar.Get() : mist ? nebula.Get() : pixel.Get(), view.Get(),
             side, side, textures, ARRAYSIZE(textures));
        content(s, f);
    }
    void present(HWND window, const Space& s, const Frame& f, POINT origin) {
        if (!compositor) {
            ComPtr<IDXGIDevice> dxgi;
            require(device.As(&dxgi));
            require(DCompositionCreateDevice(dxgi.Get(), IID_PPV_ARGS(&compositor)));
        }
        auto& layer = layers[window];
        if (!layer.tree) {
            require(compositor->CreateTargetForHwnd(window, TRUE, &layer.tree));
            require(compositor->CreateVisual(&layer.visual));
            require(layer.tree->SetRoot(layer.visual.Get()));
        }
        paint(s, f);
        const auto& rays = water::directions();
        RECT bounds{0, 0, side, side};
        if (f.progress == 0) {
            bounds = {side, side, 0, 0};
            for (int i = 0; i < 128; ++i) {
                const float r = studio::radius(f, i) * f.zoom * side / 800.f;
                const float x = side * .5f + rays[i].x * r;
                const float y = side * .5f + rays[i].y * r;
                bounds.left = std::min(bounds.left, static_cast<LONG>(std::floor(x)) - 3);
                bounds.top = std::min(bounds.top, static_cast<LONG>(std::floor(y)) - 3);
                bounds.right = std::max(bounds.right, static_cast<LONG>(std::ceil(x)) + 3);
                bounds.bottom = std::max(bounds.bottom, static_cast<LONG>(std::ceil(y)) + 3);
            }
            bounds.left = std::max(0L, bounds.left);
            bounds.top = std::max(0L, bounds.top);
            bounds.right = std::min(static_cast<LONG>(side), bounds.right);
            bounds.bottom = std::min(static_cast<LONG>(side), bounds.bottom);
            UnionRect(&bounds, &bounds, &caption_bounds);
        }
        const int width = bounds.right - bounds.left, height = bounds.bottom - bounds.top;
        if (layer.width != width || layer.height != height) {
            layer.pixels.Reset();
            require(compositor->CreateSurface(width, height, DXGI_FORMAT_B8G8R8A8_UNORM,
                                              DXGI_ALPHA_MODE_PREMULTIPLIED, &layer.pixels));
            require(layer.visual->SetContent(layer.pixels.Get()));
            layer.width = width;
            layer.height = height;
            layer.spread = -1.f;
        }
        const LONG left = origin.x + bounds.left, top = origin.y + bounds.top;
        if (layer.left != left || layer.top != top) {
            require(layer.visual->SetOffsetX(static_cast<float>(left)));
            require(layer.visual->SetOffsetY(static_cast<float>(top)));
            layer.left = left;
            layer.top = top;
            layer.spread = -1.f;
        }
        POINT offset{};
        ComPtr<IDXGISurface> surface_update;
        require(layer.pixels->BeginDraw(nullptr, IID_PPV_ARGS(&surface_update), &offset));
        ComPtr<ID3D11Texture2D> destination;
        const HRESULT result = surface_update.As(&destination);
        if (SUCCEEDED(result)) {
            const D3D11_BOX source{static_cast<UINT>(bounds.left),  static_cast<UINT>(bounds.top),    0,
                                   static_cast<UINT>(bounds.right), static_cast<UINT>(bounds.bottom), 1};
            context->CopySubresourceRegion(destination.Get(), 0, offset.x, offset.y, 0, target.Get(), 0,
                                           width == side && height == side ? nullptr : &source);
        }
        destination.Reset();
        surface_update.Reset();
        require(layer.pixels->EndDraw());
        require(result);
        require(compositor->Commit());

        // Transparent corners must pass input through to Explorer, even across processes.
        const float spread = water::spread(f.progress);
        if (layer.spread == spread && EqualRect(&layer.caption, &caption_bounds))
            return;
        POINT outline[128]{};
        for (int i = 0; i < 128; ++i) {
            const float radius = f.custom ? f.contour[i] : std::lerp(water::rest[i], water::open[i], spread);
            const float r = radius * f.zoom * side / 800.f + 1;
            outline[i] = {origin.x + std::lround(side * .5f + rays[i].x * r),
                          origin.y + std::lround(side * .5f + rays[i].y * r)};
        }
        HRGN region = CreatePolygonRgn(outline, 128, WINDING);
        if (region && !IsRectEmpty(&caption_bounds)) {
            RECT caption = caption_bounds;
            OffsetRect(&caption, origin.x, origin.y);
            const auto text_region = CreateRectRgnIndirect(&caption);
            const bool ok = text_region && CombineRgn(region, region, text_region, RGN_OR) != ERROR;
            if (text_region)
                DeleteObject(text_region);
            if (!ok) {
                DeleteObject(region);
                throw E_FAIL;
            }
        }
        // DirectComposition already owns the pixels. Only update the native hit region.
        if (!region || !SetWindowRgn(window, region, FALSE)) {
            if (region)
                DeleteObject(region);
            throw E_FAIL;
        }
        layer.spread = spread;
        layer.caption = caption_bounds;
    }
    struct DeleteBitmap {
        void operator()(HBITMAP bitmap) const { DeleteObject(bitmap); }
    };
    std::unique_ptr<std::remove_pointer_t<HBITMAP>, DeleteBitmap> scratch;
    void* bits = nullptr;
    int scratch_side = 0;
    HBITMAP draw(const Space& s, const Frame& f) {
        paint(s, f);
        if (!stage) {
            D3D11_TEXTURE2D_DESC cfg{};
            target->GetDesc(&cfg);
            cfg.Usage = D3D11_USAGE_STAGING;
            cfg.BindFlags = 0;
            cfg.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            require(device->CreateTexture2D(&cfg, nullptr, &stage));
        }
        if (!scratch || scratch_side != side) {
            BITMAPINFO b{};
            b.bmiHeader = {sizeof(BITMAPINFOHEADER), side, -side, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
            scratch.reset(CreateDIBSection(nullptr, &b, DIB_RGB_COLORS, &bits, nullptr, 0));
            if (!scratch)
                return nullptr;
            scratch_side = side;
        }
        D3D11_MAPPED_SUBRESOURCE mapped{};
        context->CopyResource(stage.Get(), target.Get());
        require(context->Map(stage.Get(), 0, D3D11_MAP_READ, 0, &mapped));
        const UINT stride = side * 4;
        if (mapped.RowPitch == stride)
            std::memcpy(bits, mapped.pData, size_t(stride) * side);
        else
            for (int y = 0; y < side; ++y)
                std::memcpy(static_cast<BYTE*>(bits) + y * stride,
                            static_cast<BYTE*>(mapped.pData) + y * mapped.RowPitch, stride);
        context->Unmap(stage.Get(), 0);
        return scratch.get();
    }
};

Renderer::Renderer() = default;
Renderer::~Renderer() = default;
bool Renderer::software() const { return p && p->software; }
Renderer::CacheStats Renderer::cache_stats() const {
    if (!p)
        return {};
    size_t pixels = 0;
    for (const auto& layer : p->layers)
        pixels += static_cast<size_t>(layer.second.width) * layer.second.height;
    return {p->icons.size(), p->shell.size(),      p->layers.size(), p->icon_hits,
            p->icon_misses,  p->icons.evictions(), pixels,           p->text_layouts};
}
void Renderer::detach(HWND window) {
    if (p) {
        p->visibility(window, {});
        p->layers.erase(window);
        if (p->layers.empty()) {
            p->labels_cache.clear();
            p->canvas->SetTarget(nullptr);
            p->surface.Reset();
            p->view.Reset();
            p->target.Reset();
            p->stage.Reset();
            p->scratch.reset();
            p->side = 0;
        }
    }
}
bool Renderer::present(HWND window, const Space& space, const Frame& frame, POINT origin) {
    if (!window || frame.side <= 0 || frame.side > 8192)
        return false;
    try {
        if (!p)
            p = std::make_unique<Impl>();
        p->present(window, space, frame, origin);
        return true;
    } catch (HRESULT hr) {
        std::fwprintf(stderr, L"DirectComposition failed (0x%08lX)\n", static_cast<unsigned long>(hr));
        detach(window);
        return false;
    }
}
void Renderer::reset_background() {
    if (p) {
        p->scene.Reset();
        p->icons.clear();
        p->visible_icons.clear();
        p->shell.clear();
    }
}
HBITMAP Renderer::draw(const Space& s, const Frame& f) {
    return draw_transient(s, f) ? p->scratch.release() : nullptr;
}
HBITMAP Renderer::draw_transient(const Space& s, const Frame& f) {
    if (f.side <= 0 || f.side > 8192)
        return nullptr;
    for (int attempt = 0; attempt < 2; ++attempt) {
        try {
            if (!p)
                p = std::make_unique<Impl>();
            return p->draw(s, f);
        } catch (HRESULT hr) {
            wchar_t message[96]{};
            swprintf_s(message, L"Widget Studio graphics HRESULT 0x%08lX\n", static_cast<unsigned long>(hr));
            OutputDebugStringW(message);
            std::fwprintf(stderr, L"%ls", message);
            p.reset();
        }
    }
    return nullptr;
}
} // namespace studio
