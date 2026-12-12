// SPDX-License-Identifier: Apache-2.0
#include "core.hpp"
#include "client_refresh.hpp"
#include "plugin_client.hpp"
#include "updates.hpp"
#include <commctrl.h>
#include <psapi.h>
#include <tlhelp32.h>
#include <memory>
#include <algorithm>
#include <chrono>
#include <fstream>
#include <functional>
#include <iostream>
#include <thread>

namespace {
using namespace bp;
unsigned checks = 0;
void require(bool condition, const char* message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}
std::wstring quote(const std::wstring& input) {
    std::wstring result = L"\""; std::size_t slashes = 0;
    for (wchar_t c : input) {
        if (c == L'\\') { ++slashes; continue; }
        result.append(c == L'"' ? slashes * 2 + 1 : slashes, L'\\'); result.push_back(c); slashes = 0;
    }
    result.append(slashes * 2, L'\\'); return result + L'"';
}
struct OwnedApp {
    HANDLE process = nullptr;
    DWORD pid = 0;
    HWND window = nullptr;
    ~OwnedApp() {
        if (!process) return;
        if (window && IsWindow(window)) PostMessageW(window, WM_CLOSE, 0, 0);
        if (WaitForSingleObject(process, 3000) != WAIT_OBJECT_0) { TerminateProcess(process, 1); WaitForSingleObject(process, 1000); }
        CloseHandle(process);
    }
};
// Only the disposable manager's direct children with the identical, verified
// executable are considered. Hold a handle so a stale PID can never be killed.
struct ProcessCloser {
    void operator()(HANDLE handle) const { if (handle) CloseHandle(handle); }
};
using ProcessRef = std::unique_ptr<void, ProcessCloser>;
std::vector<ProcessRef> workers(const OwnedApp& app, const fs::path& executable) {
    std::vector<ProcessRef> result;
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) throw std::runtime_error("Worker snapshot unavailable");
    ProcessRef guard(snapshot);
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    if (Process32FirstW(snapshot, &entry)) do {
        if (entry.th32ParentProcessID != app.pid || _wcsicmp(entry.szExeFile, L"betterphoenix.exe")) continue;
        ProcessRef child(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE | PROCESS_TERMINATE,
                                     FALSE, entry.th32ProcessID));
        if (!child || WaitForSingleObject(child.get(), 0) != WAIT_TIMEOUT) continue;
        wchar_t image[4096]{};
        DWORD count = static_cast<DWORD>(std::size(image));
        if (QueryFullProcessImageNameW(child.get(), 0, image, &count) && fs::equivalent(image, executable))
            result.push_back(std::move(child));
    } while (Process32NextW(snapshot, &entry));
    return result;
}
BOOL CALLBACK findWindow(HWND window, LPARAM parameter) {
    auto& app = *reinterpret_cast<OwnedApp*>(parameter);
    DWORD pid = 0; GetWindowThreadProcessId(window, &pid);
    if (pid != app.pid) return TRUE;
    wchar_t name[128]{}; GetClassNameW(window, name, static_cast<int>(std::size(name)));
    if (std::wstring(name) != L"BetterPhoenix.Desktop") return TRUE;
    app.window = window; return FALSE;
}
LRESULT send(HWND window, UINT message, WPARAM wparam = 0, LPARAM lparam = 0) {
    DWORD_PTR result = 0;
    if (!SendMessageTimeoutW(window, message, wparam, lparam, SMTO_ABORTIFHUNG | SMTO_BLOCK, 2500, &result))
        throw std::runtime_error("The owned desktop window did not respond");
    return static_cast<LRESULT>(result);
}
HWND control(const OwnedApp& app, int id) {
    HWND window = GetDlgItem(app.window, id);
    if (!window) throw std::runtime_error("An expected native desktop control is missing");
    return window;
}
std::wstring text(HWND window) {
    const auto length = send(window, WM_GETTEXTLENGTH);
    if (length < 0 || length > 8192) throw std::runtime_error("Unexpected desktop control text length");
    std::wstring value(static_cast<std::size_t>(length) + 1, L'\0');
    const auto copied = send(window, WM_GETTEXT, value.size(), reinterpret_cast<LPARAM>(value.data()));
    if (copied < 0) throw std::runtime_error("Desktop control text could not be read");
    value.resize(static_cast<std::size_t>(copied)); return value;
}
struct WindowDiagnostic {
    DWORD pid = 0;
    std::wstring details;
};
BOOL CALLBACK describeChild(HWND window, LPARAM parameter) {
    auto& diagnostic = *reinterpret_cast<WindowDiagnostic*>(parameter);
    if (diagnostic.details.size() > 6000) return FALSE;
    try {
        const auto value = text(window);
        if (!value.empty()) diagnostic.details += L" [" + value.substr(0, 1000) + L"]";
    } catch (const std::exception&) {}
    return TRUE;
}
BOOL CALLBACK describeWindow(HWND window, LPARAM parameter) {
    auto& diagnostic = *reinterpret_cast<WindowDiagnostic*>(parameter);
    DWORD pid = 0; GetWindowThreadProcessId(window, &pid);
    if (pid != diagnostic.pid || diagnostic.details.size() > 6000) return TRUE;
    wchar_t name[128]{}; GetClassNameW(window, name, static_cast<int>(std::size(name)));
    diagnostic.details += L" class=" + std::wstring(name) + (IsWindowVisible(window) ? L" visible" : L" hidden");
    try { diagnostic.details += L" title=[" + text(window).substr(0, 1000) + L"]"; } catch (const std::exception&) {}
    if (std::wstring(name) == L"#32770") EnumChildWindows(window, describeChild, parameter);
    return TRUE;
}
std::string startupDiagnostics(const OwnedApp& app) {
    WindowDiagnostic diagnostic; diagnostic.pid = app.pid;
    EnumWindows(describeWindow, reinterpret_cast<LPARAM>(&diagnostic));
    if (diagnostic.details.empty()) diagnostic.details = L" no top-level window owned by the launched PID";
    return utf8(diagnostic.details);
}
void wait(OwnedApp& app, const std::function<bool()>& ready, const char* failure, unsigned timeout = 5000) {
    const auto deadline = GetTickCount64() + timeout;
    do {
        if (WaitForSingleObject(app.process, 0) == WAIT_OBJECT_0) throw std::runtime_error("The owned desktop process exited before the test finished");
        if (ready()) return;
        std::this_thread::sleep_for(std::chrono::milliseconds(15));
    } while (GetTickCount64() < deadline);
    std::string diagnostic;
    if (app.window && IsWindow(app.window)) {
        try { diagnostic = "; footer=[" + utf8(text(control(app, 700))) + "]; connection=[" + utf8(text(control(app, 701))) + "]"; }
        catch (const std::exception&) { diagnostic = "; footer unavailable"; }
    }
    throw std::runtime_error(std::string(failure) + diagnostic);
}
enum class PluginWindows { Isolated, Automatic, MissingSelection };
ULONGLONG launch(OwnedApp& app, const fs::path& executable, const fs::path& workspace = {}, const fs::path& image = {}, const fs::path& plugin = {},
                 PluginWindows mode=PluginWindows::Isolated) {
    require(!app.process, "Close the previous owned desktop process before relaunching");
    auto command = quote(executable.wstring()) + L" --no-update-check --quit-after-ms 25000";
    if (mode==PluginWindows::Isolated) command+=L" --no-plugin-windows";
    if (mode==PluginWindows::MissingSelection)
        command+=L" --client-path "+quote((executable.parent_path()/L"missing/Discord.exe").wstring());
    if (!workspace.empty()) command += L" --workspace " + quote(workspace.wstring());
    else command += L" --page plugins";
    if (!plugin.empty()) command += L" --install-plugin " + quote(plugin.wstring());
    if (!image.empty()) command += L" --import-image " + quote(image.wstring());
    STARTUPINFOW startup{}; startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESHOWWINDOW; startup.wShowWindow = SW_SHOWNOACTIVATE;
    PROCESS_INFORMATION process{}; const auto started = GetTickCount64();
    const auto directory = workspace.empty() ? executable.parent_path() : workspace;
    if (!CreateProcessW(executable.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr, directory.c_str(), &startup, &process))
        throw std::runtime_error("The owned desktop executable could not be started");
    app.process = process.hProcess; app.pid = process.dwProcessId; CloseHandle(process.hThread);
    try {
        wait(app, [&] { EnumWindows(findWindow, reinterpret_cast<LPARAM>(&app)); return app.window && IsWindowVisible(app.window) && GetDlgItem(app.window, 500); }, "The owned desktop window did not appear", 6000);
    } catch (const std::exception& error) {
        throw std::runtime_error(std::string(error.what()) + "; owned PID " + std::to_string(app.pid) + ":" + startupDiagnostics(app));
    }
    wait(app, [&] { return IsWindowEnabled(control(app, 500)) != FALSE; }, "Startup operation did not finish");
    // Save can be enabled partway through the same refresh that updates
    // Plugins. Wait for the portable startup page itself before using it.
    if (workspace.empty() && mode!=PluginWindows::MissingSelection) wait(app, [&] {
        return IsWindowVisible(control(app, 810)) && IsWindowEnabled(control(app, 811)) &&
               send(control(app, 810), LB_GETCOUNT) > 0;
    }, "The portable Plugins page did not become ready");
    return GetTickCount64() - started;
}
void close(OwnedApp& app) {
    require(app.process && app.window, "Only the current owned desktop process can be closed");
    PostMessageW(app.window, WM_CLOSE, 0, 0);
    require(WaitForSingleObject(app.process, 4000) == WAIT_OBJECT_0, "The owned desktop app did not close cleanly");
    DWORD exit = 1; GetExitCodeProcess(app.process, &exit); require(exit == 0, "The owned desktop app returned an error");
    CloseHandle(app.process); app.process = nullptr; app.window = nullptr; app.pid = 0;
}
void click(const OwnedApp& app, int id) {
    const auto window = control(app, id);
    if (!IsWindowEnabled(window)) throw std::runtime_error("Disabled control " + std::to_string(id) + ": " + utf8(text(control(app, 700))));
    send(window, BM_CLICK);
}
void noFalseReceipt(const OwnedApp& app) {
    const auto footer = text(control(app, 700)), connection = text(control(app, 701));
    require(footer.find(L"applied") == std::wstring::npos && footer.find(L"presented") == std::wstring::npos && connection.find(L"presented") == std::wstring::npos,
            "The UI claimed application without a live matching renderer receipt");
}
void save(OwnedApp& app, const Model& model, const std::function<bool(const Theme&)>& expected) {
    click(app, 500);
    wait(app, [&] {
        if (!IsWindowEnabled(control(app, 500))) return false;
        try { return expected(model.load()); } catch (const std::exception&) { return false; }
    }, "The desktop save did not publish the expected theme");
    noFalseReceipt(app);
}
void makeBmp(const fs::path& path) {
    BITMAPFILEHEADER file{}; BITMAPINFOHEADER image{};
    constexpr DWORD width = 8, height = 4, pixelBytes = width * height * 3;
    file.bfType = 0x4d42; file.bfOffBits = sizeof(file) + sizeof(image); file.bfSize = file.bfOffBits + pixelBytes;
    image.biSize = sizeof(image); image.biWidth = width; image.biHeight = height; image.biPlanes = 1; image.biBitCount = 24; image.biCompression = BI_RGB; image.biSizeImage = pixelBytes;
    std::string pixels(pixelBytes, static_cast<char>(160));
    std::ofstream output(path, std::ios::binary);
    if (!output || !output.write(reinterpret_cast<const char*>(&file), sizeof(file)) || !output.write(reinterpret_cast<const char*>(&image), sizeof(image)) || !output.write(pixels.data(), pixels.size()))
        throw std::runtime_error("The owned BMP fixture could not be written");
}

