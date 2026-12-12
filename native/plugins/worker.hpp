// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "host.hpp"
#include "panel_limits.hpp"
#include <optional>
#include <algorithm>
#include <cstdint>
#include <memory>

namespace bp::addon {

// One private, inherited, page-backed mapping per child. The parent writes
// identity before launch and updates the client window only on status changes.
// This is fault containment, not a sandbox for arbitrary native code.
struct Channel {
    DWORD protocol;
    wchar_t id[257], entry[1024], error[512], notice[513];
    DWORD capabilities, hasSettings;
    // State 0 is idle, 1 gives the worker ownership, 2 returns it to the manager.
    volatile LONG settingsState;
    char settings[65536];
    // A single writer and a single reader. A newer preview may replace an
    // unread one. Neither process waits on a suspended or exiting peer.
    enum : LONG { idle, writing, readyCss, reading };
    volatile LONG cssState;
    char css[maxPanelCssBytes+1];
    bool publishCss(const std::string& sheet) {
        if (sheet.size()>maxPanelCssBytes) return false;
        if (InterlockedCompareExchange(&cssState,writing,idle)!=idle &&
            InterlockedCompareExchange(&cssState,writing,readyCss)!=readyCss) return false;
        memcpy(css,sheet.c_str(),sheet.size()+1);
        InterlockedExchange(&cssState,readyCss);
        return true;
    }
    void receiveCss(PluginHost& host) {
        if (cssState!=readyCss || InterlockedCompareExchange(&cssState,reading,readyCss)!=readyCss) return;
        std::string sheet(css,strnlen_s(css,std::size(css)));
        InterlockedExchange(&cssState,idle);
        host.setPanelCss(sheet);
    }
    // Manager -> worker only. Keys are UTF-8, separated by NUL. Replace a
    // pending snapshot as a unit, never block the UI waiting for a reader.
    enum : LONG { registryIdle, registryWriting, registryReady, registryReading };
    volatile LONG registryState;
    DWORD registrySize;
    char registry[64 * 1024];
    bool publishRegistry(const std::string& keys) {
        if (keys.size() > sizeof(registry)) return false;
        if (InterlockedCompareExchange(&registryState, registryWriting, registryIdle) != registryIdle &&
            InterlockedCompareExchange(&registryState, registryWriting, registryReady) != registryReady) return false;
        registrySize = static_cast<DWORD>(keys.size());
        memcpy(registry, keys.data(), keys.size());
        InterlockedExchange(&registryState, registryReady);
        return true;
    }
    void receiveRegistry(PluginHost& host) {
        if (registryState != registryReady ||
            InterlockedCompareExchange(&registryState, registryReading, registryReady) != registryReady) return;
        std::string keys(registry, (std::min)(sizeof(registry), static_cast<size_t>(registrySize)));
        InterlockedExchange(&registryState, registryIdle);
        host.adoptWorkerRegistry(keys);
    }
    volatile LONG ready, stopping, hasNotice, panel;
    volatile LONG64 client, lastTick;
    void bind(HWND window) {
        DWORD pid = 0;
        if (window) GetWindowThreadProcessId(window, &pid);
        const auto pair = (static_cast<ULONG64>(pid) << 32) | HandleToUlong(window);
        InterlockedExchange64(&client, static_cast<LONG64>(pair));
    }
    HWND resolve() {
        const auto pair = static_cast<ULONG64>(InterlockedCompareExchange64(&client, 0, 0));
        const auto window = reinterpret_cast<HWND>(static_cast<ULONG_PTR>(static_cast<DWORD>(pair)));
        DWORD pid = 0;
        if (!window || !GetWindowThreadProcessId(window, &pid) || pid != pair >> 32) return nullptr;
        return window;
    }
    void publish(const std::wstring& text) {
        if (text.empty() || InterlockedCompareExchange(&hasNotice, 0, 0)) return;
        wcsncpy_s(notice, text.c_str(), _TRUNCATE);
        InterlockedExchange(&hasNotice, 1);
    }
};

struct Mapping {
    HANDLE handle = nullptr;
    Channel* data = nullptr;
    ~Mapping() {
        if (data) UnmapViewOfFile(data);
        if (handle) CloseHandle(handle);
    }
    bool attach(HANDLE h) {
        handle = h;
        if (!handle) return false;
        data = static_cast<Channel*>(MapViewOfFile(h, FILE_MAP_WRITE, 0, 0, sizeof(Channel)));
        return data != nullptr;
    }
};

class Worker {
    Mapping mapping_;
    std::optional<std::string> pendingCss_, pendingRegistry_;
    HANDLE job_ = nullptr, process_ = nullptr;
public:
    Worker() = default;
    Worker(const Worker&) = delete;
    Worker& operator=(const Worker&) = delete;
    ~Worker() {
        if (process_ && WaitForSingleObject(process_, 0) == WAIT_TIMEOUT) {
            InterlockedExchange(&mapping_.data->stopping, 1);
            WaitForSingleObject(process_, 850);
        }
        // Only our per-plugin job is closed. A hung child cannot outlive it.
        if (job_) CloseHandle(job_);
        if (process_) {
            WaitForSingleObject(process_, 250);
            CloseHandle(process_);
        }
    }

