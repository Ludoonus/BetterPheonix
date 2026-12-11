// SPDX-License-Identifier: Apache-2.0
// Visual proof harness: runs the ORIGINAL oneko.js through the shared
// compatibility adapter against the ORIGINAL sprite and keeps the native
// overlay on screen for a bounded window so a screenshot can capture it.
// Not part of the gate suite; used for visual verification only.
#include "js_compat.hpp"
#include <objbase.h>
#include <cstdio>
#include <chrono>
#include <filesystem>
#include <thread>

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "windowscodecs.lib")

int main(int argc, char** argv) {
    if (argc < 3) { std::printf("usage: adapter-demo <sprite.gif> <oneko.js> [seconds] [client-pid]\n"); return 2; }
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) { std::printf("CoInitializeEx failed\n"); return 1; }
    const std::filesystem::path sprite = argv[1];
    const std::filesystem::path source = argv[2];
    const int seconds = argc > 3 ? std::atoi(argv[3]) : 12;
    const DWORD clientPid = argc > 4 ? (DWORD)std::strtoul(argv[4], nullptr, 10) : 0;

    // Client window: the real app when a pid is supplied (attach mode),
    // otherwise a small dummy window purely for coordinate resolution.
    HWND client = nullptr;
    if (clientPid) {
        struct Find { DWORD pid; HWND hwnd; } find{ clientPid, nullptr };
        EnumWindows([](HWND hwnd, LPARAM lp) -> BOOL {
            auto* f = reinterpret_cast<Find*>(lp);
            DWORD pid = 0;
            GetWindowThreadProcessId(hwnd, &pid);
            if (pid == f->pid && IsWindowVisible(hwnd) && GetWindow(hwnd, GW_OWNER) == nullptr) { f->hwnd = hwnd; return FALSE; }
            return TRUE;
        }, reinterpret_cast<LPARAM>(&find));
        if (!find.hwnd) { std::printf("no visible top-level window for pid %lu\n", (unsigned long)clientPid); return 1; }
        client = find.hwnd;
        std::printf("attached to real client window %p of pid %lu\n", (void*)client, (unsigned long)clientPid);
    } else {
        WNDCLASSEXW wc{ sizeof(WNDCLASSEXW) };
        wc.lpfnWndProc = DefWindowProcW;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = L"AdapterDemoClient";
        RegisterClassExW(&wc);
        client = CreateWindowExW(WS_EX_TOOLWINDOW, L"AdapterDemoClient", L"", WS_POPUP,
            -32000, -32000, 800, 600, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
        // The overlay follows the client's visibility now; show the dummy so
        // standalone demos keep rendering (off-screen, no desktop flash).
        ShowWindow(client, SW_SHOWNOACTIVATE);
    }

    bp::compat::JsCompatRuntime runtime(nullptr, sprite, source);
    runtime.setClientWindowResolver([client] { return client; });
    if (!runtime.start()) { std::printf("start failed: %ls\n", runtime.error().c_str()); return 1; }
    std::printf("overlay running for %d seconds\n", seconds);
    std::fflush(stdout);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(seconds);
    MSG msg;
    unsigned long long lastFrames = 0;
    while (std::chrono::steady_clock::now() < deadline) {
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        const unsigned long long frames = runtime.framesRendered();
        if (frames != lastFrames) { lastFrames = frames; std::printf("frames=%llu ticks=%llu\n", frames, runtime.tickCount()); std::fflush(stdout); }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    runtime.stop();
    CoUninitialize();
    std::printf("demo done\n");
    return 0;
}