// Explicitly requested portable check. Only the manager and its own workers
// receive input. The real client is observed without being moved or restarted.
struct LayerProbe {
    DWORD worker;
    HWND client;
    HWND sprite{};
    unsigned count{};
};
BOOL CALLBACK findLayer(HWND window, LPARAM value) {
    auto& probe=*reinterpret_cast<LayerProbe*>(value);
    DWORD pid{};
    GetWindowThreadProcessId(window,&pid);
    if (pid!=probe.worker || !IsWindowVisible(window)) return TRUE;
    const auto client=static_cast<HWND>(GetPropW(window,L"BetterPhoenix.LayerClient"));
    if (!client) return TRUE;
    ++probe.count;
    RECT bounds{},area{};
    POINT origin{};
    const auto flags=GetWindowLongPtrW(window,GWL_EXSTYLE);
    if (client==probe.client && (flags&WS_EX_TRANSPARENT) && (flags&WS_EX_NOACTIVATE) &&
        GetWindowRect(window,&bounds) && bounds.right-bounds.left==32 && bounds.bottom-bounds.top==32 &&
        GetClientRect(client,&area) && ClientToScreen(client,&origin) &&
        bounds.left>=origin.x && bounds.top>=origin.y &&
        bounds.right<=origin.x+area.right && bounds.bottom<=origin.y+area.bottom) probe.sprite=window;
    return TRUE;
}
void verifyLivePlugins(const fs::path& exe) {
    const auto folder=exe.parent_path(), data=folder/L"data";
    require(folder.filename().wstring().starts_with(L"portable-") && fs::canonical(folder)==folder &&
        fs::is_regular_file(folder/L"portable.flag") && !fs::exists(data),
        "Live plugin checks require a fresh disposable package extraction");
    OwnedApp app;
    launch(app,exe,{},{},{},PluginWindows::Automatic);
    Model model(data);
    const auto clients=model.inspectClients();
    const auto choice=plugin_client::choose(clients,plugin_client::visible(),{},{});
    const HWND client=choice.target.current();
    require(client && !choice.ambiguous,"Open exactly one installed native Phoenix client and leave it visible");
    const auto ready=[&]{
        wait(app,[&]{return text(control(app,701))==L"Plugins ready" &&
            plugin_client::samePath(text(control(app,603)),choice.target.executable);},
            "The portable manager did not automatically select the open client");
        require(!model.nativeStatus().online && !fs::exists(data/L".local/native/status.json"),
            "Overlay-only use must not report a theme session");
    };
    const auto layer=[&](DWORD pid) {
        LayerProbe result{pid,client};
        require(EnumWindows(findLayer,reinterpret_cast<LPARAM>(&result))!=FALSE,"Could not check worker windows");
        return result;
    };
    const auto checkSprite=[&] {
        auto children=workers(app,exe);
        require(children.size()==1,"Expected a single Oneko worker");
        const DWORD pid=GetProcessId(children.front().get());
        HWND sprite{};
        wait(app,[&]{
            const auto sample=layer(pid);
            sprite=sample.sprite;
            return sprite && sample.count==1 && choice.target.current()==client;
        },"No single click-through sprite inside the running client");
        return sprite;
    };
    ready();
    require(send(control(app,810),LB_GETCOUNT)==1 && text(control(app,811))==L"Enable",
        "The fresh package should list just the disabled bundled plugin");
    click(app,811);
    const HWND first=checkSprite();
    click(app,103);
    click(app,600);
    wait(app,[&]{return IsWindowEnabled(control(app,600))!=FALSE;},"Rescan did not finish");
    ready();
    require(checkSprite()==first,"Rescan replaced or duplicated the running sprite");
    click(app,100);
    require(text(control(app,701))==L"Theme off","An overlay incorrectly reported theme activation");
    close(app);
    require(!IsWindow(first),"Sprite survived manager shutdown");

    launch(app,exe,{},{},{},PluginWindows::MissingSelection);
    wait(app,[&]{return IsWindowEnabled(control(app,600))!=FALSE;},"Inventory did not finish");
    auto pending=workers(app,exe);
    require(pending.size()==1,"The enabled plugin did not resume with a missing selection");
    const DWORD pendingPid=GetProcessId(pending.front().get());
    for (int n=0;n<24;++n) {
        require(layer(pendingPid).count==0,"A manual selection attached to a different client");
        Sleep(60);
    }
    click(app,600);
    ready();
    checkSprite();
    require(WaitForSingleObject(pending.front().get(),0)==WAIT_TIMEOUT,"Rebinding restarted the plugin");
    close(app);

    launch(app,exe,{},{},{},PluginWindows::Automatic);
    ready();
    const auto resumed=checkSprite();
    click(app,811);
    wait(app,[&]{return !IsWindow(resumed) && workers(app,exe).empty();},"Disable left an overlay or worker running");
    close(app);
    std::cout<<"PASS live Phoenix automatic plugin window Oneko bounds click-through rescan manual selection restart cleanup "
             <<utf8(choice.target.executable.parent_path().filename().wstring())<<" dpi="<<GetDpiForWindow(client)<<"\n";
}
}

