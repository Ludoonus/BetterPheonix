// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "js_compat.hpp"
#include <cstdio>

namespace bp::test {
// Only dispatch the selected worker's messages. Keep the real desktop
// cursor out of synthetic hover tests on the offscreen window.
inline bool pumpPanel(compat::JsCompatRuntime& runtime, unsigned milliseconds) {
    HWND worker = nullptr;
    while ((worker = FindWindowExW(HWND_MESSAGE,worker,L"BetterPhoenixJsCompat",nullptr))) {
        if (GetWindowThreadProcessId(worker,nullptr) == GetCurrentThreadId() &&
            GetWindowLongPtrW(worker,GWLP_USERDATA) == reinterpret_cast<LONG_PTR>(&runtime)) break;
    }
    if (!worker) return false;
    const auto start = GetTickCount64();
    while (GetTickCount64()-start < milliseconds) {
        MSG msg{};
        if (PeekMessageW(&msg,worker,0,0,PM_REMOVE)) DispatchMessageW(&msg);
        else Sleep(2);
    }
    return true;
}

inline bool motionEnabled() {
    BOOL enabled = TRUE;
    return !SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION,0,&enabled,0) || enabled;
}

// Probe the actual BGRA surface. A nonempty tree or a text-only render
// must never pass the original component's visual smoke test.
inline bool checkPlayerFrame(compat::JsCompatRuntime& runtime, bool withCover) {
    std::vector<uint8_t> image;
    int w = 0, h = 0;
    if (!runtime.paintCompositorSurface(image, w, h) || w != 320 || h != 155 ||
        image.size() != static_cast<size_t>(w*h*4)) return false;
    auto ink = [&](int x0, int y0, int width, int height) {
        int count = 0;
        for (int y = y0; y < y0 + height; ++y) {
            for (int x = x0; x < x0 + width; ++x) {
                const auto i = 4 * (y*w+x);
                if (image[i+3] > 128 && image[i+2] > 64) ++count;
            }
        }
        return count;
    };
    if (withCover) {
        constexpr auto pixel = 4 * (320*30 + 30);
        if (image[pixel] != 31 || image[pixel+1] != 87 || image[pixel+2] != 242 || image[pixel+3] != 255)
            return false;
    }
    for (int x : {88,124,160,196,232})
        if (ink(x-12,115,24,24) < 30) return false;
    if (ink(65,14,240,23)<20 || ink(65,37,240,21)<10 ||
        ink(10,85,48,22)<12 || ink(260,85,50,22)<12) return false;
    // The transparent remainder of the timeline still has a visible track.
    if (image[4*(320*80+255)+3] < 32) return false;
    return true;
}

inline HWND panelFor(HWND client) {
    struct Search { HWND client; HWND panel; } search{client,nullptr};
    EnumThreadWindows(GetCurrentThreadId(), [](HWND w, LPARAM data) -> BOOL {
        auto& result = *reinterpret_cast<Search*>(data);
        if (GetPropW(w,L"BetterPhoenix.LayerClient") != result.client || !IsWindowVisible(w)) return TRUE;
        result.panel = w;
        return FALSE;
    }, reinterpret_cast<LPARAM>(&search));
    return search.panel;
}

inline bool clickPanel(compat::JsCompatRuntime& runtime, HWND client, int x, int y) {
    HWND panel = panelFor(client);
    if (!panel) return false;
    POINT point{x,y};
    if (!ClientToScreen(panel,&point) ||
        SendMessageW(panel, WM_NCHITTEST, 0, MAKELPARAM(point.x,point.y)) != HTCLIENT) return false;
    SendMessageW(panel, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(x,y));
    SendMessageW(panel, WM_LBUTTONUP, 0, MAKELPARAM(x,y));
    runtime.tick();
    return true;
}
inline HWND popupFor(HWND panel) {
    if (!panel) return nullptr;
    struct Search { HWND parent; HWND result; } search{panel,nullptr};
    EnumThreadWindows(GetCurrentThreadId(), [](HWND w, LPARAM data) -> BOOL {
        auto& s = *reinterpret_cast<Search*>(data);
        if (GetPropW(w,L"BetterPhoenix.PopupOwner") != s.parent || !IsWindowVisible(w)) return TRUE;
        s.result = w;
        return FALSE;
    },reinterpret_cast<LPARAM>(&search));
    return search.result;
}

inline HWND openMenu(compat::JsCompatRuntime& runtime, HWND client, int x, int y) {
    const auto panel = panelFor(client);
    POINT pt{x,y};
    if (!panel || !ClientToScreen(panel,&pt) ||
        SendMessageW(panel,WM_NCHITTEST,0,MAKELPARAM(pt.x,pt.y))!=HTCLIENT) return nullptr;
    SendMessageW(panel,WM_RBUTTONDOWN,MK_RBUTTON,MAKELPARAM(x,y));
    SendMessageW(panel,WM_RBUTTONUP,0,MAKELPARAM(x,y));
    runtime.tick();
    return popupFor(panel);
}

inline void chooseMenuItem(compat::JsCompatRuntime& runtime, HWND popup, int x, int y) {
    SendMessageW(popup,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(x,y));
    SendMessageW(popup,WM_LBUTTONUP,0,MAKELPARAM(x,y));
    runtime.tick();
}
} // namespace bp::test
