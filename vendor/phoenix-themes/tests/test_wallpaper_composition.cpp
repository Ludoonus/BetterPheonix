// SPDX-License-Identifier: Apache-2.0
// Use only test-owned Windows composition objects and D3D11 devices.
#define NOMINMAX
#include <windows.h>
#include <dcomp.h>
#include <d3d11.h>
#include <wrl/client.h>
#include <filesystem>
#include <fstream>
#include <cstdio>
#include "../src/lease.hpp"
#include "../src/wallpaper_d3d.hpp"

using Microsoft::WRL::ComPtr;
namespace fs = std::filesystem;
namespace wp = phoenix_wallpaper;
#define CHECK(expr) do { if (!(expr)) { std::printf("FAIL line %d: %s\n", __LINE__, #expr); return 1; } } while (false)
#define HR(expr) do { HRESULT status = (expr); if (FAILED(status)) { std::printf("FAIL line %d: 0x%08lx %s\n", __LINE__, status, #expr); return 1; } } while (false)

static bool fixture(const fs::path& file) {
    BITMAPFILEHEADER bmp{};
    BITMAPINFOHEADER info{};
    info.biSize = sizeof(info);
    info.biWidth = 64;
    info.biHeight = 32;
    info.biPlanes = 1;
    info.biBitCount = 24;
    info.biSizeImage = 64 * 32 * 3;
    bmp.bfType = 0x4d42;
    bmp.bfOffBits = sizeof(bmp) + sizeof(info);
    bmp.bfSize = bmp.bfOffBits + info.biSizeImage;
    std::ofstream out(file, std::ios::binary);
    out.write(reinterpret_cast<const char*>(&bmp), sizeof(bmp));
    out.write(reinterpret_cast<const char*>(&info), sizeof(info));
    for (int n = 0; n < 64 * 32; ++n)
        out.write(n % 64 < 32 ? "\x78\x49\x68" : "\x69\x78\x4d", 3);
    out.close();
    return out.good();
}

struct Canvas {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> ctx;
    ComPtr<IDCompositionDevice> composition;
    ComPtr<IDCompositionVirtualSurface> surface;
    phoenix_lease::Extent extent;
    unsigned samples = 0;
    phoenix_theme::Theme theme;
    uint32_t solid = 0;

    int resize(UINT width, UINT height) {
        const auto result = surface->Resize(width, height);
        extent.resized(result, width, height);
        HR(result);
        return 0;
    }

    int paint(const RECT* damage, bool suspend) {
        RECT area{};
        CHECK(extent.resolve(damage, area));
        ComPtr<ID3D11Texture2D> texture;
        POINT offset{};
        HR(surface->BeginDraw(damage, IID_PPV_ARGS(&texture), &offset));
        if (suspend) {
            HR(surface->SuspendDraw());
            HR(surface->ResumeDraw());
        }
        ComPtr<ID3D11RenderTargetView> target;
        HR(device->CreateRenderTargetView(texture.Get(), nullptr, &target));
        const wp::SurfaceUpdate update{extent.width, extent.height, area, offset};
        wp::RenderResult result{};
        uint64_t image = 0;
        if (!wp::RenderWallpaperToRtv(ctx.Get(), target.Get(), theme, 1.0f, nullptr, 0, &image, &result, &update)) {
            std::printf("Wallpaper error %d 0x%08lx\n", result.errorCode, result.errorHr);
            return 1;
        }
        CHECK(image == wp::GetResourceState().generation);
        // Reproduce a later draw replacing a chat panel, including RGB left
        // behind in transparent pixels. Keep the first 13 rows fully opaque.
        if (damage && area.left > 1000) {
            ComPtr<ID3D11DeviceContext1> context;
            HR(ctx.As(&context));
            const D3D11_RECT rows[] = {
                {offset.x, offset.y, offset.x + 55, offset.y + 13},
                {offset.x, offset.y + 13, offset.x + 55, offset.y + 26},
                {offset.x, offset.y + 26, offset.x + 55, offset.y + 39}
            };
            for (int i = 0; i < 3; ++i) {
                const float panel[] = {1, 0, 1, 1.0f - i * 0.5f};
                context->ClearView(target.Get(), panel, &rows[i], 1);
            }
            CHECK(wp::RenderWallpaperToRtv(ctx.Get(), target.Get(), theme, 1.0f, nullptr, 0,
                &image, &result, &update, wp::Placement::BehindPanels));
        }
        // Read only the dirty area, and only while BeginDraw owns this texture.
        D3D11_TEXTURE2D_DESC td{};
        texture->GetDesc(&td);
        td.Width = static_cast<UINT>(area.right - area.left);
        td.Height = static_cast<UINT>(area.bottom - area.top);
        td.BindFlags = td.MiscFlags = 0;
        td.Usage = D3D11_USAGE_STAGING;
        td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        ComPtr<ID3D11Texture2D> staging;
        HR(device->CreateTexture2D(&td, nullptr, &staging));
        D3D11_BOX box{static_cast<UINT>(offset.x), static_cast<UINT>(offset.y), 0,
            static_cast<UINT>(offset.x) + td.Width, static_cast<UINT>(offset.y) + td.Height, 1};
        ctx->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, texture.Get(), 0, &box);
        D3D11_MAPPED_SUBRESOURCE data{};
        HR(ctx->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &data));
        unsigned wrong = 0;
        for (UINT y = 0; y < td.Height; y += 13) {
            const auto row = reinterpret_cast<const uint32_t*>(static_cast<const BYTE*>(data.pData) + size_t(y) * data.RowPitch);
            for (UINT x = 0; x < td.Width; x += 11) {
                const UINT logicalX = area.left + x;
                // Exclude bilinear interpolation along the central seam.
                if (!solid && logicalX * 10 > extent.width * 4 && logicalX * 10 < extent.width * 6) continue;
                uint32_t expected = logicalX < extent.width / 2 ? 0xff684978 : 0xff4d7869;
                if (solid) expected = solid;
                if (damage && area.left > 1000 && x < 55) {
                    if (y == 0) expected = 0xffff00ff;
                    if (y == 13) expected = 0xffa63cb4;
                }
                if (row[x] != expected && ++wrong == 1)
                    std::printf("Pixel at %u,%u was %08x expected %08x\n", logicalX, area.top + y, row[x], expected);
                ++samples;
            }
        }
        ctx->Unmap(staging.Get(), 0);
        target.Reset();
        texture.Reset();
        HR(surface->EndDraw());
        HR(composition->Commit());
        HR(composition->WaitForCommitCompletion());
        CHECK(wrong == 0);
        return 0;
    }
};

