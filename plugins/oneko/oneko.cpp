// SPDX-License-Identifier: Apache-2.0
//
// Oneko plugin - native Win32 adapter around the pinned original engine.
//
// The state machine, sprite sets, timings and state transitions live in
// oneko_engine.hpp, transcribed 1:1 from
//   https://github.com/adryd325/oneko.js/blob/c4ee66353b11a44e4a5b7e914a81f8d33111555e/oneko.js
// (MIT, adryd325). This file only adapts that engine to a layered overlay
// window inside the connected Phoenix client window:
//   - the pointer is sampled from the client window each tick; while the
//     pointer is outside the client the stored coordinates freeze, mirroring
//     the original's missing mousemove events outside the viewport;
//   - the sprite sheet is the pinned assets/oneko.gif (256x128, 32px cells),
//     decoded with GDI+ and blitted 1:1 (pixelated, no scaling);
//   - the animation tick is the original ~100ms gate (WM_TIMER at 100ms);
//   - reduced motion is honored: when Windows animations are disabled the
//     plugin does not start its timer (the documented improvement over the
//     Vencord wrapper's forced animation);
//   - the overlay hides while the client is minimized or gone.
// Passive only: the overlay never forwards input.
#include "../../native/plugins/plugin_api.hpp"
#include "oneko_engine.hpp"
#include <wincodec.h>
#include <windowsx.h>
#include <vector>

#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")

namespace {

const wchar_t* kClassName = L"BetterPhoenix.Oneko.Cat";
const int kSprite = 32;           // original sprite cell size in px
const UINT kTick = 100;           // original ~100ms animation gate
HWND g_window = nullptr;
const BPHHost* g_host = nullptr;
oneko::Engine g_engine;
HDC g_sheetDc = nullptr;          // decoded assets/oneko.gif as a DIB-backed DC
HBITMAP g_sheetBmp = nullptr;

// Math.floor(Math.random() * n)
int randomDraw(int maxExclusive) {
    static unsigned long state = 0;
    if (!state) state = GetTickCount() | 1;
    state = state * 1103515245UL + 12345UL;
    const int modulus = maxExclusive > 0 ? maxExclusive : 1;
    return static_cast<int>((state >> 16) % static_cast<unsigned long>(modulus));
}

bool loadSheet() {
    wchar_t modulePath[32768]{};
    GetModuleFileNameW(nullptr, modulePath, static_cast<DWORD>(std::size(modulePath)));
    wchar_t* slash = wcsrchr(modulePath, L'\\');
    if (!slash) return false;
    *slash = 0;
    const std::wstring gif = std::wstring(modulePath) + L"\\assets\\oneko.gif";
    IWICImagingFactory* factory = nullptr;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&factory))) || !factory) return false;
    IWICBitmapDecoder* decoder = nullptr;
    const HRESULT created = factory->CreateDecoderFromFilename(gif.c_str(), nullptr, GENERIC_READ,
                                                               WICDecodeMetadataCacheOnDemand, &decoder);
    factory->Release();
    if (FAILED(created) || !decoder) return false;
    IWICBitmapFrameDecode* bitmap = nullptr;
    const HRESULT framed = decoder->GetFrame(0, &bitmap);
    decoder->Release();
    if (FAILED(framed) || !bitmap) return false;
    // Copy the 256x128 sheet into a DIB-backed DC for 1:1 blits.
    std::vector<BYTE> pixels(256 * 128 * 4);
    if (FAILED(bitmap->CopyPixels(nullptr, 256 * 4, static_cast<UINT>(pixels.size()), pixels.data()))) {
        bitmap->Release();
        return false;
    }
    bitmap->Release();
    HDC screen = GetDC(nullptr);
    g_sheetBmp = CreateBitmap(256, 128, 1, 32, nullptr);
    BITMAPV4HEADER header{};
    header.bV4Size = sizeof(header);
    header.bV4Width = 256;
    header.bV4Height = 128;
    header.bV4Planes = 1;
    header.bV4BitCount = 32;
    header.bV4V4Compression = BI_BITFIELDS;
    header.bV4RedMask = 0x00FF0000;
    header.bV4GreenMask = 0x0000FF00;
    header.bV4BlueMask = 0x000000FF;
    header.bV4AlphaMask = 0xFF000000;
    g_sheetDc = CreateCompatibleDC(screen);
    HBITMAP old = static_cast<HBITMAP>(SelectObject(g_sheetDc, g_sheetBmp));
    SetDIBitsToDevice(g_sheetDc, 0, 0, 256, 128, 0, 0, 0, 128, pixels.data(),
                      reinterpret_cast<const BITMAPINFO*>(&header), DIB_RGB_COLORS);
    DeleteObject(old);
    ReleaseDC(nullptr, screen);
    return true;
}

