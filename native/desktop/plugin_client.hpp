// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "core.hpp"
#include <dwmapi.h>
#include <algorithm>

namespace bp::plugin_client {
// A panel can follow an ordinary Phoenix window. It never needs a theme
// revision, a renderer heartbeat or a change to the Discord process.
struct Window {
    HWND handle{};
    DWORD pid{};
    std::uint64_t created{};
    fs::path executable;
    std::int64_t area{};

    HWND current() const {
        DWORD owner{};
        return handle && GetWindowThreadProcessId(handle,&owner) && owner==pid &&
            IsWindowVisible(handle) && !IsIconic(handle) && !GetWindow(handle,GW_OWNER) ? handle : nullptr;
    }
};
inline bool samePath(const fs::path& a,const fs::path& b) {
    return !a.empty() && !b.empty() && _wcsicmp(a.c_str(),b.c_str())==0;
}

inline bool inspect(HWND hwnd,Window& out) {
    if (!IsWindowVisible(hwnd) || IsIconic(hwnd) || GetWindow(hwnd,GW_OWNER)) return false;
    wchar_t name[48]{};
    if (!GetClassNameW(hwnd,name,static_cast<int>(std::size(name))) || wcscmp(name,L"Zed::Window")) return false;
    RECT box{};
    DWORD cloaked{},pid{};
    if (!GetClientRect(hwnd,&box) || box.right<=0 || box.bottom<=0 ||
        (SUCCEEDED(DwmGetWindowAttribute(hwnd,DWMWA_CLOAKED,&cloaked,sizeof(cloaked))) && cloaked) ||
        !GetWindowThreadProcessId(hwnd,&pid) || !pid) return false;
    HANDLE process=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);
    if (!process) return false;
    wchar_t file[4096]{};
    DWORD length=static_cast<DWORD>(std::size(file));
    FILETIME created{},exit{},kernel{},user{};
    const bool known=QueryFullProcessImageNameW(process,0,file,&length) &&
        GetProcessTimes(process,&created,&exit,&kernel,&user);
    CloseHandle(process);
    if (!known) return false;
    out={hwnd,pid,(std::uint64_t(created.dwHighDateTime)<<32)|created.dwLowDateTime,
        file,static_cast<std::int64_t>(box.right)*box.bottom};
    return out.created && out.current();
}

inline std::vector<Window> visible() {
    std::vector<Window> windows;
    const auto complete=EnumWindows([](HWND hwnd,LPARAM data) -> BOOL {
        try {
            Window candidate;
            if (inspect(hwnd,candidate))
                reinterpret_cast<std::vector<Window>*>(data)->push_back(std::move(candidate));
            return TRUE;
        } catch (...) { return FALSE; }
    },reinterpret_cast<LPARAM>(&windows));
    if (!complete) windows.clear();
    return windows;
}

struct Choice {
    Window target;
    bool ambiguous=false;
    bool unknownBuild=false;
};

// The inventory has already checked the packaging manifest, x64 image,
// version directory and Electron markers. Never trust the window class alone.
inline Choice choose(const std::vector<ClientInfo>& installs,const std::vector<Window>& windows,
                     const fs::path& manual,const NativeStatus& renderer) {
    Choice choice;
    for (const auto& w:windows) {
        if (!w.handle || !w.pid || !w.created || w.area<=0) continue;
        if (!manual.empty() && !samePath(manual,w.executable)) continue;
        if (renderer.online && (w.pid!=renderer.pid ||
            (renderer.processCreationTime && w.created!=renderer.processCreationTime))) continue;
        const auto match=std::find_if(installs.begin(),installs.end(),[&](const ClientInfo& client) {
            return client.x64 && client.kind==L"native-candidate" && samePath(w.executable,client.executable);
        });
        if (match==installs.end()) {
            if (w.executable.parent_path().filename().native().starts_with(L"phoenix-")) choice.unknownBuild=true;
            continue;
        }
        if (choice.target.handle && (w.pid!=choice.target.pid || w.created!=choice.target.created)) {
            choice.ambiguous=true;
            continue;
        }
        if (w.area>choice.target.area) choice.target=w;
    }
    if (choice.ambiguous) choice.target={};
    return choice;
}
} // namespace bp::plugin_client