    bool launch(const fs::path& app, const fs::path& workspace, PluginInfo& p, HWND client,
                const std::string& css, const std::string& registry) {
        p.status = L"Could not start an isolated plugin process.";
        SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
        if (!mapping_.attach(CreateFileMappingW(INVALID_HANDLE_VALUE, &sa, PAGE_READWRITE,
                0, sizeof(Channel), nullptr))) return false;
        auto& channel = *mapping_.data;
        channel.protocol = 5;
        if (!channel.publishRegistry(registry)) {
            p.status = L"Enabled plugin names exceed the 64 KiB worker limit.";
            return false;
        }
        if (!css.empty() && !channel.publishCss(css)) return false;
        const auto file = p.entryFile.lexically_relative(workspace).wstring();
        if (file.empty() || file.size() >= std::size(channel.entry) || p.id.size() >= std::size(channel.id)) {
            p.status = L"Plugin ID or entry path is too long.";
            return false;
        }
        wcscpy_s(channel.id, p.id.c_str());
        wcscpy_s(channel.entry, file.c_str());
        channel.capabilities = p.capabilities;
        channel.bind(client);
        job_ = CreateJobObjectW(nullptr, nullptr);
        if (!job_) return false;
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limit{};
        limit.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE |
            JOB_OBJECT_LIMIT_ACTIVE_PROCESS | JOB_OBJECT_LIMIT_PROCESS_MEMORY;
        limit.BasicLimitInformation.ActiveProcessLimit = 1;
        limit.ProcessMemoryLimit = 160u * 1024 * 1024;
        if (!SetInformationJobObject(job_, JobObjectExtendedLimitInformation, &limit, sizeof(limit))) return false;

        STARTUPINFOEXW start{};
        start.StartupInfo.cb = sizeof(start);
        SIZE_T size = 0;
        InitializeProcThreadAttributeList(nullptr, 2, 0, &size);
        if (!size) return false;
        auto bytes = std::make_unique<BYTE[]>(size);
        start.lpAttributeList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(bytes.get());
        if (!InitializeProcThreadAttributeList(start.lpAttributeList, 2, 0, &size)) return false;
        auto command = L"\"" + app.wstring() + L"\" --plugin-worker " +
            std::to_wstring(reinterpret_cast<ULONG_PTR>(mapping_.handle));
        PROCESS_INFORMATION info{};
        const bool created = UpdateProcThreadAttribute(start.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
                &mapping_.handle, sizeof(HANDLE), nullptr, nullptr) &&
            UpdateProcThreadAttribute(start.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_JOB_LIST,
                &job_, sizeof(HANDLE), nullptr, nullptr) &&
            CreateProcessW(app.c_str(), command.data(), nullptr, nullptr, TRUE,
                EXTENDED_STARTUPINFO_PRESENT, nullptr, workspace.c_str(), &start.StartupInfo, &info);
        DeleteProcThreadAttributeList(start.lpAttributeList);
        if (!created) return false;
        CloseHandle(info.hThread);
        process_ = info.hProcess;
        const auto deadline = GetTickCount64() + 1800;
        while (InterlockedCompareExchange(&channel.ready, 0, 0) == 0 && GetTickCount64() < deadline)
            if (WaitForSingleObject(process_, 8) != WAIT_TIMEOUT) break;
        const LONG ready = InterlockedCompareExchange(&channel.ready, 0, 0);
        if (ready != 1) {
            p.status = ready == -1 && channel.error[0] ? std::wstring(channel.error, wcsnlen_s(channel.error, std::size(channel.error)))
                                        : L"The plugin stopped during startup or took too long.";
            return false;
        }
        return true;
    }

    HWND keyboardPanel() const {
        auto& c=*mapping_.data;
        const auto panel=static_cast<HWND>(LongToHandle(InterlockedCompareExchange(&c.panel,0,0)));
        if (!panel || !IsWindowVisible(panel) || WaitForSingleObject(process_,0)!=WAIT_TIMEOUT) return nullptr;
        const auto client=c.resolve();
        DWORD pid{};
        if (!client || GetPropW(panel,L"BetterPhoenix.LayerClient")!=client ||
            !IsWindowVisible(client) || IsIconic(client) || !GetWindowThreadProcessId(panel,&pid) ||
            pid!=GetProcessId(process_)) return nullptr;
        return panel;
    }

