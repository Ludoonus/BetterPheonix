// SPDX-License-Identifier: Apache-2.0
// Oneko: a cat that chases the pointer inside the native Phoenix client
// window. Passive only - the overlay never forwards input.
#include "../../native/plugins/plugin_api.hpp"
#include <algorithm>
#include <cmath>

namespace {

const wchar_t* kClassName = L"BetterPhoenix.Oneko.Cat";
const int kSprite = 48;          // window size in px
const UINT kTick = 50;           // ms between movement steps
HWND g_window = nullptr;
const BPHHost* g_host = nullptr;
int g_speed = 10;                // px per tick, from settings
POINT g_lastCursor = {-10000, -10000};
bool g_visible = false;
int g_dir = 0;                   // 0 right, 1 down, 2 left, 3 up
int g_frame = 0;

void drawCat(HDC hdc) {
    // A small pixel cat: body, head, ears, tail, eyes. Direction is implied
    // by eye placement and tail side.
    const int s = kSprite;
    RECT body = {4, 14, s - 4, s - 10};
    HBRUSH fill = CreateSolidBrush(RGB(255, 140, 60));
    HPEN pen = CreatePen(PS_SOLID, 2, RGB(40, 20, 10));
    HBRUSH old = (HBRUSH)SelectObject(hdc, fill);
    HPEN oldPen = (HPEN)SelectObject(hdc, pen);
    RoundRect(hdc, body.left, body.top, body.right, body.bottom, 14, 14);
    // Head.
    int headX = g_dir == 2 ? 6 : s - 22;
    Ellipse(hdc, headX, 4, headX + 18, 22);
    // Ears.
    POINT ear1[] = {{headX + 2, 8}, {headX + 5, 0}, {headX + 9, 7}};
    POINT ear2[] = {{headX + 10, 7}, {headX + 14, 0}, {headX + 16, 8}};
    Polygon(hdc, ear1, 3);
    Polygon(hdc, ear2, 3);
    // Tail opposite the head.
    int tailX = g_dir == 2 ? s - 8 : 6;
    MoveToEx(hdc, tailX, 22, nullptr);
    LineTo(hdc, tailX + (g_dir == 2 ? 8 : -8), 8);
    // Eyes (offset with movement frame).
    HBRUSH black = (HBRUSH)GetStockObject(BLACK_BRUSH);
    SelectObject(hdc, black);
    int eyeX = headX + (g_dir == 2 ? 4 : 8) + (g_frame % 2 ? 2 : 0);
    Ellipse(hdc, eyeX, 10, eyeX + 3, 13);
    Ellipse(hdc, eyeX + 7, 10, eyeX + 10, 13);
    SelectObject(hdc, old);
    SelectObject(hdc, oldPen);
    DeleteObject(fill);
    DeleteObject(pen);
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        drawCat(hdc);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_TIMER: {
        if (!g_host || !g_host->GetClientWindow) break;
        HWND client = g_host->GetClientWindow(g_host->context);
        POINT cursor;
        GetCursorPos(&cursor);
        bool inside = false;
        RECT clientRect{};
        if (client && GetClientRect(client, &clientRect)) {
            POINT origin = {0, 0};
            ClientToScreen(client, &origin);
            inside = cursor.x >= origin.x && cursor.x < origin.x + clientRect.right &&
                     cursor.y >= origin.y && cursor.y < origin.y + clientRect.bottom;
        }
        if (!inside) {
            if (g_visible) { ShowWindow(hwnd, SW_HIDE); g_visible = false; }
            break;
        }
        // Move toward the cursor.
        RECT wr;
        GetWindowRect(hwnd, &wr);
        int cx = (wr.left + wr.right) / 2;
        int cy = (wr.top + wr.bottom) / 2;
        int dx = cursor.x - cx;
        int dy = cursor.y - cy;
        double dist = std::hypot(dx, dy);
        if (dist > 2) {
            double step = std::min<double>(static_cast<double>(g_speed), dist);
            int nx = cx + static_cast<int>(dx / dist * step);
            int ny = cy + static_cast<int>(dy / dist * step);
            // Keep the sprite inside the client bounds.
            POINT origin = {0, 0};
            ClientToScreen(client, &origin);
            int left = origin.x, top = origin.y;
            int right = origin.x + clientRect.right, bottom = origin.y + clientRect.bottom;
            nx = std::clamp(nx, left + kSprite / 2, right - kSprite / 2);
            ny = std::clamp(ny, top + kSprite / 2, bottom - kSprite / 2);
            if (std::abs(dx) > std::abs(dy)) g_dir = dx > 0 ? 0 : 2;
            else g_dir = dy > 0 ? 1 : 3;
            g_frame++;
            SetWindowPos(hwnd, HWND_TOPMOST, nx - kSprite / 2, ny - kSprite / 2, 0, 0,
                         SWP_NOSIZE | SWP_NOACTIVATE);
            if (!g_visible) { ShowWindow(hwnd, SW_SHOWNOACTIVATE); g_visible = true; }
        }
        return 0;
    }
    }
    return DefWindowProc(hwnd, msg, wp, lp);
}

} // namespace

extern "C" __declspec(dllexport) bool BPHPluginEntry(const BPHHost* host, const BPHManifest*) {
    if (!host || host->abi != BPH_PLUGIN_ABI) return false;
    g_host = host;
    g_speed = 10;
    wchar_t speed[16];
    if (host->GetSettingW && host->GetSettingW(host->context, L"speed", speed, 16)) {
        int value = _wtoi(speed);
        if (value > 0 && value <= 60) g_speed = value;
    }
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
    SetLayeredWindowAttributes(g_window, 0, 230, LWA_ALPHA);
    SetTimer(g_window, 1, kTick, nullptr);
    return true;
}

extern "C" __declspec(dllexport) void BPHPluginExit() {
    if (g_window) { KillTimer(g_window, 1); DestroyWindow(g_window); g_window = nullptr; }
    g_host = nullptr;
    UnregisterClassW(kClassName, GetModuleHandleW(nullptr));
}