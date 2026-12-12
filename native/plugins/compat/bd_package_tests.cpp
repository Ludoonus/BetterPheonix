// SPDX-License-Identifier: Apache-2.0
// Gate for the shared BD/Vencord package contract: a manifest.json + index.js
// package is discovered generically, the shared runtime provides console /
// timers / localStorage on the message-queue tick, and unsupported contracts
// (BdApi) fail with an actionable error. A retained original TypeScript source
// (Vencord oneko wrapper) must fail honestly, never silently.
#include "../host.hpp"
#include "js_compat.hpp"
#include "player_frame_test.hpp"
#include <objbase.h>
#include <winsqlite/winsqlite3.h>
#pragma comment(lib, "winsqlite3.lib")
#include <oleacc.h>
#include <wrl/client.h>
#include <cstdio>
#include <fstream>
#include <chrono>
#include <thread>
#include <set>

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
        // Repeated input frames cannot advance a debounce deadline.
        probe.debugRun("globalThis.timerResult = 0; setTimeout(()=>timerResult++,200)");
        const auto then = std::chrono::steady_clock::now();
        for (int frame=0;frame<12;++frame) probe.tick();
        if (std::chrono::steady_clock::now()-then<std::chrono::milliseconds(170) &&
            probe.debugRun("timerResult")!="0") { std::puts("FAIL input advanced clock"); return 1; }
        pumpFor(std::chrono::milliseconds(350));
        if (probe.debugRun("timerResult")!="1") { std::puts("FAIL elapsed timer"); return 1; }
        std::puts("PASS elapsed timer independent of input frames");
        if (probe.takeNotice() != L"Ready") return 1;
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
        bool hasDataStore = false, hasDelete = false, hasNotice = false;
        for (const auto& line : log) {
            if (line.find("log: datastore:7") != std::string::npos) hasDataStore = true;
            if (line.find("log: after-delete:undefined") != std::string::npos) hasDelete = true;
            if (line.find("log: ui:accepted") != std::string::npos) hasNotice = true;
        }
        if (!hasDataStore) { std::printf("FAIL: BdApi.DataStore.set/get not observed\n"); return 1; }
        if (!hasDelete) { std::printf("FAIL: BdApi.DataStore.delete not observed\n"); return 1; }
        if (!hasNotice) { std::printf("FAIL: BdApi.UI.showToast did not run\n"); return 1; }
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

    if (argc>=4) {
        // Exercise the SDK example verbatim, including the styles it requires
        // from disk. Read a native background pixel and send a window click.
        bp::PluginHost counter(workspace,client);
        ShowWindow(client,SW_SHOWNOACTIVATE);
        counter.setClientWindowResolver([client]{return client;});
        const auto id=counter.installScript(bp::fs::path(argv[3]));
        counter.scan();
        if (!counter.setEnabled(id,true)) {
            std::printf("FAIL counter start %ls\n",counter.status(id).c_str()); return 1;
        }
        const auto script=[&]() -> bp::compat::JsCompatRuntime* {
            for (const auto& p : counter.scan())
                if (p.id==id && p.running) return static_cast<bp::compat::JsCompatRuntime*>(p.jsRuntime);
            return nullptr;
        };
        auto* runtime=script();
        if (!runtime) return 1;
        runtime->tick();
        std::vector<uint8_t> frame;
        int width{},height{};
        if (!runtime->paintCompositorSurface(frame,width,height) || width!=320 || height!=38 ||
            frame[4*(320*15+270)]!=0x4b ||
            runtime->debugRun("document.body.firstChild.textContent")!="0 clicks" ||
            !bp::test::clickPanel(*runtime,client,36,19) ||
            runtime->debugRun("document.body.firstChild.textContent")!="1 click" ||
            counter.takeNotice().find(L"1 click")==std::wstring::npos) {
            std::printf("FAIL folder example view or click %dx%d %ls\n",width,height,runtime->lastError().c_str());
            return 1;
        }
        if (!counter.reload(id) || !(runtime=script()) ||
            runtime->debugRun("document.body.firstChild.textContent")!="1 click" ||
            !counter.setEnabled(id,false) || bp::test::panelFor(client)) {
            std::puts("FAIL folder example reload or stop"); return 1;
        }
        ShowWindow(client,SW_HIDE);
        std::puts("PASS folder example original CSS pixels click notice persisted count cleanup");
    }

    // A real directory with a nested cycle, multiple aliases for the same
    // module, a JSON dependency and a CSS import. No source transformation.
    {
        namespace fs=bp::fs;
        const auto root=workspace / L"folder source";
        const auto installed=workspace / L"plugins" / root.filename();
        fs::create_directories(root / L"lib");
        std::ofstream(root/L"manifest.json") << R"({"meta":{"name":"nested"},"name":"FolderTest","version":"2","author":"Fixture"})";
        std::ofstream(root/L"index.js") << R"JS(
            const api=require("./lib");
            const css=require("./ui.css");
            if (api!==require("./lib/index.js") || api.flag!==42 || !api.cycle ||
                require.resolve("./lib/info")!=="lib/info.json" || css.trim()!==".test{color:#bee}")
                throw Error("module resolution or caching failed");
            for (const request of ["../other","./lib/../../other","node:fs","./missing","./.hidden","./node_modules/test"]) {
                let rejected=false;
                try { require(request); } catch { rejected=true; }
                if (!rejected) throw Error("unexpected module "+request);
            }
            module.exports=class {
                start() {
                    const n=Number(localStorage.getItem("runs")||0)+1;
                    localStorage.setItem("runs",String(n));
                    BdApi.UI.showToast("module run "+n);
                }
                stop() {}
            };
        )JS";
        std::ofstream(root/L"lib/index.js") << R"JS(
            exports.first=true;
            exports.cycle=require("../cycle").seen;
            exports.flag=require("./info").answer;
        )JS";
        std::ofstream(root/L"cycle.cjs") << "exports.seen=require('./lib').first;";
        std::ofstream(root/L"lib/info.json") << R"({"answer":42})";
        std::ofstream(root/L"ui.css") << ".test{color:#bee}";
        std::ofstream(root/L".hidden.js") << "module.exports=1";
        std::ofstream(root/L"LICENSE") << "Test license";
        fs::create_directories(root/L"node_modules");
        std::ofstream(root/L"node_modules/test.js") << "module.exports=1";
        bp::PluginHost app(workspace,client);
        const auto id=app.installScript(root/L"manifest.json");
        auto disabled=[&] {
            for (const auto& p : app.scan()) if (p.id==id)
                return p.removable() && p.folderPackage && p.version==L"2" && p.author==L"Fixture" && !p.enabled && !p.running;
            return false;
        };
        const auto rejected=[&](const fs::path& source) {
            try { app.installScript(source); } catch (const std::exception&) { return true; }
            return false;
        };
        if (id!=L"FolderTest" || !disabled() || !rejected(root/L"index.js") || fs::exists(installed/L".hidden.js") ||
            fs::exists(installed/L"node_modules") || !fs::is_regular_file(installed/L"LICENSE")) {
            std::puts("FAIL folder installation or duplicate"); return 1;
        }
        std::ofstream(root/L"lib/index.js") << "throw Error('read external copy')";
        if (!app.setEnabled(id,true) || app.takeNotice().find(L"module run 1")==std::wstring::npos ||
            !app.reload(id) || app.takeNotice().find(L"module run 2")==std::wstring::npos) {
            std::printf("FAIL folder activation or reload %ls\n",app.status(id).c_str()); return 1;
        }
        std::ofstream(installed/L".workbench") << "private edit";
        const auto backup=app.archiveScript(id);
        if (fs::exists(installed) || !fs::is_regular_file(backup/L"lib/info.json")) return 1;
        fs::create_directory(installed);
        std::ofstream(installed/L"keep.txt") << "untouched";
        bool refused=false;
        try { app.installScript(backup,true); } catch (const std::exception&) { refused=true; }
        if (!refused || !fs::exists(backup) || fs::file_size(installed/L"keep.txt")!=9) return 1;
        fs::rename(installed,workspace/L"other folder");
        if (app.installScript(backup,true)!=id || fs::exists(backup) || fs::file_size(installed/L".workbench")!=12 ||
            !disabled() || !app.setEnabled(id,true) ||
            app.takeNotice().find(L"module run 3")==std::wstring::npos || !app.setEnabled(id,false)) {
            std::puts("FAIL folder restore or settings"); return 1;
        }
        const auto invalid=workspace/L"bad folder";
        fs::create_directory(invalid);
        std::ofstream(invalid/L"index.js") << "throw Error('never execute during import')";
        for (const char* json : {"{",R"({"id":"Test","runtime":"js","entry":"../other.js"})",
                R"({"id":"Test","runtime":"js","entry":"index.js","api":88})",
                R"({"id":"Test","runtime":"dll","entry":"index.js"})",
                R"({"id":"Test","runtime":"js","entry":"index.js","capabilities":999})"}) {
            std::ofstream(invalid/L"plugin.json") << json;
            if (!rejected(invalid) || fs::exists(workspace/L"plugins"/invalid.filename())) {
                std::puts("FAIL invalid package was installed"); return 1;
            }
        }
        std::ofstream(invalid/L"plugin.json") << R"({"id":"syntax","runtime":"js","entry":"index.js"})";
        std::ofstream(invalid/L"index.js") << "module.exports = {";
        if (!rejected(invalid) || fs::exists(workspace/L"plugins"/invalid.filename())) return 1;
        std::ofstream(invalid/L"index.js") << "throw Error('only on enable')";
        std::ofstream(invalid/L"oversize.js") << " ";
        fs::resize_file(invalid/L"oversize.js",8u*1024*1024+1);
        if (!rejected(invalid) || fs::exists(workspace/L"plugins"/invalid.filename())) return 1;
        fs::rename(invalid/L"oversize.js",workspace/L"oversize.js");
        std::ofstream(invalid/L"unsupported.exe") << "plain text";
        if (!rejected(invalid) || fs::exists(workspace/L"plugins"/invalid.filename())) return 1;
        fs::rename(invalid/L"unsupported.exe",workspace/L"invalid-file.txt");
        const auto pending=app.installScript(invalid/L"plugin.json");
        app.scan();
        if (pending!=L"syntax" || app.setEnabled(pending,true) ||
            app.status(pending).find(L"only on enable")==std::wstring::npos) return 1;
        app.archiveScript(pending);
        std::puts("PASS folder modules cache cycles JSON CSS disabled local copy limits reload archive undo");
    }

    // Import a package unrelated to any built-in. Its top-level code would
    // throw if the installer tried to evaluate it in the compiler realm.
    {
        const auto root = workspace / L"source-sample";
        bp::fs::create_directories(root / L"library");
        const auto entry = root / L"index.ts";
        bp::PluginHost imported(workspace, client);
        std::ofstream(root / L"library" / L"message.ts") << "export const value: number = 42;";
        std::ofstream(entry) << R"TS(
            import definePlugin from "@utils/types";
            import { value } from "./library/message";
            import { isPluginEnabled } from "@api/PluginManager";
            if (!isPluginEnabled("SourceSample") || isPluginEnabled("Absent")) throw Error("Registry unavailable");
            if (!globalThis.document) throw Error("Importer ran the plugin");
            export default definePlugin({
                name: "SourceSample",
                PanelWrapper() { throw Error("No placement declared"); },
                start() { globalThis.localValue = value; },
                stop() { delete globalThis.localValue; }
            });
        )TS";
        const auto id = imported.installScript(root);
        if (id != L"SourceSample") return 1;
        bool duplicate = false;
        try { imported.installScript(entry); } catch (const std::exception&) { duplicate = true; }
        if (!duplicate) return 1;
        std::ofstream(root / L"library" / L"message.ts") << "throw Error('Unexpected external read');";
        imported.scan();
        if (!imported.setEnabled(id, true)) return 1;
        bp::compat::JsCompatRuntime* script = nullptr;
        for (const auto& plugin : imported.scan()) if (plugin.id == id && plugin.running)
            script = static_cast<bp::compat::JsCompatRuntime*>(plugin.jsRuntime);
        if (!script || script->debugRun("localValue") != "42" ||
            script->debugRun("typeof BetterPhoenixMedia") != "undefined") return 1;
        imported.archiveScript(id);
        for (const auto spec : {"../other", "./missing", "@api/Unknown", "node:fs", "https://invalid.example/module.js"}) {
            std::ofstream(entry) << "import '" << spec << "'; export default definePlugin({name:'Unsupported'});";
            bool rejected = false;
            try { imported.installScript(root); } catch (const std::exception&) { rejected = true; }
            if (!rejected || bp::fs::exists(workspace / L"plugins/vc-Unsupported.vencord.js")) return 1;
        }
        std::puts("PASS source-graph independent local-only duplicate rejection cached-modules");
    }

    if (argc >= 5) {
        namespace fs = bp::fs;
        const auto input = fs::path(argv[4]);
        const auto folder = workspace / L"events";
        fs::create_directory(folder);
        bp::PluginHost install(folder);
        const auto vc = install.installScript(input / L"vencord");
        const auto bd = install.installScript(input / L"betterdiscord");
        const auto found = install.scan();
        if (vc != L"FluxObserver" || bd != L"DispatcherObserver" || found.size() != 2) return 1;
        for (const auto& plugin : found) {
            if (!plugin.available || plugin.enabled || plugin.running ||
                !(plugin.capabilities & BPH_CAP_MEDIA_READ) || (plugin.capabilities & BPH_CAP_MEDIA_CONTROL)) {
                std::puts("FAIL read-only event access"); return 1;
            }
        }
        bp::compat::JsCompatRuntime a(client, {}, folder / L"plugins/vc-FluxObserver.vencord.js");
        bp::compat::JsCompatRuntime b(client, {}, folder / L"plugins/betterdiscord/index.js");
        if (!a.start() || !b.start() || !a.invokeLifecycle("start") || !b.invokeLifecycle("start")) {
            std::printf("FAIL Flux startup %ls %ls %ls %ls\n", a.error().c_str(), b.error().c_str(),
                        a.lastError().c_str(), b.lastError().c_str()); return 1;
        }
        const auto sequence = a.debugRun(R"JS(
            emitLocal({type:"THROW_SYNC"});
            emitLocal({type:"THROW_ASYNC"});
            emitLocal({type:"LOCAL_TEST",value:7});
            JSON.stringify(observed);
        )JS");
        if (sequence != R"([["FluxObserver",7,true],["follow",8],["wait",false]])" ||
            b.debugRun("observed.length") != "0") {
            std::printf("FAIL Flux ordering or isolation %.200s\n",sequence.c_str()); return 1;
        }
        a.tick();
        const auto logged = [&](const std::string& value) {
            for (const auto& entry : a.pluginLog()) if (entry.find(value) != entry.npos) return true;
            return false;
        };
        if (!logged("THROW_SYNC") || !logged("THROW_ASYNC")) { std::puts("FAIL Flux error reporting"); return 1; }
        if (b.debugRun("emitLocal({type:'LOCAL_TEST'});emitLocal({eventType:'LOCAL_TEST'});observed.join()") !=
            "first,second,second,later") { std::puts("FAIL listener mutation"); return 1; }
        const char* player = "observed.length=0;emitLocal({type:'SPOTIFY_PLAYER_STATE',track:null,isPlaying:false});JSON.stringify(observed)";
        if (a.debugRun(player) != R"([["FluxObserver",null,false]])" ||
            b.debugRun(player) != R"([["DispatcherObserver",null,false]])") {
            std::puts("FAIL duplicate Flux callbacks"); return 1;
        }
        a.debugRun("globalThis.failStop=true");
        if (a.invokeLifecycle("stop") || a.lastError().find(L"stop fixture error") == std::wstring::npos ||
            !b.invokeLifecycle("stop") || a.debugRun(player) != "[]" || b.debugRun(player) != "[]" ||
            b.debugRun("emitLocal({type:'LOCAL_TEST'});observed.length") != "0") {
            std::puts("FAIL cleanup on throwing or normal stop"); return 1;
        }
        a.debugRun("globalThis.failStop=false");
        if (!a.invokeLifecycle("start") || a.debugRun(player) != R"([["FluxObserver",null,false]])" ||
            !a.invokeLifecycle("stop")) { std::puts("FAIL Flux restart"); return 1; }
        std::puts("PASS Flux declarations shared lookup order mutation isolation errors cleanup restart read-only media");
    }

    // Dependency order is independent of discovery order. Import a real
    // module graph and exercise the same workers used by the desktop.
    if (argc >= 3) {
        namespace fs = bp::fs;
        const auto data = workspace / L"linked";
        fs::create_directory(data);
        bp::PluginHost linked(data);
        linked.isolateScripts(fs::path(argv[2]));
        const auto add = [&](const std::string& name, const std::string& deps, const std::string& start = "") {
            const auto folder = data / name;
            fs::create_directory(folder);
            std::ofstream(folder / L"index.ts")
                << "import definePlugin from '@utils/types';\n"
                   "import {isPluginEnabled} from '@api/PluginManager';\n"
                   "// definePlugin({name:'Decoy', dependencies:['Bogus']})\n"
                   "export default definePlugin({metadata:{dependencies:['Nested']}, name:'" << name <<
                   "', dependencies: " << deps << ", start() {" << start << "}, stop() {} });";
            return linked.installScript(folder);
        };
        const auto root = add("AConsumer", "['Middle', /*shared*/ 'ZBase', 'Middle',]",
            "if(!isPluginEnabled('ZBase') || !isPluginEnabled('Middle')) throw Error('Incomplete registry');");
        linked.scan();
        if (linked.setEnabled(root, true) || linked.status(root).find(L"needs Middle") == std::wstring::npos)
            { std::puts("FAIL missing dependency diagnostic"); return 1; }
        const auto mid = add("Middle", "[\"ZBase\"]");
        const auto base = add("ZBase", "[]");
        const auto bad = add("BrokenStart", "['Middle']", "throw Error('intentional failure');");
        const auto first = add("CycleOne", "['CycleTwo']");
        add("CycleTwo", "['CycleOne']");
        bool rejected = false;
        try { add("Dynamic", "['Middle'].slice()"); } catch (const std::exception&) { rejected = true; }
        if (!rejected || fs::exists(data / L"plugins/vc-Dynamic.vencord.js")) return 1;
        const auto active = [&]() {
            std::set<std::wstring> names;
            for (const auto& item : linked.scan()) {
                if (item.running != item.enabled) return std::set<std::wstring>{L"inconsistent"};
                if (item.running) names.insert(item.id);
            }
            return names;
        };
        const std::vector<std::wstring> prerequisites{base, mid};
        const std::set<std::wstring> all{root, mid, base};
        if (!active().empty() || linked.plan(root, true).also != prerequisites ||
            linked.plan(root, true).order != std::vector<std::wstring>{base, mid, root} ||
            linked.plan(first, true).error.find(L"cycle") == std::wstring::npos ||
            linked.setEnabled(first, true) || linked.setEnabled(root, true) || !active().empty()) {
            std::puts("FAIL dependency plan, cycle detection or confirmation"); return 1;
        }
        if (!linked.setEnabled(base, true) || linked.setEnabled(bad, true, {mid}) ||
            linked.status(bad).find(L"intentional failure") == std::wstring::npos ||
            active() != std::set<std::wstring>{base} || !linked.setEnabled(base, false)) {
            std::printf("FAIL dependency rollback %ls\n", linked.status(bad).c_str()); return 1;
        }
        // Fail on the last switch after both prerequisites have been written.
        // A fresh scan must see no partial group, and all new workers must exit.
        sqlite3* database{};
        if (sqlite3_open16((data / L".local/plugins.sqlite3").c_str(), &database) != SQLITE_OK) return 1;
        const auto sql = [&](const char* statement) {
            return sqlite3_exec(database, statement, nullptr, nullptr, nullptr) == SQLITE_OK;
        };
        if (!sql("CREATE TRIGGER refuse_consumer BEFORE INSERT ON plugin_values_v1 "
                 "WHEN instr(NEW.owner, ':AConsumer:') > 0 BEGIN SELECT RAISE(ABORT,'test switch'); END;")) return 1;
        const bool denied = !linked.setEnabled(root, true, prerequisites) &&
            linked.status(root).find(L"Could not save") != std::wstring::npos;
        if (!sql("DROP TRIGGER refuse_consumer") || sqlite3_close(database) != SQLITE_OK ||
            !denied || !active().empty()) { std::puts("FAIL atomic plugin switch rollback"); return 1; }
        if (!linked.setEnabled(root, true, prerequisites) || active() != all ||
            linked.setEnabled(base, false) || active() != all) {
            std::printf("FAIL dependency startup %ls\n", linked.status(root).c_str()); return 1;
        }
        linked.stopAll();
        linked.scan();
        linked.startEnabled();
        const std::vector<std::wstring> consumers{root, mid};
        if (active() != all || linked.plan(base, false).also != consumers ||
            !linked.setEnabled(base, false, consumers) || !active().empty()) {
            std::puts("FAIL dependency restart or reverse shutdown"); return 1;
        }
        if (!linked.setEnabled(root, true, prerequisites)) return 1;
        fs::rename(data / L"plugins/vc-ZBase.vencord.js", data / L"retired.js");
        if (!active().empty()) { std::puts("FAIL missing dependency after refresh"); return 1; }
        std::puts("PASS linked plugins metadata missing cycle approval rollback restart reverse shutdown removal");
    }

    // Both formats see enabled peers before their entry point runs. Observe
    // transitions from a second process using only public plugin APIs.
    if (argc >= 3) {
        const auto watcher = workspace / L"Observe.plugin.js";
        std::ofstream(watcher) << R"JS(/** @name Observer */
            const plugins = new BdApi("Observer").Plugins;
            if (!BdApi.Plugins.isEnabled("Observer") || !plugins.isEnabled("Observe.plugin.js") ||
                plugins.isEnabled("Observer\0suffix") || plugins.isEnabled("../Observe.plugin.js") ||
                plugins.isEnabled("missing") || plugins.isEnabled(null))
                throw Error("Bad registry during module initialization");
            let previous;
            const check = () => {
                const enabled = plugins.isEnabled("IndependentPeer");
                if (enabled !== previous) BdApi.UI.showToast(enabled ? "peer-on" : "peer-off");
                previous = enabled;
            };
            module.exports = {
                start() { check(); this.timer = setInterval(check, 30); },
                stop() { clearInterval(this.timer); }
            };
        )JS";
        const auto root = workspace / L"registry-peer";
        bp::fs::create_directory(root);
        std::ofstream(root / L"index.ts") << R"TS(
            import definePlugin from "@utils/types";
            import { isPluginEnabled } from "@api/PluginManager";
            const ready = isPluginEnabled("IndependentPeer") && isPluginEnabled("Observer");
            export default definePlugin({
                name: "IndependentPeer",
                start() { if (!ready || isPluginEnabled("Absent")) throw Error("Missing peer"); },
                stop() {}
            });
        )TS";
        bp::PluginHost registry(workspace, client);
        registry.setClientWindowResolver([client] { return client; });
        ShowWindow(client, SW_SHOWNOACTIVATE);
        registry.isolateScripts(bp::fs::path(argv[2]));
        const auto observer = registry.installScript(watcher);
        const auto peer = registry.installScript(root);
        registry.scan();
        const auto notice = [&](const wchar_t* expected) {
            for (int i = 0; i < 80; ++i) {
                pumpFor(std::chrono::milliseconds(40));
                if (!registry.stopTimedOut().empty()) return false;
                const auto text = registry.takeNotice();
                if (!text.empty()) return text.find(expected) != std::wstring::npos;
            }
            return false;
        };
        // A rejected start cannot leave the enabled switch set.
        if (registry.setEnabled(peer, true) || registry.status(peer).find(L"Missing peer") == std::wstring::npos ||
            !registry.setEnabled(observer, true) || !notice(L"peer-off") ||
            !registry.setEnabled(peer, true) || !notice(L"peer-on") ||
            !registry.setEnabled(peer, false) || !notice(L"peer-off") ||
            !registry.setEnabled(peer, true) || !notice(L"peer-on")) {
            std::printf("FAIL plugin registry %ls / %ls\n", registry.status(observer).c_str(), registry.status(peer).c_str());
            return 1;
        }
        registry.stopAll();
        registry.scan();
        // Start the Vencord worker first. The observer is enabled but has
        // not started yet. No cross-process object or plugin data is shared.
        if (!registry.start(peer) || !registry.start(observer) || !notice(L"peer-on")) {
            std::puts("FAIL registry restart order"); return 1;
        }
        ShowWindow(client, SW_HIDE);
        registry.archiveScript(peer);
        pumpFor(std::chrono::milliseconds(260));
        if (!registry.takeNotice().empty()) { std::puts("FAIL unexpected hidden callback"); return 1; }
        ShowWindow(client, SW_SHOWNOACTIVATE);
        if (!notice(L"peer-off")) { std::puts("FAIL registry removal"); return 1; }
        registry.archiveScript(observer);
        ShowWindow(client, SW_HIDE);
        std::puts("PASS isolated BetterDiscord and Vencord registry startup rollback toggles restart removal");
    }

    if (argc >= 3) {
        const auto source = workspace / L"PatcherProbe.plugin.js";
        bp::fs::copy_file(workspace / L"plugins/bd-probe/patcher.js", source);
        bp::PluginHost hostWithPatches(workspace, client);
        hostWithPatches.isolateScripts(bp::fs::path(argv[2]));
        const auto id = hostWithPatches.installScript(source);
        hostWithPatches.scan();
        const auto passed = [&] {
            for (int i = 0; i < 80; ++i) {
                pumpFor(std::chrono::milliseconds(40));
                if (hostWithPatches.takeNotice().find(L"PatcherProbe passed") != std::wstring::npos) return true;
            }
            return false;
        };
        if (id.empty() || !hostWithPatches.setEnabled(id, true) || !passed() ||
            !hostWithPatches.reload(id) || !passed()) {
            std::printf("FAIL worker patcher: %ls\n", hostWithPatches.status(id).c_str());
            return 1;
        }
        bp::compat::JsCompatRuntime first(client, {}, source), second(client, {}, source);
        if (!first.start() || !second.start() || !first.invokeLifecycle("start") ||
            first.debugRun("BdApi.Webpack.getByKeys('dispatch').isDispatching()") != "true" ||
            second.debugRun("BdApi.Webpack.getByKeys('dispatch').isDispatching()") != "false" ||
            second.debugRun(R"JS((() => {
                const p = new BdApi("Boundary").Patcher;
                const base = { read() { return 3; } };
                const child = Object.create(base);
                const revert = p.after(child, "read", () => 4);
                if (child.read() !== 4 || base.read() !== 3) return false;
                revert();
                if (Object.hasOwn(child, "read")) return false;
                p.after(child, "read", () => 5);
                child.read = () => 6;
                p.unpatchAll();
                if (child.read() !== 6 || p.after(Object.freeze(base), "read", () => 0) !== null) return false;
                const undo = p.after(child, "componentDidMount", () => 1);
                if (child.componentDidMount() !== 1) return false;
                undo();
                return !("componentDidMount" in child);
            })())JS") != "true") {
            std::puts("FAIL Patcher isolation or method restoration"); return 1;
        }
        first.stop();
        second.stop();
        if (!hostWithPatches.setEnabled(id, false) || !hostWithPatches.stopTimedOut().empty()) return 1;
        hostWithPatches.archiveScript(id);
        std::puts("PASS BetterDiscord Patcher bound static ordering dispatcher cleanup isolation reload");
    }

    // Exercise BetterDiscord without importing any Vencord plugin or media.
    {
        const auto source = workspace / L"Counter.plugin.js";
        std::ofstream(source) << R"JS(/** @name Counter */
        module.exports = {
            start() {
                const api = new BdApi("Counter");
                const { React, ReactDOM, DOM } = api;
                if (React !== BdApi.React || ReactDOM !== BdApi.Webpack.getByKeys("createRoot") ||
                    api.Webpack.getByKeys("unknownModule") !== undefined)
                    throw Error("Incorrect module resolution");
                const el = DOM.createElement("div", {id:"counter-root"});
                const portal = document.createElement("div");
                const tmp = document.createElement("div");
                document.body.append(el, tmp, portal);
                el.appendChild(tmp);
                document.body.insertBefore(tmp, el);
                tmp.classList.add("example");
                if (!tmp.isConnected || tmp.nextSibling !== el || el.contains(tmp) ||
                    document.querySelector(".example") !== tmp) throw Error("Incorrect node move");
                let errors = 0;
                try { tmp.appendChild(document.body); } catch { errors++; }
                try { el.removeChild(tmp); } catch { errors++; }
                tmp.remove();
                if (tmp.isConnected || errors !== 2) throw Error("Incorrect tree validation");
                fetch("https://invalid.example/resource").catch(() => globalThis.offline = true);
                DOM.addStyle(".counter{height:4px}");
                DOM.addStyle(".counter{height:38px;background:#123456}.active{background:#aabbcc}.portal{height:22px;background:#334455}");
                BdApi.DOM.addStyle("temporary", ".counter{display:none}");
                BdApi.DOM.removeStyle("temporary");
                const h = (...args) => React.createElement(...args);
                globalThis.cleanups = 0;
                function Counter({label}) {
                    const [n, set] = React.useState(0);
                    React.useEffect(() => () => { globalThis.cleanups++; }, []);
                    return h(React.Fragment, null,
                        h("button", {className:n ? "counter active" : "counter",onClick:()=>set(n+1)}, label+n),
                        ReactDOM.createPortal(h("div", {className:"portal"}, String(n)), portal));
                }
                const root = ReactDOM.createRoot(el);
                globalThis.rerender = label => root.render(h(Counter,{label}));
                globalThis.unmount = () => root.unmount();
                rerender("Count ");
            },
            stop() {} // Deliberately leave a live root and style for host cleanup.
        };
        )JS";
        ShowWindow(client, SW_SHOWNOACTIVATE);
        bp::compat::JsCompatRuntime probe(client, {}, source);
        probe.enableNativePanel();
        if (!probe.start() || !probe.invokeLifecycle("start")) {
            std::printf("FAIL React start: %ls / %ls\n",probe.error().c_str(),probe.lastError().c_str()); return 1;
        }
        probe.tick();
        const auto pixels = [&](int blue) {
            std::vector<uint8_t> image;
            int w{}, h{};
            if (!probe.paintCompositorSurface(image,w,h) || w!=320 || h!=60) {
                std::printf("FAIL React surface %dx%d: %ls\n",w,h,probe.lastError().c_str()); return false;
            }
            return image[4*(320*8+295)]==blue && image[4*(320*48+295)]==0x55;
        };
        const auto state = [&] {
            return probe.debugRun("[document.querySelector('.counter')?.textContent,document.querySelector('.portal')?.textContent,"
                "document.head.childNodes.length,cleanups,typeof VencordHost,globalThis.offline].join('|')");
        };
        if (state()!="Count 0|0|1|0|undefined|true" || !pixels(0x56) ||
            !bp::test::clickPanel(probe,client,12,15) ||
            state()!="Count 1|1|1|0|undefined|true" || !pixels(0xcc)) {
            std::printf("FAIL React input or CSS: %s\n",state().c_str()); return 1;
        }
        if (probe.debugRun(R"JS((() => {
            const react = BdApi.Webpack.getByKeys("createElement", "useState");
            if (react !== BdApi.React || react.default !== react) return false;
            const cancel = new BdApi("Label").Patcher.before(react, "createElement", (_, args) => {
                if (args[0] !== "button") return;
                args[1].className = "counter";
                args[2] = "Changed " + args[2];
            });
            if (!cancel) return false;
            rerender("Value ");
            cancel();
            return true;
        })())JS")!="true" || state()!="Changed Value 1|1|1|0|undefined|true" || !pixels(0x56)) {
            std::printf("FAIL React patched render: %s\n",state().c_str()); return 1;
        }
        probe.debugRun("rerender('Value ')");
        if (state()!="Value 1|1|1|0|undefined|true" || !pixels(0xcc)) {
            std::puts("FAIL React patch restoration"); return 1;
        }
        std::puts("PASS BetterDiscord React Patcher button text pixels state restoration");
        if (probe.debugRun("unmount();unmount();cleanups")!="1" ||
            probe.debugRun("document.querySelector('.portal') === null")!="true" ||
            !probe.invokeLifecycle("stop") || !probe.invokeLifecycle("start") ||
            !probe.invokeLifecycle("stop") ||
            probe.debugRun("cleanups===1 && !document.head.firstChild && !document.querySelector('.counter') && !document.querySelector('.portal')")!="true") {
            std::puts("FAIL React cleanup or update"); return 1;
        }
        probe.stop();
        ShowWindow(client,SW_HIDE);
        std::puts("PASS betterdiscord-react native-click state CSS portal rerender effect-cleanup");
    }

    {
        const auto source=workspace / L"HoverHints.plugin.js";
        std::ofstream(source) << R"JS(/** @name HoverHints */
            module.exports = {
                start() {
                    const {DOM,UI}=new BdApi("HoverHints");
                    const node=DOM.createElement("button",{textContent:"Play"});
                    const other=DOM.createElement("div",{textContent:"Dismiss"});
                    document.body.append(node,other);
                    globalThis.hints=[];
                    node.addEventListener("mouseenter",()=>hints.push("in"));
                    node.addEventListener("mouseleave",()=>hints.push("out"));
                    globalThis.tip=UI.createTooltip(node,"Play & resume",{side:"bottom",style:"success"});
                    globalThis.manual=BdApi.UI.createTooltip(other,"Paused",{disabled:true});
                }, stop() {}
            };
        )JS";
        ShowWindow(client,SW_SHOWNOACTIVATE);
        bp::compat::JsCompatRuntime probe(client,{},source);
        probe.enableNativePanel();
        if (!probe.start() || !probe.invokeLifecycle("start")) { std::puts("FAIL tooltip startup"); return 1; }
        probe.tick();
        const auto panel=bp::test::panelFor(client);
        if (!panel) { std::puts("FAIL tooltip panel"); return 1; }
        const auto move=[&](int y) {
            SendMessageW(panel,WM_MOUSEMOVE,0,MAKELPARAM(20,y));
            probe.tick();
            return bp::test::tooltipFor(panel);
        };
        const auto first=move(8);
        RECT a{}, b{};
        if (!bp::test::checkTooltip(first,L"Play & resume",RGB(27,116,76)) ||
            !GetWindowRect(panel,&a) || !GetWindowRect(first,&b) || b.top<=a.top+20 || move(9)!=first ||
            probe.debugRun("tip.active && hints.join()")!="in") {
            std::puts("FAIL BetterDiscord hover placement pixels or duplicate events"); return 1;
        }
        if (move(32) || IsWindow(first) ||
            probe.debugRun("!tip.active && !manual.active && hints.join()")!="in,out") {
            std::puts("FAIL disabled tooltip or leave"); return 1;
        }
        probe.debugRun("manual.show()");
        probe.tick();
        const auto second=bp::test::tooltipFor(panel);
        if (!bp::test::checkTooltip(second,L"Paused")) { std::puts("FAIL manual tooltip"); return 1; }
        probe.debugRun("manual.hide()");
        probe.tick();
        if (IsWindow(second)) return 1;
        probe.debugRun("manual.show();manual.node.remove()");
        probe.tick();
        if (bp::test::tooltipFor(panel) || probe.debugRun("manual.active")!="false") return 1;
        const auto last=move(8);
        if (!last || !probe.invokeLifecycle("stop")) return 1;
        probe.stop();
        ShowWindow(client,SW_HIDE);
        if (IsWindow(last)) return 1;
        std::puts("PASS BetterDiscord tooltips enter leave disabled manual placement pixels removal cleanup");
    }

    // An unrelated BetterDiscord plugin animates nested, overlapping
    // backgrounds. The outer fade must apply once across the group.
    {
        const auto source=workspace / L"Motion.plugin.js";
        std::ofstream(source) << R"JS(/** @name Motion */
            module.exports = {
                start() {
                    const {DOM} = new BdApi("Motion");
                    DOM.addStyle(
                        "#motion {height:30px;background:#ff0000;opacity:0.25;transition:height 300ms linear,opacity 300ms linear}" +
                        "#motion:hover {height:90px;opacity:1}" +
                        "#motion span {height:20px;background:#0000ff;width:80px}"
                    );
                    const group=DOM.createElement("div",{id:"motion"});
                    group.appendChild(DOM.createElement("span"));
                    document.body.appendChild(group);
                }, stop() {}
            };
        )JS";
        ShowWindow(client, SW_SHOWNOACTIVATE);
        bp::compat::JsCompatRuntime probe(client, {}, source);
        probe.enableNativePanel();
        if (!probe.start() || !probe.invokeLifecycle("start")) return 1;
        probe.tick();
        const bool animate=bp::test::motionEnabled();
        const auto preferences=probe.debugRun(R"JS([
            matchMedia("(prefers-reduced-motion: reduce)").matches,
            window.matchMedia("(prefers-reduced-motion: no-preference)").matches,
            matchMedia("(unsupported)").matches
        ].join())JS");
        const HWND panel=bp::test::panelFor(client);
        const auto size=[&] {
            RECT rect{};
            return GetWindowRect(panel,&rect) ? rect.bottom-rect.top : 0L;
        };
        const auto pixels=[&](int alpha) {
            std::vector<uint8_t> image;
            int w{}, h{};
            if (!probe.paintCompositorSurface(image,w,h) || w!=320 || h<30) return false;
            const auto* blue=&image[4*(320*8+10)];
            const auto* red=&image[4*(320*8+250)];
            return blue[3]==alpha && red[3]==alpha && blue[0]==alpha && red[2]==alpha && !blue[2] && !red[0];
        };
        if (!panel || size()!=30 || !pixels(64) || preferences!=(animate?"false,true,false":"true,false,false")) {
            std::printf("FAIL CSS initial group or motion preferences %ld %s\n",size(),preferences.c_str()); return 1;
        }
        SendMessageW(panel,WM_MOUSEMOVE,0,MAKELPARAM(10,8));
        probe.tick();
        if (!bp::test::pumpPanel(probe,110)) return 1;
        const long partial=size();
        if (animate && (partial<=30 || partial>=90)) { std::printf("FAIL CSS intermediate %ld\n",partial); return 1; }
        SendMessageW(panel,WM_MOUSELEAVE,0,0);
        probe.tick();
        if (animate && (size()<=30 || size()>=90)) { std::puts("FAIL CSS reverse"); return 1; }
        if (!bp::test::pumpPanel(probe,360) || size()!=30 || !pixels(64)) return 1;
        SendMessageW(panel,WM_MOUSEMOVE,0,MAKELPARAM(10,8));
        probe.tick();
        if (!bp::test::pumpPanel(probe,360) || size()!=90 || !pixels(255)) return 1;
        const auto idle=probe.framesRendered(), ticks=probe.tickCount();
        if (!bp::test::pumpPanel(probe,320) || probe.framesRendered()!=idle || probe.tickCount()-ticks>5) {
            std::puts("FAIL CSS animation did not return to idle"); return 1;
        }
        probe.stop();
        ShowWindow(client,SW_HIDE);
        std::puts("PASS BetterDiscord CSS grouped opacity reversal preferences idle timer cleanup");
    }

    // A separate BetterDiscord script supplies its own bindings. In particular
    // Enter must not click when the plugin cancels the keydown event.
    {
        const auto source=workspace / L"KeyboardProbe.plugin.js";
        std::ofstream(source) << R"JS(/** @name KeyboardProbe */
        module.exports = {
            start() {
                const el=BdApi.DOM.createElement;
                globalThis.calls=[];
                const button=el("button",{textContent:"Apply",tabIndex:1});
                button.addEventListener("keydown",e=>{
                    if(e.key==="Enter") { calls.push("handled"); e.preventDefault(); }
                });
                button.addEventListener("click",()=>{ calls.push("apply"); BdApi.UI.showToast("Applied by plugin"); });
                const range=el("input",{type:"range",min:10,max:50,step:5,value:"20"});
                range.addEventListener("input",()=>calls.push(range.value));
                const skip=el("button",{disabled:true});
                const hidden=el("div",{"aria-hidden":true},el("button",{}));
                BdApi.DOM.addStyle("focus","button{height:32px;background-color:#112233}button:focus-visible{background-color:#bb5522}");
                document.body.replaceChildren(button,skip,hidden,range);
            },
            stop() { document.body.replaceChildren(); }
        };
        )JS";
        ShowWindow(client,SW_SHOWNOACTIVATE);
        bp::compat::JsCompatRuntime probe(client,{},source);
        probe.enableNativePanel();
        if (!probe.start() || !probe.invokeLifecycle("start")) return 1;
        probe.tick();
        const auto panel=probe.keyboardPanel();
        if (!panel) { std::puts("FAIL keyboard panel"); return 1; }
        const auto background=[&]() -> int {
            std::vector<uint8_t> image;
            int w{},h{};
            if (!probe.paintCompositorSurface(image,w,h) || w!=320 || h<32) return -1;
            return image[4*(320*15+280)];
        };
        if (background()!=0x33) { std::puts("FAIL initial CSS"); return 1; }
        SendMessageW(panel,WM_SETFOCUS,0,0);
        probe.tick();
        if (background()!=0x22) { std::puts("FAIL focus CSS"); return 1; }
        for (auto key : {VK_RETURN,VK_SPACE,VK_TAB,VK_RIGHT,VK_END,VK_HOME,VK_ESCAPE}) {
            SendMessageW(panel,WM_KEYDOWN,key,0);
            probe.tick();
        }
        if (probe.debugRun("calls.join()")!="handled,apply,25,50,10" || background()!=0x33 ||
            probe.debugRun("document.activeElement===document.body")!="true") {
            std::printf("FAIL plugin keyboard callbacks %s\n",probe.debugRun("calls.join()").c_str()); return 1;
        }
        Microsoft::WRL::ComPtr<IAccessible> reader;
        if (FAILED(AccessibleObjectFromWindow(panel,static_cast<DWORD>(OBJID_CLIENT),IID_PPV_ARGS(&reader)))) return 1;
        VARIANT first{};
        first.vt=VT_I4; first.lVal=1;
        long count{};
        if (reader->get_accChildCount(&count)!=S_OK || count!=2 || reader->accDoDefaultAction(first)!=S_OK) return 1;
        pumpFor(std::chrono::milliseconds(120));
        probe.tick();
        if (probe.debugRun("calls.join()")!="handled,apply,25,50,10,apply") return 1;
        if (reader->accDoDefaultAction(first)!=S_OK) return 1;
        probe.debugRun("document.body.replaceChildren(BdApi.DOM.createElement('button',{onclick:()=>calls.push('wrong')}))");
        probe.tick();
        pumpFor(std::chrono::milliseconds(120));
        if (probe.debugRun("calls.length")!="6" || !probe.invokeLifecycle("stop")) return 1;
        probe.stop();
        if (probe.keyboardPanel() || (SUCCEEDED(reader->get_accChildCount(&count)) && count)) return 1;
        std::puts("PASS BetterDiscord key cancellation focus CSS range accessibility replacement cleanup");

        if (argc>=3) {
            bp::PluginHost isolated(workspace,client);
            isolated.setClientWindowResolver([client]{return client;});
            isolated.isolateScripts(bp::fs::path(argv[2]));
            isolated.setPanelCss("button{height:40px;}");
            const auto id=isolated.installScript(source);
            isolated.scan();
            if (!isolated.setEnabled(id,true)) {
                std::printf("FAIL keyboard worker start %ls\n",isolated.status(id).c_str()); return 1;
            }
            const auto waitFor=[&](auto ready) {
                for (int i=0;i<80;++i) {
                    pumpFor(std::chrono::milliseconds(40));
                    if (!isolated.stopTimedOut().empty()) return false;
                    if (ready()) return true;
                }
                return false;
            };
            HWND remote{};
            DWORD pid{};
            if (!waitFor([&]{return (remote=isolated.keyboardPanel(id))!=nullptr;}) ||
                !GetWindowThreadProcessId(remote,&pid) || pid==GetCurrentProcessId()) {
                std::puts("FAIL worker panel lookup"); return 1;
            }
            const auto sizeIs=[&](int height) {
                RECT rect{};
                return isolated.keyboardPanel(id)==remote && GetClientRect(remote,&rect) && rect.bottom==height;
            };
            if (!waitFor([&]{return sizeIs(3*40+24);})) {
                RECT rect{}; GetClientRect(remote,&rect);
                std::printf("FAIL initial worker CSS size %ld\n",rect.bottom); return 1;
            }
            for (int n=0;n<30;++n) isolated.setPanelCss("button{height:"+std::to_string(20+n)+"px;}");
            if (!waitFor([&]{return sizeIs(3*49+24);})) {std::puts("FAIL worker CSS burst"); return 1;}
            isolated.setPanelCss("");
            if (!waitFor([&]{return sizeIs(3*32+24);})) {std::puts("FAIL worker CSS clear"); return 1;}
            std::puts("PASS isolated Quick CSS startup coalesced preview removal same window");
            if (!SendMessageTimeoutW(remote,WM_SETFOCUS,0,0,SMTO_ABORTIFHUNG,1000,nullptr) ||
                !SendMessageTimeoutW(remote,WM_KEYDOWN,VK_SPACE,0,SMTO_ABORTIFHUNG,1000,nullptr) ||
                !waitFor([&]{return isolated.takeNotice().find(L"Applied by plugin")!=std::wstring::npos;})) {
                std::puts("FAIL worker keyboard callback"); return 1;
            }
            ShowWindow(client,SW_HIDE);
            if (isolated.keyboardPanel(id) || !isolated.setEnabled(id,false) || isolated.keyboardPanel(id) || IsWindow(remote))
                return 1;
            std::puts("PASS isolated keyboard worker callback visibility and shutdown");
        }
        ShowWindow(client,SW_HIDE);
    }

    // An ordinary DOM range has no Vencord or React dependency. A control
    // replacing it mid-drag must never receive the old pointer's release.
    {
        const auto source = workspace / L"RangeProbe.plugin.js";
        std::ofstream(source) << R"JS(/** @name RangeProbe */
        module.exports = {
            start() {
                globalThis.changes = [];
                globalThis.makeRange = () => {
                    const el = BdApi.DOM.createElement("input", {type:"range",min:10,max:50,step:5,value:"20"});
                    for (const name of ["input","change"]) el.addEventListener(name,e=>{
                        if (e.target !== el || e.currentTarget !== el) throw Error("target");
                        changes.push(e.type + ":" + e.target.valueAsNumber);
                    });
                    document.body.replaceChildren(el);
                };
                makeRange();
            },
            stop() { document.body.replaceChildren(); }
        };
        )JS";
        ShowWindow(client,SW_SHOWNOACTIVATE);
        bp::compat::JsCompatRuntime probe(client,{},source);
        probe.enableNativePanel();
        if (!probe.start() || !probe.invokeLifecycle("start")) return 1;
        probe.tick();
        HWND layer = bp::test::panelFor(client);
        if (!layer || !bp::test::clickPanel(probe,client,171,10) ||
            probe.debugRun("changes.splice(0).join()")!="input:30,change:30") {
            std::puts("FAIL DOM range step or event"); return 1;
        }
        SendMessageW(layer,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(30,10));
        for (int x=80;x<400;++x) SendMessageW(layer,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(x,30));
        probe.tick();
        if (probe.debugRun("changes.splice(0).join()")!="input:50") {
            std::puts("FAIL DOM range coalescing or upper clamp"); return 1;
        }
        SendMessageW(layer,WM_LBUTTONUP,0,MAKELPARAM(-20,33));
        probe.tick();
        if (probe.debugRun("changes.splice(0).join()")!="input:10,change:10") {
            std::puts("FAIL DOM range release"); return 1;
        }
        SendMessageW(layer,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(30,10));
        probe.debugRun("makeRange()");
        probe.tick();
        SendMessageW(layer,WM_LBUTTONUP,0,MAKELPARAM(256,10));
        probe.tick();
        if (probe.debugRun("changes.length===0 && document.body.firstChild.value==='20'")!="true") {
            std::puts("FAIL replacement received stale drag"); return 1;
        }
        SendMessageW(layer,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(30,10));
        SendMessageW(layer,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(120,10));
        SendMessageW(layer,WM_CANCELMODE,0,0);
        SendMessageW(layer,WM_LBUTTONUP,0,MAKELPARAM(256,10));
        probe.tick();
        if (probe.debugRun("changes.length")!="0" || !probe.invokeLifecycle("stop")) return 1;
        probe.stop();
        ShowWindow(client,SW_HIDE);
        std::puts("PASS DOM ranges input change step coalescing clamp cancellation replacement");
    }

    // An independent BetterDiscord plugin declares menu items using its
    // public API, with no React, Vencord bootstrap, or player present.
    {
        const auto source = workspace / L"MenuProbe.plugin.js";
        std::ofstream(source) << R"JS(/** @name MenuProbe */
        module.exports = {
            start() {
                const api = new BdApi("MenuProbe");
                this.el = document.createElement("div");
                this.el.textContent = "Independent menu";
                this.el.style.padding = "10px";
                const items = api.ContextMenu.buildMenu([
                    {type:"group",items:[
                        {type:"text",label:"Disabled",disabled:true,action:()=>globalThis.result="wrong"},
                        {type:"separator"},
                        {type:"toggle",label:"Mark read",active:true,action:()=>globalThis.result="read"}
                    ]}
                ]);
                this.open = e => api.ContextMenu.open(e,items,{onClose(){globalThis.closed=true;}});
                this.el.addEventListener("contextmenu",this.open);
                document.body.appendChild(this.el);
            },
            stop() {
                this.el.removeEventListener("contextmenu",this.open);
                this.el.remove();
            }
        };
        )JS";
        ShowWindow(client, SW_SHOWNOACTIVATE);
        bp::compat::JsCompatRuntime probe(client, {}, source);
        probe.enableNativePanel();
        if (!probe.start() || !probe.invokeLifecycle("start")) return 1;
        probe.tick();
        const auto popup = bp::test::openMenu(probe,client,22,14);
        if (!popup) { std::puts("FAIL independent context menu"); return 1; }
        SendMessageW(popup,WM_KEYDOWN,VK_DOWN,0);
        SendMessageW(popup,WM_KEYDOWN,VK_RETURN,0);
        probe.tick();
        if (IsWindow(popup) || probe.debugRun("result==='read' && closed===true")!="true") {
            std::puts("FAIL independent context menu callback"); return 1;
        }
        const auto second = bp::test::openMenu(probe,client,22,14);
        if (!second) return 1;
        ShowWindow(client,SW_HIDE);
        probe.tick();
        if (IsWindow(second) || probe.debugRun("typeof document.popup")!="undefined") return 1;
        ShowWindow(client,SW_SHOWNOACTIVATE);
        probe.tick();
        const auto third = bp::test::openMenu(probe,client,22,14);
        if (!third || !probe.invokeLifecycle("stop")) return 1;
        probe.stop();
        if (IsWindow(third)) return 1;
        ShowWindow(client,SW_HIDE);
        std::puts("PASS independent BetterDiscord menu group disabled toggle callbacks hide stop");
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

    // Package data and activation survive across hosts. The author-supplied
    // state file must never be enough to enable an installed user package.
    {
        std::ofstream(workspace / L"plugins/local-clock/state.json") << R"({"enabled":true})";
        bp::PluginHost install(workspace);
        for (const auto& p : install.scan())
            if (p.id == L"local-clock" && p.enabled) return 1;
        const auto id = install.installScript(workspace / L"WelcomeBack.plugin.js");
        if (id != L"WelcomeBack") return 1;
        bool duplicate = false;
        try { install.installScript(workspace / L"WelcomeBack.plugin.js"); }
        catch (...) { duplicate = true; }
        if (!duplicate) return 1;
        bool found = false;
        for (const auto& p : install.scan())
            if (p.id == id && p.available && !p.enabled && !p.running && p.author == L"BetterPhoenix") found = true;
        if (!found || !install.setEnabled(id, true)) return 1;
        if (install.takeNotice().find(L"Start 1") == std::wstring::npos) return 1;
        if (!install.reload(id) || install.takeNotice().find(L"Start 2") == std::wstring::npos) return 1;
        if (!install.setSetting(id, L"quotes", L"雪 \"\" \\") || !install.setSetting(id, L"empty", L"")) return 1;
    }
    {
        bp::PluginHost restored(workspace);
        restored.scan();
        restored.startEnabled();
        if (restored.takeNotice().find(L"Start 3") == std::wstring::npos) return 1;
        std::wstring value;
        if (!restored.getSetting(L"WelcomeBack", L"quotes", value) || value != L"雪 \"\" \\" ||
            !restored.getSetting(L"WelcomeBack", L"empty", value) || !value.empty()) return 1;
        if (!restored.setEnabled(L"WelcomeBack", false)) return 1;
    }
    {
        const auto script = workspace / L"plugins/bd-lifecycle/index.js";
        using Runtime = bp::compat::JsCompatRuntime;
        Runtime a(client, {}, script), b(client, {}, script);
        if (!a.loadStorage(workspace, L"one") || !b.loadStorage(workspace, L"two") || !a.start() || !b.start()) return 1;
        if (a.debugRun(R"JS(
            localStorage.setItem("x/y","123");
            BdApi.DataStore.set("x","y","legacy");
            BdApi.Data.save("x","y",{count:7,items:[null,"雪",false]});
            localStorage.setItem("nul\0key","value\0end");
            localStorage.length===2 && new BdApi("x").Data.load("y").count===7
        )JS") != "true") return 1;
        if (b.debugRun("localStorage.getItem('x/y')===null && BdApi.Data.load('x','y')===undefined") != "true") return 1;
        if (!a.flushStorage(true) || !b.flushStorage(true)) return 1;
        a.stop(); b.stop();
        Runtime restored(client, {}, script);
        if (!restored.loadStorage(workspace, L"one") || !restored.start()) return 1;
        if (restored.debugRun(R"JS(
            localStorage.getItem("x/y")==="123" && localStorage.getItem("nul\0key")==="value\0end" &&
            BdApi.DataStore.get("x","y")==="legacy" && BdApi.Data.load("x","y").items[1]==="雪"
        )JS") != "true") return 1;
        if (restored.debugRun("localStorage.clear(); BdApi.Data.delete('x','y'); localStorage.length===0") != "true") return 1;
        if (!restored.flushStorage(true)) return 1;
        restored.stop();
        Runtime failed(client, {}, script);
        if (!failed.loadStorage(workspace, L"one") || !failed.start()) return 1;
        if (failed.debugRun("localStorage.length===0 && BdApi.Data.load('x','y')===undefined && BdApi.DataStore.get('x','y')==='legacy'") != "true") return 1;
        failed.debugRun("localStorage.setItem('bad','value')");
        failed.stop(); // no accepted lifecycle
        Runtime clean(client, {}, script);
        if (!clean.loadStorage(workspace, L"one") || !clean.start() || clean.debugRun("localStorage.getItem('bad')===null") != "true") return 1;
        if (clean.debugRun("try{for(let n=0;n<17;n++)localStorage.setItem(n,'x'.repeat(65536));false}catch(e){e instanceof RangeError}") != "true") return 1;
    }

    DestroyWindow(client);
    CoUninitialize();
    std::printf("PASS bd-package-discovery shared-contracts ts-rejection bd-lifecycle standalone-install scoped-storage reload restart\n");
    return 0;
}