// Mirrors setSprite(name, frame): pick the cell, then blit its 32x32 region
// from the sheet into the overlay. CSS background-position (x*32, y*32)
// means the visible cell sits at (-x*32, -y*32) in the sheet.
void setSprite(oneko::FrameKind kind, oneko::Direction direction, oneko::IdleAnim scratch, int index) {
    if (!g_sheetDc || !g_window) return;
    oneko::SpriteCell cell{-3, -3};  // idle
    if (kind == oneko::FrameKind::Walk) {
        const oneko::SpriteCell* set = oneko::spriteSet(direction);
        cell = set[index % oneko::spriteSetLength(direction)];
    } else if (kind == oneko::FrameKind::Alert) {
        cell = {-7, -3};
    } else if (kind == oneko::FrameKind::Tired) {
        cell = {-3, -2};
    } else if (kind == oneko::FrameKind::Sleeping) {
        static const oneko::SpriteCell sleeping[] = {{-2, 0}, {-2, -1}};
        cell = sleeping[index % 2];
    } else if (kind == oneko::FrameKind::Scratch) {
        switch (scratch) {
        case oneko::IdleAnim::ScratchSelf: {
            static const oneko::SpriteCell s[] = {{-5, 0}, {-6, 0}, {-7, 0}};
            cell = s[index % 3];
            break;
        }
        case oneko::IdleAnim::ScratchWallN: {
            static const oneko::SpriteCell s[] = {{0, 0}, {0, -1}};
            cell = s[index % 2];
            break;
        }
        case oneko::IdleAnim::ScratchWallS: {
            static const oneko::SpriteCell s[] = {{-7, -1}, {-6, -2}};
            cell = s[index % 2];
            break;
        }
        case oneko::IdleAnim::ScratchWallE: {
            static const oneko::SpriteCell s[] = {{-2, -2}, {-2, -3}};
            cell = s[index % 2];
            break;
        }
        case oneko::IdleAnim::ScratchWallW: {
            static const oneko::SpriteCell s[] = {{-4, 0}, {-4, -1}};
            cell = s[index % 2];
            break;
        }
        default:
            return;
        }
    }
    HDC sheetHdc = g_sheetDc;
    if (!sheetHdc) return;
    HDC overlayDc = GetDC(g_window);
    BitBlt(overlayDc, 0, 0, kSprite, kSprite, sheetHdc, -cell.x * kSprite, -cell.y * kSprite, SRCCOPY);
    ReleaseDC(g_window, overlayDc);
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        BeginPaint(hwnd, &ps);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_TIMER: {
        if (!g_host || !g_host->GetClientWindow) break;
        HWND client = g_host->GetClientWindow(g_host->context);
        if (!client || !IsWindow(client) || IsIconic(client)) {
            if (IsWindowVisible(hwnd)) ShowWindow(hwnd, SW_HIDE);
            break;
        }
        RECT clientRect{};
        if (!GetClientRect(client, &clientRect)) break;
        POINT origin{0, 0};
        ClientToScreen(client, &origin);
        POINT cursor;
        GetCursorPos(&cursor);
        const bool inside = cursor.x >= origin.x && cursor.x < origin.x + clientRect.right &&
                            cursor.y >= origin.y && cursor.y < origin.y + clientRect.bottom;
        if (inside) {
            // Pointer subscription inside the client window: coordinates
            // update only while the pointer is inside, like the original's
            // document-scoped mousemove listener.
            g_engine.mousePosX = cursor.x - origin.x;
            g_engine.mousePosY = cursor.y - origin.y;
        }
        const oneko::Frame frame = g_engine.frame(clientRect.right, clientRect.bottom, &randomDraw);
        setSprite(frame.kind, frame.direction, frame.scratch, frame.index);
        const int left = static_cast<int>(frame.posX) - kSprite / 2;
        const int top = static_cast<int>(frame.posY) - kSprite / 2;
        SetWindowPos(hwnd, HWND_TOPMOST, origin.x + left, origin.y + top, 0, 0,
                     SWP_NOSIZE | SWP_NOACTIVATE);
        if (!IsWindowVisible(hwnd)) ShowWindow(hwnd, SW_SHOWNOACTIVATE);
        return 0;
    }
    }
    return DefWindowProc(hwnd, msg, wp, lp);
}

} // namespace

extern "C" __declspec(dllexport) bool BPHPluginEntry(const BPHHost* host, const BPHManifest*) {
    if (!host || host->abi != BPH_PLUGIN_ABI) return false;
    if (!loadSheet()) return false;
    // Honor reduced motion: no timer when system animations are disabled.
    ANIMATIONINFO animation{};
    animation.cbSize = sizeof(animation);
    const bool animationsOn = SystemParametersInfoW(SPI_GETANIMATION, sizeof(animation), &animation, 0) &&
                              animation.iMinAnimate != 0;
    g_host = host;
    if (!animationsOn) return true;  // loaded, but deliberately does not animate
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = kClassName;
    if (!RegisterClassExW(&wc)) return false;
    g_window = CreateWindowExW(
        WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
        kClassName, L"Oneko", WS_POPUP, 0, 0, kSprite, kSprite,
        nullptr, nullptr, wc.hInstance, nullptr);
    if (!g_window) return false;
    SetLayeredWindowAttributes(g_window, 0, 255, LWA_ALPHA);
    SetTimer(g_window, 1, kTick, nullptr);
    return true;
}

extern "C" __declspec(dllexport) void BPHPluginExit() {
    if (g_window) { KillTimer(g_window, 1); DestroyWindow(g_window); g_window = nullptr; }
    if (g_sheetDc) { DeleteDC(g_sheetDc); g_sheetDc = nullptr; }
    if (g_sheetBmp) { DeleteObject(g_sheetBmp); g_sheetBmp = nullptr; }
    g_host = nullptr;
    UnregisterClassW(kClassName, GetModuleHandleW(nullptr));
}