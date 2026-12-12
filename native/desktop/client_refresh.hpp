// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <windows.h>
#include <cstdint>
#include <string>
#include <cstring>

namespace bp::refresh {
// This build caches entire panels across WM_PAINT and WM_SIZE with identical bounds.
// A real, brief width change invalidates those panels. Never resize on a heartbeat.
inline bool eligible(bool online, const std::wstring& phase, const std::string& saved,
                     const std::string& requested, const std::string& loaded,
                     const std::wstring& version) {
    return online && version == L"2.0.101321" && !saved.empty() &&
           saved == requested && saved == loaded && (phase == L"resources-ready" || phase == L"presented");
}

inline bool matches(DWORD pid, std::uint64_t created, const std::wstring& executable) {
    if (!pid || !created || executable.empty()) return false;
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process) return false;
    wchar_t path[1024]{};
    DWORD length = 1024;
    FILETIME start{}, end{}, kernel{}, user{};
    const bool same = QueryFullProcessImageNameW(process, 0, path, &length) &&
        _wcsicmp(path, executable.c_str()) == 0 && GetProcessTimes(process, &start, &end, &kernel, &user) &&
        ((std::uint64_t(start.dwHighDateTime) << 32) | start.dwLowDateTime) == created;
    CloseHandle(process);
    return same;
}

inline bool redraw(HWND window, DWORD pid) {
    DWORD owner = 0;
    const DWORD thread = GetWindowThreadProcessId(window, &owner);
    if (!thread || !pid || owner != pid || !IsWindowVisible(window) || GetWindow(window, GW_OWNER) ||
        IsZoomed(window) || IsIconic(window) || IsHungAppWindow(window) ||
        !(GetWindowLongPtrW(window, GWL_STYLE) & WS_THICKFRAME)) return false;
    GUITHREADINFO info{sizeof(GUITHREADINFO)};
    if (!GetGUIThreadInfo(thread, &info) || info.hwndMoveSize || info.hwndCapture) return false;
    // IsWindowArranged is unavailable on older Windows builds. Fail closed there.
    using Arranged = BOOL (WINAPI*)(HWND);
    const auto address = GetProcAddress(GetModuleHandleW(L"user32.dll"), "IsWindowArranged");
    Arranged arranged{};
    static_assert(sizeof(arranged) == sizeof(address));
    std::memcpy(&arranged, &address, sizeof(address));
    if (!arranged || arranged(window)) return false;
    RECT original{};
    if (!GetWindowRect(window, &original)) return false;
    const auto width = original.right - original.left, height = original.bottom - original.top;
    if (width < 600 || height < 400) return false;
    constexpr UINT flags = SWP_NOZORDER | SWP_NOMOVE | SWP_NOACTIVATE | SWP_NOOWNERZORDER;
    if (!SetWindowPos(window, nullptr, 0, 0, width + 2, height, flags)) return false;
    Sleep(100);
    RECT current{};
    GetWindowThreadProcessId(window, &owner);
    // Respect any concurrent user resize, close, or change of window state.
    if (owner != pid || !GetWindowRect(window, &current) || IsZoomed(window) || IsIconic(window) ||
        current.right - current.left != width + 2 || current.bottom - current.top != height) return false;
    if (!SetWindowPos(window, nullptr, 0, 0, width, height, flags)) return false;
    return GetWindowRect(window, &current) && EqualRect(&current, &original);
}
}
