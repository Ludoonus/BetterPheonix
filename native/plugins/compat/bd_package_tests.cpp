// SPDX-License-Identifier: Apache-2.0
// Gate for the shared BD/Vencord package contract: a manifest.json + index.js
// package is discovered generically, the shared runtime provides console /
// timers / localStorage on the message-queue tick, and unsupported contracts
// (BdApi) fail with an actionable error. A retained original TypeScript source
// (Vencord oneko wrapper) must fail honestly, never silently.
#include "../host.hpp"
#include "js_compat.hpp"
#include <objbase.h>
#include <cstdio>
#include <chrono>
#include <thread>

#pragma comment(lib, "user32.lib")

namespace {
LRESULT CALLBACK dummyProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) { return DefWindowProcW(hwnd, message, wparam, lparam); }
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
} // namespace

int main(int argc, char** argv) {
    if (argc < 2) { std::printf("usage: bd-package-tests <workspace>\n"); return 2; }
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) { std::printf("FAIL: CoInitializeEx\n"); return 1; }
    const bp::fs::path workspace = bp::fs::path(argv[1]);

    // Dummy client window (overlay coordinates resolve to a real rect).
    WNDCLASSEXW wc{ sizeof(WNDCLASSEXW) };
    wc.lpfnWndProc = dummyProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"BdPackageClient";
    RegisterClassExW(&wc);
    HWND client = CreateWindowExW(WS_EX_TOOLWINDOW, L"BdPackageClient", L"", WS_POPUP,
        -30000, -30000, 800, 600, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!client) { std::printf("FAIL: client window\n"); return 1; }

    // ---- Generic discovery: BD/Vencord-style packages are found by the
    // ---- shared scanner, not a Oneko-specific loader.
    bp::PluginHost host(workspace, client);
    bool jsPackageFound = false;
    for (const auto& p : host.scan()) {
        if (p.id == L"SharedContractProbe" && p.runtime == L"js") jsPackageFound = true;
    }
    if (!jsPackageFound) { std::printf("FAIL: BD-style package not discovered\n"); return 1; }

    // ---- Shared contracts on the original fixture source (no sprite).
    {
        bp::compat::JsCompatRuntime probe(client, bp::fs::path(),
            workspace / L"plugins/bd-probe/index.js");
        probe.setClientWindowResolver([client] { return client; });
        if (!probe.start()) { std::printf("FAIL: probe start: %ls\n", probe.error().c_str()); return 1; }
        pumpFor(std::chrono::milliseconds(700));
        probe.stop();
        if (probe.lastError() != L"") { std::printf("FAIL: probe error: %ls\n", probe.lastError().c_str()); return 1; }
        const auto& log = probe.pluginLog();
        bool hasStart = false, hasStore = false, hasTimer = false, hasReject = false;
        for (const auto& line : log) {
            if (line.find("log: contract-probe-start") != std::string::npos) hasStart = true;
            if (line.find("log: stored:ok") != std::string::npos) hasStore = true;
            if (line.find("log: timer-fired") != std::string::npos) hasTimer = true;
            if (line.find("log: bdapi:accepted") != std::string::npos) hasReject = true;
        }
        if (!hasStart) { std::printf("FAIL: console.log not observed\n"); return 1; }
        if (!hasStore) { std::printf("FAIL: localStorage round trip not observed\n"); return 1; }
        if (!hasTimer) { std::printf("FAIL: setTimeout did not fire on the tick\n"); return 1; }
        if (!hasReject) { std::printf("FAIL: BdApi object not exposed\n"); return 1; }
        bool hasDataStore = false, hasDelete = false, hasUiReject = false;
        for (const auto& line : log) {
            if (line.find("log: datastore:7") != std::string::npos) hasDataStore = true;
            if (line.find("log: after-delete:undefined") != std::string::npos) hasDelete = true;
            if (line.find("log: ui:rejected") != std::string::npos) hasUiReject = true;
        }
        if (!hasDataStore) { std::printf("FAIL: BdApi.DataStore.set/get not observed\n"); return 1; }
        if (!hasDelete) { std::printf("FAIL: BdApi.DataStore.delete not observed\n"); return 1; }
        if (!hasUiReject) { std::printf("FAIL: BdApi.UI did not fail actionably\n"); return 1; }
    }

    // ---- Original TypeScript source fails honestly (no silent no-op).
    {
        bp::compat::JsCompatRuntime ts(client, bp::fs::path(),
            workspace / L"plugins/ts-fixture/index.ts");
        ts.setClientWindowResolver([client] { return client; });
        if (ts.start()) { std::printf("FAIL: TypeScript fixture unexpectedly started\n"); return 1; }
        if (ts.error().empty()) { std::printf("FAIL: TypeScript fixture gave no error\n"); return 1; }
    }

    // ---- BD lifecycle contract: module.exports {start,stop} is invoked by
    // ---- the host around the run.
    {
        bp::compat::JsCompatRuntime lifecycle(client, bp::fs::path(),
            workspace / L"plugins/bd-lifecycle/index.js");
        lifecycle.setClientWindowResolver([client] { return client; });
        if (!lifecycle.start()) { std::printf("FAIL: lifecycle start: %ls\n", lifecycle.error().c_str()); return 1; }
        if (!lifecycle.hasLifecycle()) { std::printf("FAIL: lifecycle not detected from module.exports\n"); return 1; }
        if (!lifecycle.invokeLifecycle("start")) { std::printf("FAIL: lifecycle start threw: %ls\n", lifecycle.lastError().c_str()); return 1; }
        bool sawStart = false;
        for (const auto& line : lifecycle.pluginLog())
            if (line.find("log: bd-lifecycle-start") != std::string::npos) sawStart = true;
        if (!sawStart) { std::printf("FAIL: lifecycle start not observed\n"); return 1; }
        if (!lifecycle.invokeLifecycle("stop")) { std::printf("FAIL: lifecycle stop threw: %ls\n", lifecycle.lastError().c_str()); return 1; }
        bool sawStop = false;
        for (const auto& line : lifecycle.pluginLog())
            if (line.find("log: bd-lifecycle-stop") != std::string::npos) sawStop = true;
        if (!sawStop) { std::printf("FAIL: lifecycle stop not observed\n"); return 1; }
        lifecycle.stop();
    }

    // ---- The same package runs through PluginHost (host-driven lifecycle).
    {
        bp::PluginHost host2(workspace, client);
        host2.scan();
        if (!host2.start(L"bd-lifecycle-probe")) { std::printf("FAIL: host did not start lifecycle package\n"); return 1; }
        void* original = nullptr;
        for (int n = 0; n < 100; ++n) {
            bool found = false;
            for (const auto& p : host2.scan()) if (p.id == L"bd-lifecycle-probe") {
                if (!original) original = p.jsRuntime;
                found = p.running && original && p.jsRuntime == original;
            }
            if (!found) { std::printf("FAIL: scan lost the active JS runtime\n"); return 1; }
        }
        auto* timed = static_cast<bp::compat::JsCompatRuntime*>(original);
        if (timed->debugRun("try{localStorage.setItem('a', 'a'.repeat(65537));false}catch(e){true}") != "true") {
            std::printf("FAIL: unbounded local storage\n"); return 1;
        }
        const auto started = GetTickCount64();
        timed->debugRun("for (;;) {}");
        if (!timed->timedOut() || GetTickCount64() - started > 3000 || host2.stopTimedOut().empty()) {
            std::printf("FAIL: timed-out runtime was not stopped\n"); return 1;
        }
        for (const auto& p : host2.scan()) if (p.id == L"bd-lifecycle-probe" && (p.running || p.enabled || p.jsRuntime)) {
            std::printf("FAIL: interrupted runtime still active\n"); return 1;
        }

        for (int n = 0; n < 100; ++n) {
            if (!host2.setEnabled(L"bd-lifecycle-probe", true)) return 1;
            host2.scan();
            if (!host2.setEnabled(L"bd-lifecycle-probe", false)) return 1;
        }
    }

    // The documented addon is copied like a user package to this isolated workspace.
    {
        bp::PluginHost clock(workspace, client);
        clock.setClientWindowResolver([client] { return client; });
        clock.scan();
        if (!clock.setEnabled(L"local-clock", true)) return 1;
        bp::compat::JsCompatRuntime* runtime = nullptr;
        for (const auto& p : clock.scan()) if (p.id == L"local-clock" && p.running)
            runtime = static_cast<bp::compat::JsCompatRuntime*>(p.jsRuntime);
        if (!runtime) return 1;
        ShowWindow(client, SW_SHOWNOACTIVATE);
        runtime->tick();
        const auto pixels = workspace / L".local/native/plugin-surface-local-clock.bgra";
        if (runtime->debugRun("document.body.childNodes[0].textContent.startsWith('Local time')") != "true" ||
            bp::fs::exists(pixels) || !runtime->overlayVisible() || !runtime->framesRendered()) return 1;
        const auto frames = runtime->framesRendered();
        runtime->tick();
        if (runtime->framesRendered() != frames) return 1;
        ShowWindow(client, SW_HIDE);
        runtime->tick();
        if (runtime->overlayVisible()) return 1;
        ShowWindow(client, SW_SHOWNOACTIVATE);
        runtime->tick();
        if (!runtime->overlayVisible()) return 1;
        if (!runtime->invokeLifecycle("stop") || runtime->debugRun("document.body.childNodes.length") != "0") return 1;
        runtime->tick();
        if (runtime->overlayVisible()) return 1;
        if (!runtime->invokeLifecycle("start")) return 1;
        runtime->tick();
        if (!runtime->overlayVisible() || bp::fs::exists(pixels)) return 1;
        if (!clock.setEnabled(L"local-clock", false) || bp::fs::exists(pixels)) return 1;
        ShowWindow(client, SW_HIDE);
    }

    DestroyWindow(client);
    CoUninitialize();
    std::printf("PASS bd-package-discovery shared-contracts ts-rejection bd-lifecycle\n");
    return 0;
}