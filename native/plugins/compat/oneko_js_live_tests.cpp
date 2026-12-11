// SPDX-License-Identifier: Apache-2.0
// Live verification of the shared compatibility adapter: runs the ORIGINAL
// oneko.js through the JS runtime against the ORIGINAL sprite, checks
// start/stop/cleanup lifecycle through the real PluginHost, and measures
// process CPU time and working-set delta while the 100 ms tick timer runs.
// Exit code 0 + PASS on stdout is the gate; metrics are printed, never faked.
#include "../host.hpp"
#include "js_compat.hpp"
#include <objbase.h>
#include <psapi.h>
#include <cstdio>
#include <chrono>
#include <thread>

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "psapi.lib")

namespace {

unsigned long long processCpuMs() {
    FILETIME idle{}, kernel{}, user{}, exit{};
    GetProcessTimes(GetCurrentProcess(), &idle, &kernel, &user, &exit);
    auto toMs = [](const FILETIME& ft) {
        ULARGE_INTEGER v{}; v.LowPart = ft.dwLowDateTime; v.HighPart = ft.dwHighDateTime;
        return v.QuadPart / 10000;
    };
    return toMs(kernel) + toMs(user);
}

unsigned long long workingSetKb() {
    PROCESS_MEMORY_COUNTERS pmc{}; pmc.cb = sizeof(pmc);
    if (!GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc))) return 0;
    return pmc.WorkingSetSize / 1024;
}

LRESULT CALLBACK dummyProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) { return DefWindowProcW(hwnd, message, wparam, lparam); }

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) { std::printf("usage: oneko-js-live-tests <workspace>\n"); return 2; }
    // The sprite decoder uses WIC, which requires COM on this thread.
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const bp::fs::path workspace = bp::fs::path(argv[1]);

    // Dummy "client" window so overlay coordinates resolve to a real screen rect.
    WNDCLASSEXW wc{ sizeof(WNDCLASSEXW) };
    wc.lpfnWndProc = dummyProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"OnekoJsLiveClient";
    RegisterClassExW(&wc);
    HWND client = CreateWindowExW(WS_EX_TOOLWINDOW, L"OnekoJsLiveClient", L"", WS_POPUP,
        100, 100, 800, 600, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!client) { std::printf("FAIL: client window\n"); return 1; }

    bp::PluginHost host(workspace, client);
    host.setClientWindowResolver([&client] { return client; });
    const auto scanned = host.scan();
    bool found = false;
    for (const auto& p : scanned) if (p.id == L"oneko-js") found = true;
    if (!found) { std::printf("FAIL: oneko-js not scanned\n"); return 1; }

    std::printf("step: before host.start\n"); std::fflush(stdout);
    const bool started = host.start(L"oneko-js");
    std::printf("step: host.start -> %d\n", started); std::fflush(stdout);
    if (!started) {
        // Diagnose directly through the adapter so the failure is never masked.
        std::printf("step: before diag.start\n"); std::fflush(stdout);
        bp::compat::JsCompatRuntime diag(client, workspace / L"plugins/oneko-js/assets/oneko.gif",
            workspace / L"plugins/oneko-js/assets/oneko-original.js");
        diag.setClientWindowResolver([&client] { return client; });
        const bool diagOk = diag.start();
        std::printf("FAIL: start (adapter: %ls)\n", diagOk ? L"ok" : diag.error().c_str());
        return 1;
    }

    // Run the real message loop for 3 seconds (30 ticks at 100 ms).
    const auto cpuBefore = processCpuMs();
    const auto memBefore = workingSetKb();
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(3000);
    MSG msg;
    while (std::chrono::steady_clock::now() < deadline) {
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    const auto cpuAfter = processCpuMs();
    const auto memAfter = workingSetKb();

    host.stop(L"oneko-js");
    // Cleanup check: after stop, a rescan must report the plugin as not running.
    bool stoppedClean = false;
    for (const auto& p : host.scan()) if (p.id == L"oneko-js") stoppedClean = !p.running;

    DestroyWindow(client);
    CoUninitialize();
    if (!stoppedClean) { std::printf("FAIL: cleanup (still running after stop)\n"); return 1; }

    std::printf("PASS oneko-js-live cpu_ms=%llu working_set_delta_kb=%llu\n",
        cpuAfter - cpuBefore, memAfter > memBefore ? memAfter - memBefore : 0);
    return 0;
}