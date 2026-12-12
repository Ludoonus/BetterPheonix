// SPDX-License-Identifier: Apache-2.0
// Live verification of the shared compatibility adapter against the ORIGINAL
// Vencord spotifyControls bundle: real PluginHost + dummy client window +
// bounded message loop; asserts start, tick, clean stop/cleanup and reports
// CPU-time and working-set deltas honestly. Exit 0 + PASS on stdout is the
// gate; metrics are printed, never faked.
#include "../host.hpp"
#include "js_compat.hpp"
#include <objbase.h>
#include <psapi.h>
#include <cstdio>
#include <chrono>
#include <stdexcept>
#include <thread>

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "psapi.lib")

namespace {

unsigned long long processCpuMs() {
    FILETIME creation{}, exit{}, kernel{}, user{};
    if (!GetProcessTimes(GetCurrentProcess(), &creation, &exit, &kernel, &user))
        throw std::runtime_error("GetProcessTimes failed");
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

void pumpFor(std::chrono::milliseconds duration) {
    const auto deadline = std::chrono::steady_clock::now() + duration;
    MSG msg;
    while (std::chrono::steady_clock::now() < deadline) {
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
}

LRESULT CALLBACK dummyProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) { return DefWindowProcW(hwnd, message, wparam, lparam); }

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) { std::printf("usage: spotify-js-live-tests <workspace> [plugin-id]\n"); return 2; }
    std::wstring pluginId = L"spotify-controls-js";
    if (argc >= 3) {
        int n = MultiByteToWideChar(CP_UTF8, 0, argv[2], -1, nullptr, 0);
        pluginId.resize(n > 0 ? n - 1 : 0);
        if (n > 0) MultiByteToWideChar(CP_UTF8, 0, argv[2], -1, pluginId.data(), n);
    }
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) { std::printf("FAIL: CoInitializeEx\n"); return 1; }
    const bp::fs::path workspace = bp::fs::path(argv[1]);

    WNDCLASSEXW wc{ sizeof(WNDCLASSEXW) };
    wc.lpfnWndProc = dummyProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"SpotifyJsLiveClient";
    RegisterClassExW(&wc);
    const int screenW = GetSystemMetrics(SM_CXSCREEN);
    const int screenH = GetSystemMetrics(SM_CYSCREEN);
    HWND client = CreateWindowExW(WS_EX_TOOLWINDOW, L"SpotifyJsLiveClient", L"", WS_POPUP,
        0, 0, screenW, screenH, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!client) { std::printf("FAIL: client window\n"); return 1; }
    ShowWindow(client, SW_SHOWNOACTIVATE);
    SetWindowPos(client, nullptr, -32000, -32000, 800, 600, SWP_NOACTIVATE | SWP_NOZORDER);

    bp::PluginHost host(workspace, client);
    host.setClientWindowResolver([client] { return client; });
    bool found = false;
    for (const auto& p : host.scan()) if (p.id == pluginId) found = true;
    if (!found) { std::printf("FAIL: plugin not scanned\n"); return 1; }

    const auto memBaseline = workingSetKb();
    const bool enabled = host.setEnabled(pluginId, true);
    if (pluginId == L"spotify-crack-js") {
        const bool rejected = !enabled && host.status(pluginId).find(L"webpack patches") != std::wstring::npos;
        DestroyWindow(client); CoUninitialize();
        std::puts(rejected ? "PASS unsupported-webpack-patches" : "FAIL patch-only package must be reported unsupported");
        return rejected ? 0 : 1;
    }
    if (!enabled) {
        std::wprintf(L"FAIL: host start %ls\n", host.status(pluginId).c_str());
        DestroyWindow(client); CoUninitialize();
        return 1;
    }
    const auto memAfterStart = workingSetKb();

    const auto cpuBefore = processCpuMs();
    pumpFor(std::chrono::milliseconds(2000));
    const auto cpuAfter = processCpuMs();
    const auto memSteady = workingSetKb();

    bp::compat::JsCompatRuntime* runtime = nullptr;
    for (const auto& p : host.scan()) if (p.id == pluginId)
        runtime = static_cast<bp::compat::JsCompatRuntime*>(p.jsRuntime);
    if (!runtime || !runtime->hasLifecycle()) return 1;
    const auto contract = runtime->debugRun(R"JS((() => {
        const host = globalThis.VencordHost;
        const nodes = (n = document.body) => [n, ...(n.childNodes || []).flatMap(nodes)];
        const find = id => nodes().find(n => n.id === id);
        const svg = () => nodes().filter(n => n.tagName === "SVG");
        const icons = () => svg().map(n => n.props["aria-label"]).join(",");
        const actions = [];
        // A fixture never sends commands to somebody's player. The optional
        // --live test verifies these same callbacks against its own source.
        globalThis.BetterPhoenixMedia.request = (name, value) => { actions.push([name, value]); return true; };
        const click = name => host.event(svg().find(n => n.props["aria-label"] === name).parentNode, "onClick", {});
        const state = { type: "SPOTIFY_PLAYER_STATE", device: { is_active: true }, isPlaying: true, position: 12000,
            track: { id: "", name: "Night Drive", artists: [{ name: "Mina" }], duration: 180000,
                album: { name: "Echo", image: { url: "local:cover" } } } };
        host.dispatch(state);
        if (host.name !== "SpotifyControls" || document.body.childNodes[0].slot !== "accountPanel" ||
            find("vc-spotify-song-title")?.textContent !== "Night Drive" ||
            icons() !== "shuffle,previous,pause,next,repeat" ||
            nodes().filter(n => n.tagName === "PATH" && n.props.d?.length > 30).length !== 5 ||
            !nodes().some(n => n.props?.type === "range" && n.props.value === 12000 && n.props.max === 180000))
            return "missing original controls";
        click("pause"); click("previous"); click("next"); click("repeat"); click("shuffle");
        host.dispatch({ ...state, isPlaying: false, actual_repeat: "track", shuffle: true });
        if (icons() !== "shuffle,previous,play,next,repeat" ||
            !nodes().some(n => n.className?.includes("vc-spotify-shuffle-on"))) return "state update failed";
        click("play");
        if (JSON.stringify(actions) !== '[["pause",0],["seek",0],["next",0],["repeat",1],["shuffle",1],["play",0]]')
            return "callback request mismatch";
        if (!host.event(find("vc-spotify-album-image"), "onClick", {}) || !find("vc-spotify-album-expanded-wrapper"))
            return "original cover click failed";
        host.dispatch({ ...state, track: null, device: null });
        return !find("vc-spotify-player") && document.head.childNodes.some(n => n.textContent.includes("#vc-spotify-player {"));
    })())JS");
    if (contract != "true") {
        std::printf("FAIL original component: %.220s\n", contract.c_str());
        host.stopAll(); DestroyWindow(client); CoUninitialize();
        return 1;
    }
    host.stop(pluginId);
    const auto memAfterStop = workingSetKb();
    bool stoppedClean = false;
    for (const auto& p : host.scan()) if (p.id == pluginId) stoppedClean = !p.running;
    if (!stoppedClean) { std::printf("FAIL: cleanup (still running after stop)\n"); DestroyWindow(client); CoUninitialize(); return 1; }

    DestroyWindow(client);
    CoUninitialize();

    std::printf("PASS spotify-js-live original-tree css svg events retirement cpu_ms=%llu mem_baseline_kb=%llu mem_after_start_kb=%llu "
                "mem_steady_kb=%llu mem_after_stop_kb=%llu (single-instant working-set samples)\n",
        cpuAfter - cpuBefore, memBaseline, memAfterStart, memSteady, memAfterStop);
    return 0;
}