// SPDX-License-Identifier: Apache-2.0
// Fake-window integration only. The builder independently checks both frames.
#include "js_compat.hpp"
#include <objbase.h>
#include <cstdio>
#include <filesystem>
#include <string>

namespace fs = std::filesystem;

static bool run(HWND client, const fs::path& root, const wchar_t* script, const wchar_t* sprite) {
    const auto channel = root / "channel";
    if (!fs::create_directory(channel)) return false;
    bp::compat::JsCompatRuntime runtime(client, sprite, script);
    runtime.setSurfaceOutputDir(channel);
    if (!runtime.start()) {
        std::printf("start failed: %ls\n", runtime.error().c_str());
        return false;
    }
    if (!runtime.invokeLifecycle("start")) return false;
    HWND current = nullptr;
    runtime.setClientWindowResolver([&current] { return current; });
    runtime.tick(); // disconnected
    current = client;
    runtime.tick(); // hidden
    if (!fs::is_empty(channel) || runtime.debugRun("state.calls") != "0") return false;
    Sleep(5); // The fixture schedules two 1 ms timers while hidden.
    ShowWindow(client, SW_SHOWNOACTIVATE);
    for (int frame = 1; frame <= 2; ++frame) {
        runtime.tick();
        if (frame == 1) {
            ShowWindow(client, SW_HIDE);
            runtime.tick();
            if (runtime.debugRun("state.nested") != "0") return false;
            ShowWindow(client, SW_SHOWNOACTIVATE);
        }
        for (const auto* suffix : { ".json", ".bgra" }) {
            fs::copy_file(channel / (std::string("plugin-surface") + suffix),
                          root / ("frame-" + std::to_string(frame) + suffix));
        }
    }
    runtime.tick();
    const auto result = runtime.debugRun("JSON.stringify([state.calls,state.nested,state.cancelled,state.a,state.b,"
        "state.animation.length,state.animation[1],state.animation[0]>=0,state.animation[2]>=state.animation[0]])");
    if (result != "[1,64,0,11,23,3,7,true,true]") {
        std::printf("callback mismatch: %s\n", result.c_str());
        return false;
    }
    if (!runtime.invokeLifecycle("stop") || runtime.debugRun("state.stopped") != "true") return false;
    runtime.stop();
    return fs::is_empty(channel);
}

int wmain(int argc, wchar_t** argv) {
    if (argc != 4) return 2;
    // Only an exclusively created sibling of this test binary is writable.
    // A project root, existing directory, junction or stale workspace is invalid.
    std::error_code ec;
    const auto exe = fs::canonical(argv[0], ec);
    const fs::path root(argv[3]);
    if (ec || root.parent_path() != exe.parent_path() ||
        !root.filename().wstring().starts_with(L"bp-probe-") ||
        !fs::create_directory(root, ec)) return 2;
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 1;
    HWND client = CreateWindowExW(WS_EX_TOOLWINDOW, L"STATIC", L"", WS_POPUP,
        -30000, -30000, 900, 700, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    bool passed = false;
    try {
        passed = client && run(client, root, argv[1], argv[2]);
    } catch (const std::exception& error) {
        std::printf("surface probe failed: %s\n", error.what());
    }
    if (client) DestroyWindow(client);
    CoUninitialize();
    std::printf("%s isolated plugin surface and teardown\n", passed ? "PASS" : "FAIL");
    return passed ? 0 : 1;
}
