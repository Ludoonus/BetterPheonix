// SPDX-License-Identifier: Apache-2.0
// GPU readback on a test-owned D3D11 device. No Discord process required.
#define NOMINMAX
#include <windows.h>
#include <wrl/client.h>
#include <filesystem>
#include <fstream>
#include <cstdio>
#include "../src/config.hpp"
#include "../src/plugin_surface.hpp"

namespace fs = std::filesystem;
namespace surface = phoenix_plugin_surface;
using Microsoft::WRL::ComPtr;
#define CHECK(expr) do { if (!(expr)) { std::printf("FAIL line %d: %s\n", __LINE__, #expr); return 1; } } while (false)

static void writeChannel(const fs::path& stem, int x, int y, unsigned seq, unsigned char red) {
    const unsigned char pixel[] = { 0x29, 0x41, red, 0xff };
    std::ofstream data(stem.wstring() + L".bgra", std::ios::binary);
    for (int n = 0; n < 12; ++n) data.write(reinterpret_cast<const char*>(pixel), 4);
    data.close();
    std::ofstream(stem.wstring() + L".json") << "{\"w\":4,\"h\":3,\"x\":" << x
        << ",\"y\":" << y << ",\"seq\":" << seq << "}";
}

int wmain(int argc, wchar_t** argv) {
    CHECK(argc == 3);
    const fs::path root(argv[1]);
    CHECK(fs::is_empty(root));
    const bool hardware = std::wstring(argv[2]) == L"hardware";
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> ctx;
    const auto hr = D3D11CreateDevice(nullptr, hardware ? D3D_DRIVER_TYPE_HARDWARE : D3D_DRIVER_TYPE_WARP,
        nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &ctx);
    if (hardware && FAILED(hr)) { std::printf("UNTESTED no hardware device: 0x%08lx\n", hr); return 77; }
    CHECK(SUCCEEDED(hr));
    D3D11_TEXTURE2D_DESC td{};
    td.Width = 32; td.Height = 24;
    td.MipLevels = td.ArraySize = td.SampleDesc.Count = 1;
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    td.BindFlags = D3D11_BIND_RENDER_TARGET;
    ComPtr<ID3D11Texture2D> target, sentinel, staging;
    CHECK(SUCCEEDED(device->CreateTexture2D(&td, nullptr, &target)));
    CHECK(SUCCEEDED(device->CreateTexture2D(&td, nullptr, &sentinel)));
    td.BindFlags = 0;
    td.Usage = D3D11_USAGE_STAGING;
    td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    CHECK(SUCCEEDED(device->CreateTexture2D(&td, nullptr, &staging)));
    ComPtr<ID3D11RenderTargetView> dst, original;
    CHECK(SUCCEEDED(device->CreateRenderTargetView(target.Get(), nullptr, &dst)));
    CHECK(SUCCEEDED(device->CreateRenderTargetView(sentinel.Get(), nullptr, &original)));
    const float clear[4]{};
    ctx->ClearRenderTargetView(dst.Get(), clear);
    ctx->OMSetRenderTargets(1, original.GetAddressOf(), nullptr);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_LINELIST);
    const D3D11_VIEWPORT before{1, 2, 17, 13, 0, 1};
    ctx->RSSetViewports(1, &before);
    surface::Init();
    const auto a = root / "plugin-surface-a", b = root / "plugin-surface-b";
    writeChannel(a, 100, 50, 1, 195);
    writeChannel(b, 108, 50, 1, 77);
    CHECK(surface::LoadFromFile(root.wstring()) && surface::Count() == 2);
    // The atlas includes just the last three columns and two rows of A.
    const phoenix_wallpaper::SurfaceUpdate update{800, 600, {101, 51, 114, 56}, {5, 7}};
    auto draw = [&]() { return surface::RenderToTexture(device.Get(), ctx.Get(), target.Get(), &update); };
    CHECK(draw());
    const auto first = surface::detail::g_surfaces.front().tex;
    for (int n = 0; n < 100; ++n) CHECK(draw());
    ComPtr<ID3D11RenderTargetView> restored;
    ctx->OMGetRenderTargets(1, &restored, nullptr);
    CHECK(restored.Get() == original.Get());
    UINT count = 1;
    D3D11_VIEWPORT after{};
    ctx->RSGetViewports(&count, &after);
    CHECK(count == 1 && std::memcmp(&before, &after, sizeof before) == 0);
    D3D11_PRIMITIVE_TOPOLOGY topology{};
    ctx->IAGetPrimitiveTopology(&topology);
    CHECK(topology == D3D11_PRIMITIVE_TOPOLOGY_LINELIST);
    auto checkPixels = [&](int red) {
        ctx->CopyResource(staging.Get(), target.Get());
        D3D11_MAPPED_SUBRESOURCE data{};
        if (FAILED(ctx->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &data))) return false;
        bool ok = true;
        for (UINT y = 0; y < td.Height; ++y) for (UINT x = 0; x < td.Width; ++x) {
            const auto p = static_cast<const unsigned char*>(data.pData) + y * data.RowPitch + x * 4;
            const int expected = y >= 7 && y < 9 ? (x >= 5 && x < 8 ? red : x >= 12 && x < 16 ? 77 : 0) : 0;
            if (p[0] != expected || p[1] != (expected ? 65 : 0) || p[2] != (expected ? 41 : 0) ||
                p[3] != (expected ? 255 : 0)) ok = false;
        }
        ctx->Unmap(staging.Get(), 0);
        return ok;
    };
    CHECK(checkPixels(195));
    writeChannel(a, 100, 50, 2, 51);
    CHECK(surface::LoadFromFile(root.wstring()) && draw() && checkPixels(51));
    CHECK(surface::detail::g_surfaces.front().tex == first);
    for (const auto& stem : {a,b}) {
        fs::remove(stem.wstring() + L".json");
        fs::remove(stem.wstring() + L".bgra");
        surface::LoadFromFile(root.wstring());
    }
    CHECK(surface::Count() == 0 && !draw() && !surface::detail::g_pipelineReady);
    std::printf("PASS plugin surfaces: two channels, clipped atlas, pixel readback, reuse, state restore, teardown\n");
    return 0;
}