    bool hasSettings() const { return mapping_.data->hasSettings != 0; }

    bool requestSettings(const std::string& request) {
        auto& c = *mapping_.data;
        if (!hasSettings() || request.size() >= sizeof(c.settings) ||
            InterlockedCompareExchange(&c.settingsState, 0, 0) == 1) return false;
        // Starting a new request also discards any abandoned reply.
        memcpy(c.settings, request.c_str(), request.size() + 1);
        InterlockedExchange(&c.settingsState, 1);
        return true;
    }

    bool pollSettings(std::string& result) {
        auto& c = *mapping_.data;
        if (InterlockedCompareExchange(&c.settingsState, 0, 0) != 2) return false;
        result.assign(c.settings, strnlen_s(c.settings, sizeof(c.settings)));
        InterlockedExchange(&c.settingsState, 0);
        return true;
    }

    void setPanelCss(const std::string& css) {
        if (mapping_.data->publishCss(css)) pendingCss_.reset();
        else pendingCss_=css;
    }
    void setRegistry(const std::string& keys) {
        if (mapping_.data->publishRegistry(keys)) pendingRegistry_.reset();
        else pendingRegistry_ = keys;
    }
    bool healthy(HWND client) {
        if (WaitForSingleObject(process_, 0) != WAIT_TIMEOUT) return false;
        auto& channel = *mapping_.data;
        channel.bind(client);
        if (pendingRegistry_ && channel.publishRegistry(*pendingRegistry_)) pendingRegistry_.reset();
        if (pendingCss_ && channel.publishCss(*pendingCss_)) pendingCss_.reset();
        const auto tick = static_cast<ULONGLONG>(InterlockedCompareExchange64(&channel.lastTick, 0, 0));
        return GetTickCount64() - tick < 5000;
    }

    std::wstring takeNotice() {
        auto& c = *mapping_.data;
        if (!InterlockedCompareExchange(&c.hasNotice, 0, 0)) return {};
        std::wstring text(c.notice, wcsnlen_s(c.notice, std::size(c.notice)));
        InterlockedExchange(&c.hasNotice, 0);
        return text;
    }
};

inline int runWorker(HANDLE handle) {
    Mapping mapping;
    if (!mapping.attach(handle)) return 2;
    auto& c = *mapping.data;
    if (c.protocol != 5 || c.id[std::size(c.id) - 1] || c.entry[std::size(c.entry) - 1]) return 2;
    const auto fail = [&](const std::wstring& message) {
        wcsncpy_s(c.error, message.c_str(), _TRUNCATE);
        InterlockedExchange(&c.ready, -1);
        return 1;
    };
    try {
        const auto workspace = fs::current_path();
        const std::wstring id = c.id;
        PluginHost host(workspace);
        host.setClientWindowResolver([&] { return c.resolve(); });
        const auto plugins = host.scan();
        const auto selected = std::find_if(plugins.begin(), plugins.end(), [&](const PluginInfo& p) {
            return p.id == id && p.available && p.runtime == L"js" && p.capabilities == c.capabilities &&
                p.entryFile.lexically_relative(workspace) == fs::path(c.entry);
        });
        if (selected == plugins.end()) return fail(L"Plugin changed. Refresh the plugin list.");
        c.receiveRegistry(host);
        c.receiveCss(host);
        if (!host.start(id)) return fail(host.status(id));
        c.hasSettings = host.hasSettings(id);
        c.publish(host.takeNotice());
        InterlockedExchange64(&c.lastTick, GetTickCount64());
        InterlockedExchange(&c.ready, 1);
        MSG message{};
        while (!InterlockedCompareExchange(&c.stopping, 0, 0) && GetMessageW(&message, nullptr, 0, 0) > 0) {
            c.receiveRegistry(host);
            TranslateMessage(&message);
            DispatchMessageW(&message);
            if (message.message != WM_TIMER) continue;
            InterlockedExchange64(&c.lastTick, GetTickCount64());
            if (!host.stopTimedOut().empty()) return 3;
            c.receiveCss(host);
            InterlockedExchange(&c.panel,HandleToLong(host.keyboardPanel(id)));
            if (InterlockedCompareExchange(&c.settingsState, 0, 0) == 1) {
                const std::string request(c.settings, strnlen_s(c.settings, sizeof(c.settings)));
                const auto response = host.editSettings(id, request);
                if (response.size() < sizeof(c.settings))
                    memcpy(c.settings, response.c_str(), response.size() + 1);
                else c.settings[0] = 0;
                InterlockedExchange(&c.settingsState, 2);
            }

            if (!InterlockedCompareExchange(&c.hasNotice, 0, 0)) c.publish(host.takeNotice());
        }
        host.stopAll();
        return 0;
    } catch (...) { return fail(L"Plugin worker failed. Check its package and settings."); }
}

} // namespace bp::addon
