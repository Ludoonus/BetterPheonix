// SPDX-License-Identifier: Apache-2.0
//
// Spotify Panel plugin - native SC-B increment.
//
// Measured on this machine (docs/research/SC_A_FINDINGS.md): Spotify 1.3.1.x
// renders an active Core Audio session but registers no SystemMediaTransport
// Controls session, so there is no local session to bind. This plugin ships
// the honest increment instead:
//   - metadata: the Spotify window title ("Artist - Track"), polled;
//   - transport: media keys (play/pause, previous, next) via keybd_event,
//     which Spotify honors globally;
//   - NO seek, shuffle, repeat or volume: this build does not advertise
//     them (SC-B must not be presented as SC-D), and the system-master
//     volume is never substituted silently.
// The panel is a small topmost tool window anchored to the client window,
// hidden while the client is minimized or gone. Buttons forward clicks to
// media keys only.
#include "../../native/plugins/plugin_api.hpp"
#include <windowsx.h>
#include <string>

namespace {

const wchar_t* kClassName = L"BetterPhoenix.SpotifyPanel";
const UINT kPoll = 1000;
HWND g_window = nullptr;
const BPHHost* g_host = nullptr;
std::wstring g_lastTitle;

enum ButtonId : int { kPrev = 1, kPlayPause = 2, kNext = 3 };

void sendMediaKey(WORD vk) {
    const BYTE scan = static_cast<BYTE>(vk);
    keybd_event(scan, 0, 0x0001, 0);
    keybd_event(scan, 0, 0x0002, 0); // KEYEVENTF_KEYUP
}

std::wstring spotifyTitle() {
    // Enumerate visible top-level windows owned by the Spotify process(es).
    struct Enum {
        std::wstring* out;
        static BOOL CALLBACK proc(HWND hwnd, LPARAM lp) {
            auto* self = reinterpret_cast<Enum*>(lp);
            if (!IsWindowVisible(hwnd)) return TRUE;
            DWORD pid = 0;
            GetWindowThreadProcessId(hwnd, &pid);
            wchar_t exe[512]{};
            HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
            if (h) {
                DWORD len = static_cast<DWORD>(std::size(exe));
                QueryFullProcessImageNameW(h, 0, exe, &len);
                CloseHandle(h);
            }
            std::wstring name = exe;
            for (auto& c : name) if (c == L'/') c = L'\\';
            if (name.size() >= 11) {
                std::wstring tail = name.substr(name.size() - 11);
                for (auto& c : tail) c = static_cast<wchar_t>(towlower(c));
                if (tail == L"spotify.exe") {
                    wchar_t title[512]{};
                    if (GetWindowTextW(hwnd, title, 512) > 0 && title[0]) {
                        *self->out = title;
                        return FALSE;
                    }
                }
            }
            return TRUE;
        }
    };
    std::wstring out;
    Enum e{&out};
    EnumWindows(Enum::proc, reinterpret_cast<LPARAM>(&e));
    return out;
}

void paintPanel(HWND hwnd) {
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(hwnd, &ps);
    RECT rc{};
    GetClientRect(hwnd, &rc);
    HBRUSH bg = CreateSolidBrush(RGB(24, 24, 28));
    FillRect(dc, &rc, bg);
    DeleteObject(bg);
    SetBkMode(dc, TRANSPARENT);
    HFONT font = CreateFontW(-13, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                             OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                             DEFAULT_PITCH, L"Segoe UI");
    HFONT old = static_cast<HFONT>(SelectObject(dc, font));
    SetTextColor(dc, RGB(235, 235, 240));
    // Title line.
    TextOutW(dc, 10, 8, g_lastTitle.empty() ? L"Spotify: no window found" : g_lastTitle.c_str(),
             static_cast<int>((g_lastTitle.empty() ? std::wstring(L"Spotify: no window found") : g_lastTitle).size()));
    SetTextColor(dc, RGB(150, 150, 160));
    TextOutW(dc, 10, 30, L"Prev   Play/Pause   Next  (media keys)", 36);
    SelectObject(dc, old);
    DeleteObject(font);
    EndPaint(hwnd, &ps);
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_PAINT:
        paintPanel(hwnd);
        return 0;
    case WM_LBUTTONDOWN: {
        const int y = GET_Y_LPARAM(lp);
        if (y < 44) {
            const int x = GET_X_LPARAM(lp);
            if (x < 100) sendMediaKey(0xB1);        // VK_MEDIA_PREV_TRACK
            else if (x < 210) sendMediaKey(0xB3);   // VK_MEDIA_PLAY_PAUSE
            else sendMediaKey(0xB0);                // VK_MEDIA_NEXT_TRACK
        }
        return 0;
    }
    case WM_TIMER: {
        if (!g_host || !g_host->GetClientWindow) break;
        HWND client = g_host->GetClientWindow(g_host->context);
        if (!client || !IsWindow(client) || IsIconic(client)) {
            if (IsWindowVisible(hwnd)) ShowWindow(hwnd, SW_HIDE);
            break;
        }
        g_lastTitle = spotifyTitle();
        RECT clientRect{};
        GetClientRect(client, &clientRect);
        POINT origin{0, 0};
        ClientToScreen(client, &origin);
        // Anchor bottom-left inside the client viewport.
        SetWindowPos(hwnd, HWND_TOPMOST, origin.x + 16,
                     origin.y + clientRect.bottom - 76, 0, 0,
                     SWP_NOSIZE | SWP_NOACTIVATE);
        if (!IsWindowVisible(hwnd)) ShowWindow(hwnd, SW_SHOWNOACTIVATE);
        InvalidateRect(hwnd, nullptr, TRUE);
        return 0;
    }
    }
    return DefWindowProc(hwnd, msg, wp, lp);
}

} // namespace

extern "C" __declspec(dllexport) bool BPHPluginEntry(const BPHHost* host, const BPHManifest*) {
    if (!host || host->abi != BPH_PLUGIN_ABI) return false;
    g_host = host;
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = kClassName;
    if (!RegisterClassExW(&wc)) return false;
    g_window = CreateWindowExW(WS_EX_TOOLWINDOW, kClassName, L"Spotify Panel", WS_POPUP,
                               0, 0, 340, 56, nullptr, nullptr, wc.hInstance, nullptr);
    if (!g_window) return false;
    SetTimer(g_window, 1, kPoll, nullptr);
    return true;
}

extern "C" __declspec(dllexport) void BPHPluginExit() {
    if (g_window) { KillTimer(g_window, 1); DestroyWindow(g_window); g_window = nullptr; }
    g_host = nullptr;
    g_lastTitle.clear();
    UnregisterClassW(kClassName, GetModuleHandleW(nullptr));
}