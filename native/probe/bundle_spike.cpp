// SPDX-License-Identifier: Apache-2.0
// Spike: evaluate the unmodified upstream Vencord spotifyControls bundle in
// the shared QuickJS runtime and report the first missing API honestly.
#include "js_compat.hpp"
#include <windows.h>
#include <cstdio>

int main(int argc, char** argv) {
    if (argc < 2) { std::printf("usage: bundle_spike <bundle.js>\n"); return 2; }
    WNDCLASSEXW wc{ sizeof(WNDCLASSEXW) };
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"BpSpikeDummy";
    RegisterClassExW(&wc);
    HWND client = CreateWindowExW(0, L"BpSpikeDummy", L"DummyClient", WS_VISIBLE | WS_POPUP,
        100, 100, 800, 600, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    bp::compat::JsCompatRuntime runtime(client, {}, argv[1]);
    const bool started = runtime.start();
    std::printf("start=%d error=%ls\n", started, runtime.error().c_str());
    std::printf("lastError=%ls\n", runtime.lastError().c_str());
    for (const auto& line : runtime.pluginLog()) std::printf("log: %s\n", line.c_str());
    // Pump a few ticks so start-time callbacks get a chance to run.
    for (int i = 0; i < 20 && !runtime.lastError().empty(); ++i) Sleep(50);
    std::printf("finalLastError=%ls\n", runtime.lastError().c_str());
    runtime.stop();
    DestroyWindow(client);
    return started ? 0 : 1;
}