int wmain(int argc, wchar_t** argv) {
    if (argc != 3) { std::cerr << "Usage: desktop-ui-tests <betterphoenix.exe> <isolated-project-test-workspace>\n"; return 2; }
    try {
        const fs::path executable(argv[1]), inputWorkspace(argv[2]);
        require(executable.is_absolute() && fs::is_regular_file(executable), "Pass the absolute built desktop executable");
        if (inputWorkspace==L"--live-plugins") { verifyLivePlugins(executable); return 0; }
        require(inputWorkspace.is_absolute() && fs::is_directory(inputWorkspace), "Pass an existing absolute project-owned test workspace");
        const auto parent = fs::canonical(inputWorkspace);
        const auto workspace = parent / (L"owned-ui-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64()));
        require(fs::create_directory(workspace), "The isolated owned-app workspace already exists");
        Model model(workspace);
        updates::Manager updateManager(workspace, executable.parent_path(), BETTERPHOENIX_VERSION);
        updates::Settings updateSettings; updateSettings.automatic = false; updateManager.saveSettings(updateSettings);
        OwnedApp app;
        const auto startupMs = launch(app, executable, workspace);
        require(refresh::eligible(true, L"resources-ready", "r", "r", "r", L"2.0.101321"), "Loaded theme cannot refresh");
        require(!refresh::eligible(true, L"parsed", "r", "r", "r", L"2.0.101321") &&
                !refresh::eligible(true, L"presented", "r", "r", "old", L"2.0.101321") &&
                !refresh::eligible(true, L"presented", "r", "other", "r", L"2.0.101321") &&
                !refresh::eligible(true, L"presented", "r", "r", "r", L"2.1.0") &&
                !refresh::eligible(false, L"presented", "r", "r", "r", L"2.0.101321"),
                "Refresh accepted a stale, unsupported, or premature session");
        FILETIME born{}, ended{}, kernel{}, user{};
        require(GetProcessTimes(app.process, &born, &ended, &kernel, &user) != FALSE, "Cannot identify test process");
        const auto created = (std::uint64_t(born.dwHighDateTime) << 32) | born.dwLowDateTime;
        const DWORD appPid = GetProcessId(app.process);
        require(refresh::matches(appPid, created, executable.native()) &&
                !refresh::matches(appPid, created + 1, executable.native()) &&
                !refresh::matches(appPid, created, L"C:\\wrong.exe"), "Window identity mismatch");
        require(!refresh::redraw(app.window, GetCurrentProcessId()), "Wrong PID accepted");
        RECT original{}, after{};
        require(GetWindowRect(app.window, &original) && refresh::redraw(app.window, appPid) &&
                GetWindowRect(app.window, &after) && EqualRect(&original, &after), "Refresh did not restore the window");

        require(IsWindowVisible(control(app, 120)) && !IsWindowVisible(control(app, 400)), "Appearance controls should be visible at startup");
        click(app, 131);
        const std::wstring name = L"UI smoke — 夜の部屋";
        send(control(app, 120), WM_SETTEXT, 0, reinterpret_cast<LPARAM>(name.c_str()));
        send(control(app, 300), TBM_SETPOS, TRUE, 0);
        send(app.window, WM_HSCROLL, MAKEWPARAM(TB_THUMBPOSITION, 0), reinterpret_cast<LPARAM>(control(app, 300)));
        save(app, model, [&](const Theme& theme) { return theme.name == name && theme.colors == preset(1).colors && theme.radiusScale == 0; });

        click(app, 105);
        require(IsWindowVisible(control(app, 820)), "Quick CSS editor not visible");
        send(control(app, 820), WM_SETTEXT, 0, reinterpret_cast<LPARAM>(L":root { --accent: #abc; } .example { color: #abc; }"));
        save(app, model, [](const Theme& theme) { return theme.quickCss == ":root { --accent: #abc; } .example { color: #abc; }"; });
        close(app);
        launch(app, executable, workspace);
        click(app, 105);
        require(text(control(app, 820)) == L":root { --accent: #abc; } .example { color: #abc; }", "Quick CSS source lost across restart");
        send(control(app, 820), WM_SETTEXT, 0, reinterpret_cast<LPARAM>(L".example { color: #101010; }"));
        save(app, model, [](const Theme& theme) { return theme.quickCss == ".example { color: #101010; }"; });
        click(app, 822);
        save(app, model, [](const Theme& theme) { return theme.quickCss.empty(); });
        click(app, 101);
        require(IsWindowVisible(control(app, 400)) && !IsWindowVisible(control(app, 120)), "Background navigation should switch native controls");
        const auto bmp = workspace / L"native image fixture.bmp"; makeBmp(bmp);
        close(app);
        // The explicit CLI path invokes the same App::importImage callback as the
        // file picker/drop handler. This smoke does not synthesize Explorer drops.
        launch(app, executable, workspace, bmp);
        wait(app, [&] { return IsWindowEnabled(control(app, 500)) && text(control(app, 700)).find(L"Image ready:") != std::wstring::npos; }, "The startup image import did not finish decoding");
        save(app, model, [](const Theme& theme) { return !theme.wallpaperAsset.empty(); });
        const auto asset = model.load().wallpaperAsset;
        const auto info = model.imageInfo(asset);
        require(info.width == 8 && info.height == 4 && info.displayName == bmp.filename().wstring() && info.file.extension() == L".png", "The UI image import did not retain normalized PNG metadata");
        const auto malformed = workspace / L"malformed.png";
        { std::ofstream output(malformed, std::ios::binary); output << "not an image"; }
        close(app);
        launch(app, executable, workspace, malformed);
        wait(app, [&] { const auto value = text(control(app, 700)); return IsWindowEnabled(control(app, 500)) && value.find(L"damaged") != std::wstring::npos; }, "Malformed startup image import did not show a decode error");
        save(app, model, [&](const Theme& theme) { return theme.wallpaperAsset == asset; });
        require(model.imageInfo(asset).width == 8, "Failed image upload must preserve the last good asset");
        require(IsWindowVisible(control(app, 402)) && !IsWindowEnabled(control(app, 403)), "Paste or initial Undo state");
        click(app, 305);
        save(app, model, [](const Theme& t) { return t.framing.fit && t.framing.zoom == 1; });
        click(app, 304);
        send(control(app, 303), TBM_SETPOS, TRUE, 200);
        send(app.window, WM_HSCROLL, MAKEWPARAM(TB_THUMBPOSITION, 0), reinterpret_cast<LPARAM>(control(app, 303)));
        const auto px = [&](int value) { return MulDiv(value, GetDpiForWindow(app.window), 96); };
        RECT clientBounds{};
        GetClientRect(app.window, &clientBounds);
        const int centerX = (clientBounds.right + px(198)) / 2;
        send(app.window, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(centerX, px(200)));
        send(app.window, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(centerX - px(50), px(220)));
        send(app.window, WM_LBUTTONUP, 0, MAKELPARAM(centerX - px(50), px(220)));
        save(app, model, [](const Theme& t) { return !t.framing.fit && t.framing.zoom == 2 && t.framing.x > 0.5 && t.framing.y < 0.5; });
        const auto crop = model.load().framing;
        click(app, 401);
        require(!IsWindowEnabled(control(app, 303)), "Zoom should be disabled without a background");
        require(IsWindowEnabled(control(app, 403)), "Background removal must be reversible");
        click(app, 403);
        wait(app, [&] { return IsWindowEnabled(control(app, 500)) && IsWindowEnabled(control(app, 401)) &&
            !IsWindowEnabled(control(app, 403)); }, "Undo did not restore the last background");
        save(app, model, [&](const Theme& t) { return t.wallpaperAsset == asset && t.framing.zoom == 2 && t.framing.x == crop.x && t.framing.y == crop.y; });
        require(send(control(app, 303), TBM_GETPOS) == 200, "Undo restores zoom");
        click(app, 306);
        save(app, model, [](const Theme& t) { return t.framing.centeredFill(); });
        click(app, 401);
        save(app, model, [](const Theme& theme) { return theme.wallpaperAsset.empty(); });

        click(app, 102);
        require(IsWindowVisible(control(app, 810)) && !IsWindowVisible(control(app, 500)), "Plugins navigation should show its native page");
        click(app, 103);
        require(IsWindowVisible(control(app, 605)) && !IsWindowVisible(control(app, 603)) && !IsWindowVisible(control(app, 810)), "Show Connect without raw paths");
        require(text(control(app, 605)) == L"Connect Phoenix", "Client action should use plain language");
        require(IsWindowVisible(control(app, 607)) && text(control(app, 607)) == L"Open Discord normally",
                "Client page should offer a normal launch without opening Advanced");
        click(app, 606);
        require(IsWindowVisible(control(app, 603)) && IsWindowVisible(control(app, 602)), "Advanced should expose installation details");
        wait(app, [&] { return IsWindowEnabled(control(app, 600)) != FALSE; }, "Bounded client inventory did not finish");
        click(app, 100);
        require(IsWindowVisible(control(app, 120)) && !IsWindowVisible(control(app, 603)), "Appearance navigation should restore the theme editor");
        click(app, 104);
        require(IsWindowVisible(control(app, 800)) && IsWindowVisible(control(app, 801)) && !IsWindowVisible(control(app, 603)), "Updates navigation should show native update controls");
        wait(app, [&] { return IsWindowEnabled(control(app, 801)) != FALSE; }, "Offline updater initialization did not finish");
        require(send(control(app, 800), BM_GETCHECK) == BST_UNCHECKED, "Disabled automatic-update preference should persist");
        noFalseReceipt(app);
        PROCESS_MEMORY_COUNTERS memory{}; memory.cb = sizeof(memory);
        require(GetProcessMemoryInfo(app.process, &memory, sizeof(memory)) != FALSE, "Owned process memory metrics are unavailable");
        close(app);

        // A release archive has no checkout metadata. Its marker must also win
        // over this test install's enclosing developer checkout.
        const auto portableInstall = workspace / L"portable install";
        require(fs::create_directory(portableInstall), "The isolated portable install already exists");
        const auto portableExecutable = portableInstall / L"betterphoenix.exe";
        require(fs::copy_file(executable, portableExecutable), "The standalone desktop executable could not be copied");
        { std::ofstream marker(portableInstall / L"portable.flag", std::ios::binary); if (!(marker << "BetterPhoenix portable\n")) throw std::runtime_error("The portable marker could not be written"); }
        const auto portableData = portableInstall / L"data";
        require(!fs::exists(portableData), "The portable data folder must be created by the app itself");
        launch(app, portableExecutable);
        require(fs::is_directory(portableData), "Standalone first launch did not create its adjacent data folder");
        require(fs::canonical(portableData).parent_path() == fs::canonical(portableInstall), "Portable data escaped the owned physical install folder");
        Model portableModel(portableData);
        require(IsWindowVisible(control(app, 810)) && IsWindowEnabled(control(app, 811)), "Opening Plugins directly must populate the page");
        require(send(control(app, 810), LB_GETCOUNT) == 1, "The portable app must discover exactly one bundled plugin");
        require(text(control(app,701))==L"Overlays off","The isolated UI suite must not target live Discord windows");
        const auto bundled = portableData / L".local/bundled/oneko-js";
        require(fs::is_regular_file(bundled / L"assets/oneko.gif") && fs::is_regular_file(bundled / L"assets/oneko-original.js"),
                "Oneko assets must be installed on first launch");
        click(app, 811);
        require(text(control(app, 700)).find(L"Enabled Oneko") == 0, "Enable should start the packaged plugin");
        click(app, 811);
        require(text(control(app, 700)).find(L"Disabled Oneko") == 0, "Disable should stop the packaged plugin");
        require(workers(app, portableExecutable).empty() && !IsWindowVisible(control(app,819)),
                "A disabled plugin started a worker or offered panel focus");
        require(!IsWindowEnabled(control(app, 816)) && !IsWindowEnabled(control(app, 817)), "The bundled plugin cannot be removed");
        require(IsWindowVisible(control(app, 812)) && IsWindowVisible(control(app, 813)), "Add and search must be available");
        const auto filter = [&](const wchar_t* value) {
            send(control(app, 813), WM_SETTEXT, 0, reinterpret_cast<LPARAM>(value));
        };
        fs::create_directories(portableData / L"plugins");
        require(fs::copy_file(inputWorkspace / L"WelcomeBack.plugin.js", portableData / L"plugins/WelcomeBack.plugin.js"),
                "Could not copy the standalone example");
        click(app, 100); click(app, 102);
        require(send(control(app, 810), LB_GETCOUNT) == 2, "Standalone script did not appear beside Oneko");
        filter(L"no matching plugin");
        require(send(control(app, 810), LB_GETCOUNT) == 0 && !IsWindowEnabled(control(app, 811)), "Empty search left actions enabled");
        filter(L"welcome");
        require(send(control(app, 810), LB_GETCOUNT) == 1 && text(control(app, 811)) == L"Enable", "Plugin search or default state");
        click(app, 811);
        wait(app, [&] { return text(control(app, 700)).find(L"Start 1") != std::wstring::npos; }, "First plugin notice");
        require(workers(app, portableExecutable).size() == 1 && IsWindowEnabled(control(app, 814)), "Expected a separate plugin worker");
        click(app, 814);
        wait(app, [&] { return text(control(app, 700)).find(L"Start 2") != std::wstring::npos; }, "Plugin reload lost persistent settings");
        auto script = workers(app, portableExecutable);
        require(script.size() == 1, "Reload leaked or lost the script worker");
        filter(L"oneko");
        click(app, 811);
        require(workers(app, portableExecutable).size() == 2, "Two plugins should have separate workers");
        require(TerminateProcess(script.front().get(), 9) != FALSE, "Could not simulate a fault in our test worker");
        wait(app, [&] { return text(control(app, 700)).find(L"was disabled") != std::wstring::npos; }, "Worker failure not reported");
        require(text(control(app, 811)) == L"Disable", "The sibling plugin was disabled");
        auto survivor = workers(app, portableExecutable);
        require(survivor.size() == 1, "The failed process must leave its sibling running");
        close(app);
        require(WaitForSingleObject(survivor.front().get(), 1000) == WAIT_OBJECT_0, "A plugin outlived the manager");
        launch(app, portableExecutable);
        require(workers(app, portableExecutable).size() == 1, "Only the healthy plugin should resume at restart");
        filter(L"oneko");
        click(app, 811);
        filter(L"welcome");
        require(text(control(app, 811)) == L"Enable", "Crashed plugin was enabled after restart");
        click(app, 811);
        wait(app, [&] { return text(control(app, 700)).find(L"Start 3") != std::wstring::npos; }, "Worker restart lost stored data");
        click(app, 811);
        require(workers(app, portableExecutable).empty(), "Disable did not retire the last worker");
        click(app, 811);
        click(app, 816);
        const auto installed = portableData / L"plugins/WelcomeBack.plugin.js";
        require(!fs::exists(installed) && workers(app, portableExecutable).empty(), "Remove must archive the installed script and stop its worker");
        require(IsWindowEnabled(control(app, 817)) && send(control(app, 810), LB_GETCOUNT) == 0, "Removed script remained in search results");
        { std::ofstream replacement(installed); replacement << "unrelated"; }
        click(app, 817);
        require(fs::file_size(installed) == 9 && IsWindowEnabled(control(app, 817)), "Undo overwrote a replacement file or lost the backup");
        fs::remove(installed);
        click(app, 817);
        require(fs::is_regular_file(installed) && !IsWindowEnabled(control(app, 817)) &&
                text(control(app, 811)) == L"Enable", "Undo must restore the script disabled");
        click(app, 811);
        wait(app, [&] { return text(control(app, 700)).find(L"Start 5") != std::wstring::npos; }, "Undo lost saved settings");
        click(app, 811);
        // A dependency prompt belongs to this disposable manager. Never
        // send input to a dialog found by title alone.
        const auto folder = portableData / L"plugins/linked-example";
        fs::create_directory(folder);
        std::ofstream(folder / L"plugin.json") <<
            R"({"id":"linked-example","name":"Linked example","runtime":"js","entry":"index.js","dependencies":["WelcomeBack"]})";
        std::ofstream(folder / L"index.js") <<
            "module.exports={start(){if(!BdApi.Plugins.isEnabled('WelcomeBack')) throw Error('missing')},stop(){}};";
        click(app, 100); click(app, 102);
        filter(L"linked-example");
        const auto respond = [&](const wchar_t* title, const wchar_t* peer, int answer) {
            require(PostMessageW(control(app, 811), BM_CLICK, 0, 0) != FALSE, "Could not request linked activation");
            HWND dialog{};
            wait(app, [&] {
                HWND candidate = nullptr;
                while ((candidate = FindWindowExW(nullptr, candidate, L"#32770", title))) {
                    DWORD pid{};
                    GetWindowThreadProcessId(candidate, &pid);
                    if (pid == app.pid && GetWindow(candidate, GW_OWNER) == app.window &&
                        IsWindowVisible(candidate) && GetDlgItem(candidate, answer)) {
                        dialog = candidate; return true;
                    }
                }
                return false;
            }, "Linked plugin confirmation did not appear");
            bool named = false;
            HWND label = nullptr;
            while ((label = FindWindowExW(dialog, label, L"Static", nullptr)))
                if (text(label).find(peer) != std::wstring::npos) named = true;
            require(named && LOWORD(send(dialog, DM_GETDEFID)) == IDNO, "Prompt must list affected plugin and default to No");
            send(GetDlgItem(dialog, answer), BM_CLICK);
            wait(app, [&] { return !IsWindow(dialog) && IsWindowEnabled(app.window); }, "Confirmation did not close");
        };
        respond(L"Enable linked plugins?", L"WelcomeBack", IDNO);
        require(workers(app, portableExecutable).empty() && text(control(app,811)) == L"Enable",
                "Cancelling the dependency prompt started a plugin");
        respond(L"Enable linked plugins?", L"WelcomeBack", IDYES);
        wait(app, [&] { return text(control(app,811)) == L"Disable" && workers(app, portableExecutable).size() == 2; },
            "Approved dependency and its consumer did not start");
        filter(L"welcome");
        respond(L"Disable linked plugins?", L"linked-example", IDYES);
        wait(app, [&] { return text(control(app,811)) == L"Enable" && workers(app, portableExecutable).empty(); },
            "Dependent worker survived linked shutdown");
        click(app, 100);
        wait(app, [&] { return IsWindowEnabled(control(app, 801)) != FALSE; }, "Standalone update settings did not initialize offline");
        require(send(control(app, 800), BM_GETCHECK) == BST_CHECKED, "The session-only offline flag must preserve the default automatic-update preference");
        click(app, 132);
        const std::wstring portableName = L"Portable smoke — saved locally";
        send(control(app, 120), WM_SETTEXT, 0, reinterpret_cast<LPARAM>(portableName.c_str()));
        save(app, portableModel, [&](const Theme& theme) { return theme.name == portableName && theme.colors == preset(2).colors; });
        require(fs::is_regular_file(portableData / L".local" / L"theme.json"), "Portable Save did not publish data/.local/theme.json");
        close(app);
        launch(app, portableExecutable);
        click(app, 100);
        require(text(control(app, 120)) == portableName, "Standalone restart did not retain the saved portable theme name");
        require(portableModel.load().colors == preset(2).colors, "Standalone restart did not retain the saved portable palette");
        noFalseReceipt(app);
        close(app);

        launch(app, portableExecutable, {}, {}, inputWorkspace / L"original player" / L"index.tsx");
        filter(L"SpotifyControls");
        const auto imported = portableData / L"plugins/vc-SpotifyControls.vencord.js";
        require(fs::is_regular_file(imported) && send(control(app,810), LB_GETCOUNT) == 1,
                "The portable app did not install the original TSX entry");
        require(workers(app,portableExecutable).empty() && text(control(app,811)) == L"Enable",
                "Imported source ran before Enable");
        click(app,811);
        require(text(control(app,811)) == L"Disable" && workers(app,portableExecutable).size() == 1,
                "Imported source did not start in a worker");
        const auto openSettings = [&] {
            require(IsWindowEnabled(control(app,818)), "No settings for an enabled plugin with declarations");
            click(app,818);
            wait(app, [&] { return text(control(app,700)).empty() &&
                IsWindowVisible(control(app,840)) && IsWindowEnabled(control(app,840)); },
                "The worker did not return settings");
        };
        const auto changeOption = [&](int id) {
            click(app,id);
            wait(app, [&] { return text(control(app,700)) != L"Saving..." && IsWindowEnabled(control(app,830)); },
                "The worker did not acknowledge the change");
        };
        openSettings();
        require(text(control(app,840)) == L"Off" && text(control(app,841)) == L"Off" && text(control(app,842)) == L"On",
                "The plugin's three original defaults were lost");
        changeOption(842);
        require(text(control(app,842)) == L"Off", "Changing the third setting failed");
        click(app,830);
        click(app,814);
        openSettings();
        require(text(control(app,842)) == L"Off", "Reload forgot the third setting");
        click(app,830);
        require(text(control(app,811)) == L"Disable" && workers(app,portableExecutable).size() == 1,
                "Imported source failed to reload");
        close(app);
        launch(app,portableExecutable);
        filter(L"SpotifyControls");
        require(text(control(app,811)) == L"Disable" && workers(app,portableExecutable).size() == 1,
                "Enabled source did not survive a portable restart");
        openSettings();
        require(text(control(app,842)) == L"Off", "Restart forgot the third setting");
        click(app,830);
        click(app,816);
        require(!fs::exists(imported) && workers(app,portableExecutable).empty(),
                "Imported source failed to stop and archive");
        click(app,817);
        require(fs::is_regular_file(imported) && text(control(app,811)) == L"Enable" && workers(app,portableExecutable).empty(),
                "Restored source should remain disabled");
        close(app);

        const auto packageFolder=workspace/L"Folder UI";
        fs::create_directories(packageFolder/L"lib");
        std::ofstream(packageFolder/L"plugin.json") << R"({"id":"folder-ui","name":"Folder UI","api":1,"runtime":"js","entry":"lib/main.cjs","capabilities":4})";
        std::ofstream(packageFolder/L"message.json") << R"({"text":"Folder loaded"})";
        std::ofstream(packageFolder/L"lib/main.cjs") << "const message=require('../message.json').text;"
            "module.exports={start(){BdApi.UI.showToast(message)},stop(){}};";
        launch(app,portableExecutable,{}, {},packageFolder);
        filter(L"Folder UI");
        const auto folderCopy=portableData/L"plugins/Folder UI";
        require(fs::is_regular_file(folderCopy/L"lib/main.cjs") && workers(app,portableExecutable).empty() &&
                text(control(app,811))==L"Enable" && IsWindowEnabled(control(app,816)), "Folder did not install disabled");
        std::ofstream(packageFolder/L"message.json") << "{}";
        click(app,811);
        wait(app,[&]{return text(control(app,700)).find(L"Folder loaded")!=std::wstring::npos;},
             "The original module did not run from its installed copy");
        require(workers(app,portableExecutable).size()==1, "Folder did not start in its own worker");
        std::ofstream(folderCopy/L".my-edits") << "saved";
        click(app,816);
        require(!fs::exists(folderCopy) && workers(app,portableExecutable).empty(), "Folder removal leaked its worker");
        click(app,817);
        require(fs::is_regular_file(folderCopy/L"message.json") && fs::file_size(folderCopy/L".my-edits")==5 &&
                text(control(app,811))==L"Enable" &&
                workers(app,portableExecutable).empty(), "Restored folder lost files or started automatically");
        close(app);

        // A second, unrelated source tree makes hardcoded player options fail.
        // Its own checks and onChange control the available settings.
        const auto probe = workspace / L"settings probe" / L"index.ts";
        fs::create_directories(probe.parent_path());
        {
            std::ofstream out(probe);
            out << R"TS(import { useEffect } from "react";
import definePlugin, { OptionType } from "@utils/types";
import { definePluginSettings } from "@api/Settings";
const settings = definePluginSettings({
    active: { type: OptionType.BOOLEAN, description: "Enable editing", default: false,
        onChange(value) { settings.store.unlocked = value; } },
    greeting: { type: OptionType.STRING, description: "Greeting", default: "Hello" },
    scale: { type: OptionType.NUMBER, description: "Scale", default: 2, min: 1, max: 5 },
    mode: { type: OptionType.SELECT, description: "Mode", options: [
        { label: "One", value: 1 }, { label: "Two", value: 2, default: true }] },
    secret: { type: OptionType.BOOLEAN, description: "Hidden", hidden: true },
    headline: { type: OptionType.STRING, description: "Summary", disabled: true, default: "Original" }
}, {
    greeting: { disabled() { return !this.store.unlocked; },
        isValid(value) { return value.length >= 4 || "At least four letters"; } }
}).withPrivateSettings<{ unlocked: boolean }>();
export default definePlugin({ name: "SettingsProbe", description: "Shared API test", settings,
    patches: [{
        find: "#{intl::USER_PROFILE_ACCOUNT_POPOUT_BUTTON_A11Y_LABEL}",
        replacement: { match: /(AccountPanel),\{/, replace: "$self.Summary,{Wrapped:$1," }
    }],
    PanelWrapper() { throw Error("An undeclared method must never be rendered"); },
    Summary({ Wrapped }) {
        if (typeof Wrapped !== "function") throw Error("Missing declared component prop");
        const { greeting, mode, scale } = settings.use(["greeting", "mode", "scale"]);
        useEffect(() => { settings.store.headline = greeting + " " + mode + " " + scale; }, [greeting, mode, scale]);
        return null;
    }
});
)TS";
            require(out.good(), "Could not write the isolated settings test source");
        }
        launch(app, portableExecutable, {}, {}, probe);
        filter(L"SettingsProbe");
        require(send(control(app,810), LB_GETCOUNT) == 1 && !IsWindowEnabled(control(app,818)),
                "A new plugin must begin disabled");
        click(app,811);
        openSettings();
        require(!IsWindowEnabled(control(app,844)) && text(control(app,844)) == L"Hello",
                "The plugin disabled check did not run");
        changeOption(840);
        require(IsWindowEnabled(control(app,844)), "onChange did not unlock the dependent field");
        send(control(app,844), WM_SETTEXT, 0, reinterpret_cast<LPARAM>(L"no"));
        changeOption(841);
        require(text(control(app,700)) == L"At least four letters", "Custom validation was ignored");
        send(control(app,844), WM_SETTEXT, 0, reinterpret_cast<LPARAM>(L"Hello \"World\""));
        changeOption(841);
        send(control(app,845), WM_SETTEXT, 0, reinterpret_cast<LPARAM>(L"99"));
        changeOption(842);
        require(text(control(app,700)) == L"Choose a valid value.", "Numeric bounds were ignored");
        send(control(app,845), WM_SETTEXT, 0, reinterpret_cast<LPARAM>(L"3.5"));
        changeOption(842);
        click(app,832);
        require(send(control(app,846), CB_GETCURSEL) == 1 && !IsWindowVisible(control(app,842)),
                "Select default or hidden option mismatch");
        send(control(app,846), CB_SETCURSEL, 0);
        changeOption(840);
        require(text(control(app,844)) == L"Hello \"World\" 1 3.5", "settings.use did not update the component");
        click(app,830);
        click(app,814);
        openSettings();
        require(IsWindowEnabled(control(app,844)) && text(control(app,840)) == L"On",
                "Private state did not survive reload");
        click(app,832);
        require(text(control(app,844)) == L"Hello \"World\" 1 3.5" && !IsWindowEnabled(control(app,844)),
                "The plugin did not receive the stored text, select and number before startup");
        close(app);

        const auto physical = fs::canonical(workspace);
        require(physical.parent_path() == parent && physical.filename().wstring().rfind(L"owned-ui-", 0) == 0, "Owned-app cleanup left the isolated workspace");
        fs::remove_all(physical);
        std::cout << "Native desktop UI: PASS (" << checks << " checks; startup " << startupMs << " ms; working set " << memory.WorkingSetSize / 1024 << " KiB; CLI import callback; standalone portable save/restart).\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Native desktop UI failed: " << error.what() << "\n"; return 1;
    }
}
