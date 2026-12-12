// SPDX-License-Identifier: Apache-2.0
// Live gate for the universal DOM painter: the ORIGINAL Vencord
// spotifyControls bundle is evaluated by the shared runtime, the shim feeds
// the store from the native Spotify title bridge, and the painter must bake
// and show a plugin-tree overlay inside the client viewport. Exit 0 + PASS
// is the gate; sizes are measured, never faked.
#include "js_compat.hpp"
#include <objbase.h>
#include <cstdio>
#include <chrono>
#include <thread>
#include <string>

#pragma comment(lib, "user32.lib")

namespace {
LRESULT CALLBACK dummyProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
    return DefWindowProcW(hwnd, message, wparam, lparam);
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
} // namespace

int main(int argc, char** argv) {
    if (argc < 4) { std::printf("usage: dom-paint-live <bundle.js> <oneko.gif> <workspace>\n"); return 2; }
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) { std::printf("FAIL: CoInitializeEx\n"); return 1; }

    int w = MultiByteToWideChar(CP_UTF8, 0, argv[1], -1, nullptr, 0);
    std::wstring bundle(w > 0 ? w - 1 : 0, L'\0');
    if (w > 0) MultiByteToWideChar(CP_UTF8, 0, argv[1], -1, bundle.data(), w);
    w = MultiByteToWideChar(CP_UTF8, 0, argv[2], -1, nullptr, 0);
    std::wstring sprite(w > 0 ? w - 1 : 0, L'\0');
    if (w > 0) MultiByteToWideChar(CP_UTF8, 0, argv[2], -1, sprite.data(), w);
    w = MultiByteToWideChar(CP_UTF8, 0, argv[3], -1, nullptr, 0);
    std::wstring workspacePath(w > 0 ? w - 1 : 0, L'\0');
    if (w > 0) MultiByteToWideChar(CP_UTF8, 0, argv[3], -1, workspacePath.data(), w);

    WNDCLASSEXW wc{ sizeof(WNDCLASSEXW) };
    wc.lpfnWndProc = dummyProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"DomPaintLiveClient";
    RegisterClassExW(&wc);
    HWND client = CreateWindowExW(WS_EX_TOOLWINDOW, L"DomPaintLiveClient", L"", WS_POPUP,
        0, 0, 900, 700, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!client) { std::printf("FAIL: client window\n"); return 1; }
    ShowWindow(client, SW_SHOWNOACTIVATE);

    // Heap-allocated and never deleted: QuickJS asserts an empty gc list at
    // JS_FreeRuntime, and the mounted bundle's scheduler keeps values alive
    // until process exit. The OS reclaims; the desktop app never frees the
    // runtime mid-session either.
    auto* runtime = new bp::compat::JsCompatRuntime(client, sprite, bundle);
    // Compositor surface verification: the same DOM tree that feeds the
    // overlay must also be publishable as raw BGRA for the injected D3D11 hook.
    const std::filesystem::path surfaceDir = std::filesystem::path(workspacePath) / ".local" / "native";
    runtime->setSurfaceOutputDir(surfaceDir);
    if (!runtime->start()) {
        std::printf("FAIL: runtime start: %ls\n", runtime->error().c_str());
        DestroyWindow(client); CoUninitialize();
        return 1;
    }
    // Pump, then re-invoke the mount with error capture to surface silent
    // render failures.
    pumpFor(std::chrono::milliseconds(1000));
    const bool remounted = runtime->remount();
    std::printf("remount=%d\n", remounted ? 1 : 0);
    std::printf("probe mcglobal: %s\n", runtime->debugRun(
        "(() => typeof MessageChannel + ' qmt=' + typeof queueMicrotask + ' promise=' + typeof Promise)()").c_str());
    std::printf("probe mt: %s\n", runtime->debugRun(
        "(() => { queueMicrotask(() => { globalThis.__mtFired = true; }); return 'queued'; })()").c_str());
    pumpFor(std::chrono::milliseconds(200));
    std::printf("probe mt2: %s\n", runtime->debugRun(
        "(() => 'mtFired=' + (globalThis.__mtFired === true))()").c_str());
    std::printf("probe sched: %s\n", runtime->debugRun(
        "(() => { try { const c = new MessageChannel(); let fired = false; c.port1.onmessage = () => { fired = true; }; c.port2.postMessage(null); return 'fired=' + fired + ' setImmediate=' + typeof setImmediate; } catch (e) { return 'err ' + e.message; } })()").c_str());
    std::printf("probe mc: %s\n", runtime->debugRun(
        "(() => { try { const c = new MessageChannel(); let fired = false; c.port1.onmessage = () => { fired = true; }; c.port2.postMessage(1); return 'mc-ok fired=' + fired; } catch (e) { return 'mc-err ' + e.message; } })()").c_str());
    std::printf("probe store: %s\n", runtime->debugRun(
        "(() => { try { const S = globalThis.__bpStore; if (!S) return 'no store'; return 'title=' + String(S.getTitle()) + ' track=' + String(!!S.track); } catch (e) { return 'err ' + e.message; } })()").c_str());
    std::printf("probe title: %s\n", runtime->debugRun(
        "(() => 'title=' + globalThis.BpSpotifyTitle)()").c_str());
    std::printf("probe subs: %s\n", runtime->debugRun(
        "(() => 'subs=' + (globalThis.__bpSubs || 0))()").c_str());
    std::printf("probe hosts: %s\n", runtime->debugRun(
        "(() => { const out = []; const kids = document.body.childNodes; for (let i = 0; i < kids.length; i++) out.push(kids[i].childNodes.length); return 'hosts=' + kids.length + ' kids=' + out.join(','); })()").c_str());
    pumpFor(std::chrono::milliseconds(3000));
    std::printf("probe hosts after: %s\n", runtime->debugRun(
        "(() => { const out = []; const kids = document.body.childNodes; for (let i = 0; i < kids.length; i++) out.push(kids[i].childNodes.length); return 'hosts=' + kids.length + ' kids=' + out.join(','); })()").c_str());
    std::printf("probe hostDump: %s\n", runtime->debugRun(
        "(() => { try { const body = document.body; const host = body.childNodes[0]; if (!host) return 'no host'; const kids = host.childNodes; let out = []; for (let i = 0; i < kids.length; i++) { const k = kids[i]; out.push(k.nodeType + ':' + (k.tagName || k.nodeName || '?') + ':' + (k.textContent || '').slice(0, 30)); } return out.join('|'); } catch(e) { return 'err ' + e.message; } })()").c_str());

    const bool visible = runtime->domOverlayVisible();
    const int pw = runtime->domOverlayWidth();
    const int ph = runtime->domOverlayHeight();
    std::printf("dom-paint visible=%d width=%d height=%d lastError=%ls\n",
                visible ? 1 : 0, pw, ph, runtime->lastError().c_str());
    // Compositor surface gate: the injected D3D11 hook consumes these files.
    pumpFor(std::chrono::milliseconds(300));
    std::error_code sec;
    const auto bgraSize = std::filesystem::file_size(surfaceDir / "plugin-surface.bgra", sec);
    const bool surfaceOk = !sec && bgraSize > 0;
    std::printf("dom-paint surface=%s bytes=%llu\n", surfaceOk ? "ok" : "missing",
                surfaceOk ? (unsigned long long)bgraSize : 0ULL);
    for (const auto& line : runtime->pluginLog()) std::printf("plugin-log: %s\n", line.c_str());
    const bool pass = visible && pw > 0 && ph > 0 && surfaceOk;
    DestroyWindow(client);
    CoUninitialize();
    std::printf("%s dom-paint-live\n", pass ? "PASS" : "FAIL");
    return pass ? 0 : 1;
}