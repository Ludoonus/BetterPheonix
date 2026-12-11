// Standalone harness: load spotify-panel.dll, call Entry with a stub host.
#include <windows.h>
#include "../../native/plugins/plugin_api.hpp"
#include <cstdio>

int wmain(int argc, wchar_t** argv) {
    if (argc < 2) { std::printf("usage: panel-harness <dll>\n"); return 2; }
    HMODULE mod = LoadLibraryExW(argv[1], nullptr, 0);
    if (!mod) { std::printf("FAIL: LoadLibraryExW %lu\n", GetLastError()); return 1; }
    auto entry = reinterpret_cast<BPHPluginEntryFn>(GetProcAddress(mod, BPH_PLUGIN_ENTRY));
    auto exitFn = reinterpret_cast<BPHPluginExitFn>(GetProcAddress(mod, BPH_PLUGIN_EXIT));
    if (!entry || !exitFn) { std::printf("FAIL: exports missing\n"); return 1; }
    BPHHost host{};
    host.abi = BPH_PLUGIN_ABI;
    host.GetClientWindow = [](void*) -> HWND { return nullptr; };
    host.GetSettingW = [](void*, const wchar_t*, wchar_t*, uint32_t) { return false; };
    host.SetSettingW = [](void*, const wchar_t*, const wchar_t*) { return false; };
    host.LogW = [](void*, const wchar_t*) {};
    BPHManifest manifest{};
    wcscpy(manifest.id, L"spotify-panel");
    wcscpy(manifest.name, L"Spotify Panel");
    wcscpy(manifest.version, L"0.1.0");
    manifest.api = BPH_PLUGIN_ABI;
    manifest.capabilities = 26;
    const bool ok = entry(&host, &manifest);
    std::printf("entry=%d\n", ok);
    if (ok) {
        MSG msg;
        for (int i = 0; i < 30; ++i) {
            while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
            Sleep(100);
        }
        // find the panel window
        struct E { HWND* out; static BOOL CALLBACK p(HWND h, LPARAM lp) {
            auto* self = reinterpret_cast<E*>(lp);
            wchar_t cls[256]; GetClassNameW(h, cls, 256);
            if (wcsstr(cls, L"SpotifyPanel")) { *self->out = h; return FALSE; }
            return TRUE; } };
        HWND found = nullptr; E e{&found};
        EnumWindows(E::p, reinterpret_cast<LPARAM>(&e));
        std::printf("panel window=%p visible=%d\n", found, found ? IsWindowVisible(found) : 0);
        exitFn();
    }
    FreeLibrary(mod);
    return ok ? 0 : 1;
}