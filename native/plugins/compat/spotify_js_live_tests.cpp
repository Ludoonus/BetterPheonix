// SPDX-License-Identifier: Apache-2.0
// Live verification of the shared compatibility adapter against the ORIGINAL
// Vencord spotifyControls bundle: real PluginHost + dummy client window +
// bounded message loop; asserts start, tick, clean stop/cleanup and reports
// CPU-time and working-set deltas honestly. Exit 0 + PASS on stdout is the
// gate; metrics are printed, never faked.
#include "../host.hpp"
#include "js_compat.hpp"
#include "player_frame_test.hpp"
#include <objbase.h>
#include <oleacc.h>
#include <wrl/client.h>
#include <psapi.h>
#include <gdiplus.h>
#include <cstdio>
#include <cstring>
#include <chrono>
#include <stdexcept>
#include <thread>

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "psapi.lib")

namespace {
// Read back the same bitmap passed to UpdateLayeredWindow. Verify icon
// strokes and text in separate columns before retaining the test screenshot.
bool captureMenu(HWND popup, const bp::fs::path& file, COLORREF expected=RGB(36,36,41)) {
    RECT rc{};
    if (!GetClientRect(popup,&rc) || rc.right!=240 || rc.bottom<116 || rc.bottom>260) return false;
    const auto screen = GetDC(nullptr);
    const auto dc = CreateCompatibleDC(screen);
    const auto bitmap = CreateCompatibleBitmap(screen,rc.right,rc.bottom);
    ReleaseDC(nullptr,screen);
    const auto previous = SelectObject(dc,bitmap);
    PatBlt(dc,0,0,rc.right,rc.bottom,BLACKNESS);
    SendMessageW(popup,WM_PRINTCLIENT,reinterpret_cast<WPARAM>(dc),PRF_CLIENT);
    auto ink = [&](int x, int end, int y) {
        int count = 0;
        for (int i=x;i<end;++i) for (int j=y;j<y+30;++j) {
            const auto pixel = GetPixel(dc,i,j);
            if (pixel!=CLR_INVALID && GetGValue(pixel)>110) ++count;
        }
        return count;
    };
    bool ok = GetPixel(dc,120,4)==expected;
    for (int y : {10,45}) if (ink(15,39,y)<15 || ink(45,222,y)<60) ok=false;
    SelectObject(dc,previous);
    CLSID encoder{};
    if (SUCCEEDED(CLSIDFromString(L"{557CF406-1A04-11D3-9A73-0000F81EF32E}",&encoder))) {
        Gdiplus::Bitmap image(bitmap,nullptr);
        if (image.Save(file.c_str(),&encoder,nullptr)!=Gdiplus::Ok) ok=false;
    } else ok=false;
    DeleteObject(bitmap);
    DeleteDC(dc);
    return ok;
}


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
    if (argc == 4) {
        const auto source = bp::fs::path(argv[3]);
        try {
            if (host.installScript(source) != pluginId) throw std::runtime_error("Wrong plugin ID");
            const auto installed = host.scan();
            if (installed.size() != 1 || installed.front().enabled || !installed.front().available ||
                !installed.front().singleFile) throw std::runtime_error("Import must leave one disabled package");
            const auto backup = host.archiveScript(pluginId);
            if (!host.scan().empty() || host.installScript(backup) != pluginId)
                throw std::runtime_error("Remove or Undo failed");
            std::puts("PASS local-source-install disabled remove undo");
        } catch (const std::exception& e) {
            std::printf("FAIL source import: %s\n", e.what());
            DestroyWindow(client); CoUninitialize();
            return 1;
        }
    }
    bool found = false;
    for (const auto& p : host.scan()) if (p.id == pluginId) found = true;
    if (!found) { std::printf("FAIL: plugin not scanned\n"); return 1; }

