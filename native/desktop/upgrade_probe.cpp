// SPDX-License-Identifier: Apache-2.0
// Test binary only. Drive the published and restarted GUIs in one disposable
// portable installation, without adding control switches to either release.
#include "updates.hpp"
#include "../plugins/plugin_store.hpp"
#include <cstdio>
#include <fstream>
#include <stdexcept>

namespace {
namespace fs = std::filesystem;
using namespace bp::updates;
constexpr auto previous = "0.1.4";
constexpr auto theme = L"Upgrade rehearsal";
constexpr auto sheet = L":root { --accent: #aabbcc; }";
void require(bool ok, const char* reason) {
    if (!ok) throw std::runtime_error(reason);
}

void stage(const fs::path& app, const fs::path& build) {
    const auto data = app / L"data";
    const std::string prefix = "https://github.com/Ludoonus/BetterPhoenix/releases/download/v"
        BETTERPHOENIX_VERSION "/";
    Manager manager(data, app, previous, [&](const std::string& url, std::uint64_t limit) {
        fs::path file;
        if (url == releaseEndpoint) file = app.parent_path() / L"release.json";
        else {
            require(url.starts_with(prefix), "Unexpected release URL");
            auto name = url.substr(prefix.size());
            require(!name.empty() && name.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789.-") ==
                std::string::npos && name != "." && name != "..", "Invalid release filename");
            file = build / L"dist" / name;
        }
        const auto size = fs::file_size(file);
        require(size <= limit && fs::canonical(file) == file, "Invalid test response");
        HttpResponse response{200, std::vector<std::uint8_t>(static_cast<size_t>(size))};
        std::ifstream stream(file, std::ios::binary);
        require(!!stream.read(reinterpret_cast<char*>(response.body.data()), static_cast<std::streamsize>(size)),
                "Failed to read test response");
        return response;
    });
    require(!manager.settings().automatic && !manager.pending(), "Unexpected initial update preferences");
    const auto check = manager.check();
    require(check.state == State::Available && check.release.version == BETTERPHOENIX_VERSION,
            "Expected a newer candidate release");
    const auto pending = manager.stage(check.release);
    require(pending.files.size() == 8 && manager.pending() && !manager.settings().automatic,
            "The production manager did not stage all eight files");
    bp::addon::Store storage(data);
    require(storage.save(L"js:oneko-js", {}, {{"Lupgrade-fixture", "preserve me"}}), "Cannot seed plugin settings");
}

struct Desktop {
    DWORD pid;
    HANDLE process;
    HWND window = nullptr;
    ~Desktop() { if (process) CloseHandle(process); }
    static BOOL CALLBACK find(HWND candidate, LPARAM parameter) {
        auto& app = *reinterpret_cast<Desktop*>(parameter);
        DWORD owner{};
        GetWindowThreadProcessId(candidate, &owner);
        if (owner != app.pid || !IsWindowVisible(candidate)) return TRUE;
        wchar_t name[128]{};
        GetClassNameW(candidate, name, 128);
        if (std::wstring(name) != L"BetterPhoenix.Desktop") return TRUE;
        app.window = candidate;
        return FALSE;
    }
    template<class F> void wait(F ready, const char* reason) const {
        const auto start = GetTickCount64();
        for (;;) {
            require(WaitForSingleObject(process, 0) == WAIT_TIMEOUT, "Desktop exited unexpectedly");
            if (ready()) return;
            require(GetTickCount64() - start < 10000, reason);
            Sleep(25);
        }
    }
    void connect(const fs::path& app) {
        wchar_t image[32768]{};
        DWORD size = static_cast<DWORD>(std::size(image));
        require(process && QueryFullProcessImageNameW(process, 0, image, &size) &&
                fs::canonical(image) == app / L"betterphoenix.exe", "Wrong desktop process");
        wait([&] {
            EnumWindows(find, reinterpret_cast<LPARAM>(this));
            return window && GetDlgItem(window, 500);
        }, "No visible desktop window");
    }
    HWND control(int id) const {
        DWORD owner{};
        HWND item = GetDlgItem(window, id);
        require(item && GetWindowThreadProcessId(item, &owner) && owner == pid, "Missing desktop control");
        return item;
    }
    bool enabled(int id) const { return IsWindowEnabled(control(id)) != FALSE; }
    LRESULT send(int id, UINT msg, WPARAM w = 0, LPARAM l = 0) const {
        DWORD_PTR value{};
        require(SendMessageTimeoutW(control(id), msg, w, l, SMTO_BLOCK | SMTO_ABORTIFHUNG, 3000, &value) != 0,
                "Desktop control did not respond");
        return static_cast<LRESULT>(value);
    }
    void click(int id) const {
        wait([&] { return enabled(id) && IsWindowVisible(control(id)); }, "Desktop button unavailable");
        send(id, BM_CLICK);
    }
    void set(int id, const wchar_t* value) const {
        require(send(id, WM_SETTEXT, 0, reinterpret_cast<LPARAM>(value)) != 0, "Could not edit field");
    }
    std::wstring text(int id) const {
        wchar_t value[256]{};
        send(id, WM_GETTEXT, std::size(value), reinterpret_cast<LPARAM>(value));
        return value;
    }
    void close() const {
        require(PostMessageW(window, WM_CLOSE, 0, 0) && WaitForSingleObject(process, 6000) == WAIT_OBJECT_0,
                "Could not close test desktop");
    }
    void save(const fs::path& app) const {
        wait([&] { return enabled(401) && enabled(500); }, "Published app failed to import the background");
        click(100);
        set(120, theme);
        click(500);
        wait([&] { return enabled(500) && fs::is_regular_file(app / L"data/.local/theme.json"); },
             "Theme not saved");
        click(104);
        wait([&] { return enabled(800); }, "Update preferences unavailable");
        require(send(800, BM_GETCHECK) == BST_CHECKED, "Unexpected update default");
        click(800);
        Manager manager(app / L"data", app, previous);
        wait([&] { return enabled(800) && !manager.settings().automatic; }, "Opt-out did not persist");
    }
    void restart() const {
        wait([&] { return enabled(802); }, "Published app rejected the staged update");
        require(send(800, BM_GETCHECK) == BST_UNCHECKED, "Update opt-out lost before restart");
        click(802);
    }
    void inspect(const fs::path& app) const {
        click(100);
        wait([&] { return text(120) == theme; }, "Saved theme missing on restart");
        click(101);
        require(enabled(401), "Saved background missing on restart");
        click(105);
        require(text(820) == sheet, "Quick CSS missing on restart");
        click(102);
        set(813, L"Rehearsal plugin");
        wait([&] { return send(810, LB_GETCOUNT) == 1 && enabled(811) && text(811) == L"Enable"; },
             "User plugin is missing, enabled or shadowed");
        click(811);
        wait([&] { return enabled(811) && text(811) == L"Disable"; }, "Preserved plugin could not start");
        click(811);
        wait([&] { return enabled(811) && text(811) == L"Enable"; }, "Preserved plugin could not stop");
        click(104);
        wait([&] { return enabled(800); }, "Updated app did not load preferences");
        require(send(800, BM_GETCHECK) == BST_UNCHECKED && !enabled(802), "Unexpected update state after restart");
        bp::addon::Store storage(app / L"data");
        const auto values = storage.load(L"js:oneko-js");
        require(values.at("Lupgrade-fixture") == "preserve me" && values.at("Lupgrade-readback") == "recovered",
                "The user plugin failed to read and persist its data");
    }
};
}

int wmain(int argc, wchar_t** argv) {
    try {
        require(argc >= 2, "Missing probe action");
        const auto build = fs::canonical(argv[0]).parent_path();
        const auto app = fs::canonical(fs::current_path());
        const auto test = app.parent_path();
        require(app.filename() == L"BetterPhoenix" && test.filename().wstring().starts_with(L"upgrade-") &&
                test.parent_path() == build / L"verification" && fs::is_regular_file(app / L"portable.flag") &&
                fs::canonical(app / L"data") == app / L"data", "Expected an isolated portable workspace");
        const std::wstring action(argv[1]);
        if (action == L"stage") { stage(app, build); return 0; }
        require(argc == 3, "Missing owned PID");
        const DWORD pid = std::stoul(argv[2]);
        Desktop desktop{pid, OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, pid)};
        desktop.connect(app);
        if (action == L"restart") { desktop.restart(); return 0; }
        if (action == L"save") desktop.save(app);
        else if (action == L"inspect") desktop.inspect(app);
        else require(action == L"close", "Unknown probe action");
        desktop.close();
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "Upgrade probe failed: %s\n", error.what());
        return 1;
    }
}