int wmain(int argc, wchar_t** argv) {
    CHECK(argc == 3 && fs::is_empty(argv[1]));
    HR(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
    const bool hardware = std::wstring(argv[2]) == L"hardware";
    Canvas canvas;
    const HRESULT hr = D3D11CreateDevice(nullptr, hardware ? D3D_DRIVER_TYPE_HARDWARE : D3D_DRIVER_TYPE_WARP,
        nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION, &canvas.device, nullptr, &canvas.ctx);
    if (hardware && FAILED(hr)) { std::printf("UNTESTED no hardware device: 0x%08lx\n", hr); return 77; }
    HR(hr);
    ComPtr<IDXGIDevice> dxgi;
    HR(canvas.device.As(&dxgi));
    HR(DCompositionCreateDevice(dxgi.Get(), IID_PPV_ARGS(&canvas.composition)));
    HR(canvas.composition->CreateVirtualSurface(1, 1, DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_ALPHA_MODE_PREMULTIPLIED, &canvas.surface));
    const auto file = fs::path(argv[1]) / "two-color.bmp";
    CHECK(fixture(file));
    CHECK(wp::LoadWallpaperFromFile(file.wstring()));
    CHECK(fs::remove(file));
    const RECT sidebar{55, 998, 71, 1013}, chat{1188, 56, 1748, 951};
    RECT rect{};
    CHECK(!canvas.extent.resolve(&chat, rect));
    canvas.extent.resized(S_OK, 1, 1);
    CHECK(!canvas.extent.resolve(&sidebar, rect));
    CHECK(canvas.resize(1864, 1031) == 0);
    canvas.extent.resized(E_FAIL, 1, 1);
    CHECK(canvas.extent.width == 1864 && canvas.extent.height == 1031);
    CHECK(canvas.paint(nullptr, true) == 0);
    CHECK(canvas.paint(&sidebar, false) == 0);
    CHECK(canvas.paint(&chat, false) == 0);
    CHECK(canvas.resize(1280, 720) == 0);
    CHECK(!canvas.extent.resolve(&chat, rect));
    CHECK(canvas.paint(nullptr, false) == 0);
    CHECK(canvas.samples > 15000);
    // 2:1 asset in a 1280x720 window. Fit leaves 40px at either edge.
    const RECT stripe{50, 0, 880, 35}, interior{50, 51, 480, 130}, middle{180, 100, 990, 560};
    canvas.theme.framing.fit = true;
    canvas.solid = 0xff14171f;
    CHECK(canvas.paint(&stripe, false) == 0);
    canvas.solid = 0xff684978;
    CHECK(canvas.paint(&interior, false) == 0);
    canvas.theme.framing.y = 0;
    const RECT topLeft{50, 0, 450, 35};
    CHECK(canvas.paint(&topLeft, false) == 0);
    canvas.theme.framing = {false, 3, 0, 0.5};
    CHECK(canvas.paint(&middle, false) == 0);
    canvas.theme.framing.x = 1;
    canvas.solid = 0xff4d7869;
    CHECK(canvas.paint(&middle, false) == 0);
    CHECK(wp::LoadWallpaperFromFile(L""));
    std::printf("PASS wallpaper composition: %u samples, full window, sidebar, chat, suspend/resume, resize, fit, zoom, alignment and commit\n", canvas.samples);
    return 0;
}