    const auto memBaseline = workingSetKb();
    const bool enabled = host.setEnabled(pluginId, true);
    if (pluginId == L"spotify-crack-js" || pluginId == L"SpotifyCrack") {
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
            track: { id: "test-track", name: "Night Drive", artists: [{ name: "Mina" }], duration: 180000,
                album: { name: "Echo", image: { url: "local:cover" } } } };
        host.dispatch(state);
        if (host.name !== "SpotifyControls" || document.body.childNodes[0].slot !== "accountPanel" ||
            find("vc-spotify-song-title")?.textContent !== "Night Drive" ||
            icons() !== "shuffle,previous,pause,next,repeat" ||
            nodes().filter(n => n.tagName === "PATH" && n.props.d?.length > 30).length !== 5 ||
            !nodes().some(n => n.props?.type === "range" && n.props.value === 12000 && n.props.max === 180000))
            return "missing original controls";
        globalThis.fixture = { host, state, click, find, icons, actions, nodes };
        return true;
    })())JS");
    if (contract != "true") {
        std::printf("FAIL original component: %.220s\n", contract.c_str());
        host.stopAll(); DestroyWindow(client); CoUninitialize();
        return 1;
    }
    runtime->tick();
    if (!bp::test::checkPlayerFrame(*runtime, false) ||
        !bp::test::clickPanel(*runtime, client, 160, 127)) {
        std::puts("FAIL original component native pixels or input");
        host.stopAll(); DestroyWindow(client); CoUninitialize();
        return 1;
    }
    const auto titleProbe = [&]() -> bool {
        const auto panel=bp::test::panelFor(client);
        if (!panel) return false;
        for (const auto& [y,label] : {std::pair{16,L"Night Drive"},std::pair{34,L"Mina"},std::pair{50,L"Echo"}}) {
            SendMessageW(panel,WM_MOUSEMOVE,0,MAKELPARAM(78,y));
            runtime->tick();
            if (bp::test::tooltipFor(panel) || !bp::test::pumpPanel(*runtime,530)) return false;
            runtime->tick();
            const auto title=bp::test::tooltipFor(panel);
            if (!bp::test::checkTooltip(title,label)) {
                std::printf("FAIL tooltip title at y=%d\n",y);
                return false;
            }
            SendMessageW(panel,WM_MOUSELEAVE,0,0);
            runtime->tick();
            if (IsWindow(title)) return false;
        }
        return true;
    };
    if (!titleProbe()) {
        std::puts("FAIL original title hover");
        host.stopAll(); DestroyWindow(client); CoUninitialize();
        return 1;
    }
    std::puts("PASS original title tooltips track artist album delay pixels leave");
    const auto keyboardProbe = [&]() -> const char* {
        const auto panel = runtime->keyboardPanel();
        if (!panel || panel!=bp::test::panelFor(client)) return "missing panel";
        Microsoft::WRL::ComPtr<IAccessible> reader;
        if (FAILED(AccessibleObjectFromWindow(panel,static_cast<DWORD>(OBJID_CLIENT),IID_PPV_ARGS(&reader)))) return "MSAA provider";
        long count{};
        if (FAILED(reader->get_accChildCount(&count)) || count<7 || count>24) return "control count";
        long pause=0, ranges=0;
        for (long i=1;i<=count;++i) {
            VARIANT child{},role{};
            child.vt=VT_I4; child.lVal=i;
            if (FAILED(reader->get_accRole(child,&role)) || role.vt!=VT_I4) return "role";
            BSTR label{};
            reader->get_accName(child,&label);
            const std::wstring name=label?label:L"";
            SysFreeString(label);
            if (role.lVal==ROLE_SYSTEM_SLIDER) {
                BSTR value{};
                reader->get_accValue(child,&value);
                if (value && *value) ++ranges;
                SysFreeString(value);
            }
            if (name!=L"pause") continue;
            if (role.lVal!=ROLE_SYSTEM_PUSHBUTTON) return "pause role";
            pause=i;
            long x{},y{},w{},h{};
            POINT pt{160,127};
            if (!ClientToScreen(panel,&pt) || reader->accLocation(&x,&y,&w,&h,child)!=S_OK ||
                pt.x<x || pt.y<y || pt.x>=x+w || pt.y>=y+h) return "accessible bounds";
            VARIANT picked{};
            if (reader->accHitTest(pt.x,pt.y,&picked)!=S_OK || picked.vt!=VT_I4 || picked.lVal!=i)
                return "accessible hit";
        }
        if (!pause || ranges!=1) return "SVG name or timeline value";
        // Deliver only to the test layer. Keep the offscreen fixture passive.
        SendMessageW(panel,WM_SETFOCUS,0,0);
        runtime->tick();
        if (runtime->debugRun("document.activeElement?.props?.alt")!="Album Image") return "initial focus";
        SendMessageW(panel,WM_KEYDOWN,VK_APPS,0);
        runtime->tick();
        HWND popup=bp::test::popupFor(panel);
        if (!popup) return "keyboard menu";
        SendMessageW(popup,WM_KEYDOWN,VK_ESCAPE,0);
        runtime->tick();
        if (IsWindow(popup)) return "keyboard dismiss";
        for (long i=1;i<pause;++i) SendMessageW(panel,WM_KEYDOWN,VK_TAB,0);
        runtime->tick();
        if (runtime->debugRun("document.activeElement?.firstChild?.props?.['aria-label']")!="pause") return "tab order";
        SendMessageW(panel,WM_KEYDOWN,VK_RETURN,0);
        SendMessageW(panel,WM_KEYDOWN,VK_RETURN,1LL<<30);
        runtime->tick();
        if (runtime->debugRun("JSON.stringify(fixture.actions)")!="[[\"pause\",0],[\"pause\",0]]") return "repeat";
        runtime->debugRun("fixture.actions.pop()");
        SendMessageW(panel,WM_KEYDOWN,VK_ESCAPE,0);
        runtime->tick();
        if (runtime->debugRun("document.activeElement===document.body")!="true") return "escape";
        return nullptr;
    };
    if (const auto* failure=keyboardProbe()) {
        std::printf("FAIL original keyboard: %s\n",failure);
        host.stopAll(); DestroyWindow(client); CoUninitialize(); return 1;
    }
    std::puts("PASS original keyboard SVG names MSAA bounds timeline menu Tab Enter repeat Escape");
    // Mutating a runtime stylesheet must change the native pixels without
    // replacing the component, changing its SVG path, or rebuilding a bundle.
    const auto css = runtime->debugRun(R"JS((() => {
        const style = document.createElement("style");
        style.textContent = ".vc-spotify-button-icon { color: #ff00ee }";
        document.head.appendChild(style);
        globalThis.fixture.style = style;
        return true;
    })())JS");
    std::vector<uint8_t> tinted;
    int width = 0, height = 0, accents = 0;
    if (css == "true" && runtime->paintCompositorSurface(tinted, width, height) &&
        width == 320 && height == 155 && tinted.size() == 320u*155*4) {
        for (int y = 115; y < 139; ++y) for (int x = 148; x < 172; ++x) {
            const auto p = &tinted[4*(320*y+x)];
            if (p[2] > 200 && p[1] < 40 && p[0] > 190) ++accents;
        }
    }
    if (accents < 25) {
        std::puts("FAIL CSS edit did not recolor the original pause paths");
        host.stopAll(); DestroyWindow(client); CoUninitialize();
        return 1;
    }
    // A user stylesheet can target one original SVG without changing the
    // plugin document, its callbacks, its neighbors, or the native window.
    const auto baseline=tinted;
    const HWND originalPanel=runtime->keyboardPanel();
    host.setPanelCss(R"CSS(:root{--TestInk:#18db82;}
        [aria-label="pause"]{color:var(--missing,var(--TestInk,#ff0000))!important;}
        #vc-spotify-player .vc-spotify-button-icon{color:#ff00ee;})CSS");
    runtime->tick();
    const auto verifyOverride=[&] {
        if (!runtime->paintCompositorSurface(tinted,width,height) || width!=320 || height!=155 ||
            tinted.size()!=baseline.size() || !originalPanel || originalPanel!=runtime->keyboardPanel()) return false;
        int green=0;
        for (int y=115;y<139;++y) for (int x=0;x<320;++x) {
            const int offset=4*(320*y+x);
            const auto* p=tinted.data()+offset;
            if (x<148 || x>=172) {
                if (std::memcmp(p,baseline.data()+offset,4)!=0) return false;
            } else if (p[1]>190 && p[2]<45 && p[0]<155) ++green;
        }
        return green>=25;
    };
    if (!verifyOverride()) {
        std::puts("FAIL Quick CSS SVG scope, priority or custom property"); return 1;
    }
    host.setPanelCss("");
    runtime->tick();
    if (!runtime->paintCompositorSurface(tinted,width,height) || tinted!=baseline ||
        runtime->debugRun("fixture.style.textContent")!=".vc-spotify-button-icon { color: #ff00ee }") {
        std::puts("FAIL Quick CSS removal or plugin stylesheet mutation"); return 1;
    }
    std::puts("PASS original SVG Quick CSS scoped pixels important nested fallback clear");
    const auto hoverFrame = [&] {
        runtime->tick();
        HWND layer = bp::test::panelFor(client);
        const auto heightOf = [&] {
            RECT rect{};
            return GetWindowRect(layer,&rect) ? rect.bottom-rect.top : 0L;
        };
        if (!layer || heightOf()!=123) return false;
        POINT point{270,64};
        if (!ClientToScreen(layer,&point) ||
            SendMessageW(layer,WM_NCHITTEST,0,MAKELPARAM(point.x,point.y))!=HTCLIENT) return false;
        const auto before=runtime->framesRendered();
        SendMessageW(layer,WM_MOUSEMOVE,0,MAKELPARAM(270,64));
        runtime->tick();
        const bool animate=bp::test::motionEnabled();
        if (heightOf()!=(animate ? 123 : 155)) return false;
        if (!bp::test::pumpPanel(*runtime,75)) return false;
        const auto middle=heightOf();
        if (animate && !(middle>123 && middle<155)) return false;
        if (!bp::test::pumpPanel(*runtime,200) || layer!=bp::test::panelFor(client) ||
            heightOf()!=155 || !bp::test::checkPlayerFrame(*runtime,false)) return false;
        const auto frames=runtime->framesRendered()-before;
        if (animate && frames<3) return false;
        SendMessageW(layer,WM_MOUSELEAVE,0,0);
        runtime->tick();
        if (!bp::test::pumpPanel(*runtime,275) || layer!=bp::test::panelFor(client) || heightOf()!=123) return false;
        std::printf("PASS original CSS timed reveal reduced=%d heights=123,%ld,155,123 frames=%llu\n",
                    animate ? 0 : 1, middle, frames);
        return true;
    };
    // Drive the same settings entry point as the desktop worker. No player
    // behavior is simulated here: the upstream callback chooses the route.
    const auto options = host.editSettings(pluginId, {});
    const auto edit = [&](const char* key, bool value) {
        const auto request = std::string("{\"key\":\"") + key + "\",\"input\":\"" + (value ? "true" : "false") + "\"}";
        return host.editSettings(pluginId, request).find("\"error\":\"\"") != std::string::npos;
    };
    if (options.find("previousButtonRestartsTrack") == std::string::npos ||
        !edit("hoverControls", true) ||
        runtime->debugRun("document.head.childNodes.some(n => n.textContent.includes('transition-property: height'))") != "true" ||
        !hoverFrame() ||
        !edit("hoverControls", false) ||
        runtime->debugRun("document.head.childNodes.some(n => n.textContent.includes('transition-property: height'))") != "false" ||
        !edit("previousButtonRestartsTrack", false) ||
        runtime->debugRun("fixture.click('previous'); JSON.stringify(fixture.actions.pop())") != "[\"previous\",0]" ||
        !edit("previousButtonRestartsTrack", true)) {
        std::printf("FAIL plugin-defined settings or callback: %.160s\n", options.c_str());
        host.stopAll(); DestroyWindow(client); CoUninitialize();
        return 1;
    }
    std::puts("PASS original settings change managed CSS, native hover size, pixels and previous action");
    // Exercise the real Slider subclass and unchanged CSS. The Windows
    // pointer leaves the track vertically while the drag is captured.
    const auto slider = [&]() -> const char* {
        runtime->tick();
        const HWND layer = bp::test::panelFor(client);
        if (!layer) return "layer";
        const auto pixelCount = [&](int left, int right, int top, int bottom, int rgb) {
            std::vector<uint8_t> image;
            int w{},h{},count{};
            if (!runtime->paintCompositorSurface(image,w,h) || w!=320 || h!=155) return -1;
            for (int y=top;y<bottom;++y) for (int x=left;x<right;++x) {
                const auto* p = &image[4*(y*w+x)];
                if ((p[2]*65536+p[1]*256+p[0])==rgb && p[3]==255) ++count;
            }
            return count;
        };
        if (pixelCount(16,155,76,84,0x1db954)!=0) return "unexpected resting fill";
        SendMessageW(layer,WM_MOUSEMOVE,0,MAKELPARAM(86,80));
        runtime->tick();
        // Finish the hover fade before starting a continuous drag. Waiting
        // during the drag would intentionally fire the plugin debounce.
        if (!bp::test::pumpPanel(*runtime,155)) return "hover timer";
        SendMessageW(layer,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(86,80));
        for (int x=90;x<=160;x++)
            SendMessageW(layer,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(x,80));
        runtime->tick();
        if (runtime->debugRun("fixture.nodes().find(n=>n.props?.type==='range').props.value")!="90000")
            return "intermediate value";
        if (pixelCount(20,145,76,84,0x1db954)<120) return "hover stylesheet";
        if (pixelCount(152,168,71,89,0xf2f3f5)<150) return "visible thumb";
        if (runtime->debugRun("fixture.style.textContent += ' #vc-spotify-player { --spotify: #b510da; }'; true")!="true" ||
            pixelCount(20,145,76,84,0xb510da)<120) return "theme override";
        SendMessageW(layer,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(234,105));
        SendMessageW(layer,WM_LBUTTONUP,0,MAKELPARAM(234,105));
        runtime->tick();
        Sleep(140);
        runtime->tick();
        if (runtime->debugRun("JSON.stringify(fixture.actions.pop())")!="[\"seek\",135000]") return "final seek";
        if (runtime->debugRun("fixture.host.dispatch(fixture.state);true")!="true") return "session readback";
        SendMessageW(layer,WM_MOUSELEAVE,0,0);
        runtime->tick();
        if (pixelCount(20,145,76,84,0xb510da)!=0) return "hover cleanup";
        return nullptr;
    };
    if (const auto* failure = slider()) {
        std::printf("FAIL native slider: %s\n",failure);
        host.stopAll(); DestroyWindow(client); CoUninitialize(); return 1;
    }
    std::puts("PASS original slider CSS hover thumb override captured-drag seek");
    const auto menus = [&]() -> const char* {
        // Route requests to test-owned collectors, preserving the plugin's
        // original callbacks without changing the user's clipboard or apps.
        if (runtime->debugRun(R"JS((() => {
            if (BetterPhoenixUI.copy("denied") || BetterPhoenixUI.open("https://example.invalid")) return false;
            const output = fixture.output = [];
            BetterPhoenixUI.copy = s => { output.push(s); return true; };
            BetterPhoenixUI.open = s => { output.push(s); return true; };
            fixture.menu = () => fixture.nodes(document.popup);
            return true;
        })())JS") != "true") return "desktop action guard";
        runtime->tick();
        HWND popup = bp::test::openMenu(*runtime,client,104,21);
        if (!popup) return "song menu window";
        host.setPanelCss(".bp-menu{background-color:#162650;}");
        runtime->tick();
        if (popup!=bp::test::popupFor(runtime->keyboardPanel()) ||
            !captureMenu(popup,workspace / L"quick-css-menu.png",RGB(22,38,80))) return "menu Quick CSS";
        host.setPanelCss("");
        runtime->tick();
        if (!captureMenu(popup, workspace / L"song-menu.png")) return "song pixels";
        if (runtime->debugRun("fixture.menu().filter(n=>n.tagName==='SVG').length") != "3" ||
            runtime->debugRun("fixture.menu().some(n=>n.textContent==='Copy Song Link')") != "true")
            return "song menu icons or labels";
        SendMessageW(popup,WM_KEYDOWN,VK_DOWN,0);
        SendMessageW(popup,WM_KEYDOWN,VK_RETURN,0);
        runtime->tick();
        if (IsWindow(popup) || runtime->debugRun("fixture.output.pop()") != "Night Drive") return "copy song name";
        popup = bp::test::openMenu(*runtime,client,104,21);
        if (!popup) return "reopen";
        bp::test::chooseMenuItem(*runtime,popup,100,57);
        if (IsWindow(popup) || runtime->debugRun("fixture.output.pop()") != "https://open.spotify.com/track/test-track")
            return "copy link";
        popup = bp::test::openMenu(*runtime,client,104,21);
        if (!popup) return "open link";
        bp::test::chooseMenuItem(*runtime,popup,100,94);
        if (IsWindow(popup) || runtime->debugRun("fixture.output.pop()") != "https://open.spotify.com/track/test-track")
            return "open URL";
        if (!edit("useSpotifyUris", true)) return "URI setting";
        popup = bp::test::openMenu(*runtime,client,104,21);
        if (!popup) return "open URI";
        bp::test::chooseMenuItem(*runtime,popup,100,94);
        if (runtime->debugRun("fixture.output.pop()") != "spotify:track:test-track" ||
            !edit("useSpotifyUris", false)) return "original URI preference";
        popup = bp::test::openMenu(*runtime,client,28,26);
        if (!popup || runtime->debugRun("fixture.menu().some(n=>n.id==='spotify-volume')") != "true") return "album menu";
        RECT bounds{};
        if (!GetWindowRect(popup,&bounds) || bounds.right-bounds.left!=240 || bounds.bottom-bounds.top<132)
            return "album dimensions";
        if (!captureMenu(popup, workspace / L"album-menu.png")) return "album pixels";
        bp::test::chooseMenuItem(*runtime,popup,120,116);
        Sleep(130);
        runtime->tick();
        if (runtime->debugRun("JSON.stringify(fixture.actions.pop())") != "[\"volume\",50]") return "volume";
        SendMessageW(popup,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(120,116));
        SendMessageW(popup,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(171,116));
        runtime->tick();
        SendMessageW(popup,WM_LBUTTONUP,0,MAKELPARAM(171,160));
        Sleep(130);
        runtime->tick();
        if (runtime->debugRun("JSON.stringify(fixture.actions.pop())") != "[\"volume\",75]") return "drag";
        SendMessageW(popup,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(171,116));
        SendMessageW(popup,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(70,121));
        ReleaseCapture();
        runtime->tick();
        Sleep(130);
        runtime->tick();
        if (const auto remaining=runtime->debugRun("JSON.stringify(fixture.actions)"); remaining!="[[\"pause\",0]]") {
            std::printf("FAIL unexpected actions: %.160s\n", remaining.c_str());
            return "canceled drag";
        }
        SendMessageW(popup,WM_KEYDOWN,VK_ESCAPE,0);
        runtime->tick();
        if (IsWindow(popup) || runtime->debugRun("typeof document.popup") != "undefined") return "cancel";
        return nullptr;
    };
    if (const auto* failure = menus()) {
        std::printf("FAIL original context menu: %s\n",failure);
        host.stopAll(); DestroyWindow(client); CoUninitialize(); return 1;
    }
    std::puts("PASS original context menus mouse keyboard icons labels copy link volume escape");
    const auto events = runtime->debugRun(R"JS((() => {
        const {host, state, click, find, icons, actions, nodes} = globalThis.fixture;
        document.head.removeChild(globalThis.fixture.style);
        delete globalThis.fixture;
        click("previous"); click("next"); click("repeat"); click("shuffle");
        host.dispatch({ ...state, isPlaying: false, actual_repeat: "track", shuffle: true });
        if (icons() !== "shuffle,previous,play,next,repeat" ||
            !nodes().some(n => n.className?.includes("vc-spotify-shuffle-on"))) return "state update failed";
        click("play");
        if (JSON.stringify(actions) !== '[["pause",0],["seek",0],["next",0],["repeat",1],["shuffle",1],["play",0]]')
            return "callback request mismatch "+JSON.stringify(actions);
        if (!host.event(find("vc-spotify-album-image"), "onClick", {}) || !find("vc-spotify-album-expanded-wrapper"))
            return "original cover click failed";
        host.dispatch({ ...state, track: null, device: null });
        return !find("vc-spotify-player") && document.head.childNodes.some(n => n.textContent.includes("#vc-spotify-player {"));
    })())JS");
    if (events != "true") {
        std::printf("FAIL original component events: %.220s\n", events.c_str());
        host.stopAll(); DestroyWindow(client); CoUninitialize();
        return 1;
    }
    runtime->tick();
    if (bp::test::panelFor(client)) {
        std::puts("FAIL player layer survived retirement");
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

    std::printf("PASS spotify-js-live original-tree css svg events retirement pixels native-input cpu_ms=%llu mem_baseline_kb=%llu mem_after_start_kb=%llu "
                "mem_steady_kb=%llu mem_after_stop_kb=%llu (single-instant working-set samples)\n",
        cpuAfter - cpuBefore, memBaseline, memAfterStart, memSteady, memAfterStop);
    return 0;
}