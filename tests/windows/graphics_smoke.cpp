#include <windows.h>
#include <d2d1_1.h>
#include <d3d11.h>
#include <dcomp.h>
#include <dwrite.h>
#include <wrl/client.h>

#include <cstdio>
#include <cstdlib>

#include "coverage_ps.h"

using Microsoft::WRL::ComPtr;

namespace {

void check(HRESULT result, const char* step) {
    if (FAILED(result)) {
        std::fprintf(stderr, "%s: HRESULT 0x%08lX\n", step, static_cast<unsigned long>(result));
        throw result;
    }
}

void probe_graphics() {
    // Use software Direct3D for this test only. No desktop, HWND or capture required.
    ComPtr<ID3D11Device> d3d;
    constexpr D3D_FEATURE_LEVEL feature = D3D_FEATURE_LEVEL_11_0;
    check(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr,
                            D3D11_CREATE_DEVICE_BGRA_SUPPORT, &feature, 1, D3D11_SDK_VERSION,
                            d3d.GetAddressOf(), nullptr, nullptr), "D3D11CreateDevice");

    ComPtr<ID3D11PixelShader> shader;
    check(d3d->CreatePixelShader(kCoveragePS, sizeof(kCoveragePS), nullptr, shader.GetAddressOf()),
          "CreatePixelShader");

    ComPtr<IDXGIDevice> dxgi;
    check(d3d.As(&dxgi), "IDXGIDevice");
    ComPtr<ID2D1Factory1> factory;
    check(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, factory.GetAddressOf()),
          "D2D1CreateFactory");
    ComPtr<ID2D1Device> drawing;
    check(factory->CreateDevice(dxgi.Get(), drawing.GetAddressOf()), "ID2D1Factory1::CreateDevice");

    ComPtr<IDWriteFactory> text;
    check(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                              reinterpret_cast<IUnknown**>(text.GetAddressOf())), "DWriteCreateFactory");

    ComPtr<IDCompositionDevice> compositor;
    check(DCompositionCreateDevice(dxgi.Get(), IID_PPV_ARGS(compositor.GetAddressOf())),
          "DCompositionCreateDevice");
}

} // namespace

int main() {
    try {
        probe_graphics();
    } catch (HRESULT) {
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
