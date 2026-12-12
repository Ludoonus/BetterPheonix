// SPDX-License-Identifier: Apache-2.0
// Native plugin host: discovers installed plugin folders under the workspace,
// validates manifests, loads DLLs, and owns the start/stop lifecycle. Desktop
// JavaScript plugins run in workers. Trusted native DLLs share the host process.
#pragma once
#ifndef BETTERPHOENIX_PLUGIN_HOST_HPP
#define BETTERPHOENIX_PLUGIN_HOST_HPP
#include "../plugins/plugin_api.hpp"
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace bp {
namespace fs = std::filesystem;

struct PluginInfo {
    std::wstring id;
    std::wstring name;
    std::wstring version, author;
    std::vector<std::wstring> dependencies;
    bool singleFile = false;
    bool folderPackage = false;
    bool removable() const { return available && (singleFile || folderPackage); }
    uint32_t capabilities = 0;
    fs::path directory;      // <workspace>/plugins/<id>
    fs::path entryFile;      // DLL or original JS source
    std::wstring runtime;    // empty = native DLL; L"js" = shared compat runtime
    fs::path spriteFile;     // original sprite sheet for js plugins
    bool available = false;  // valid, uniquely identified package
    bool enabled = false;    // persisted state
    bool running = false;    // this session
    std::wstring status;     // human-readable last outcome
    HMODULE module = nullptr;
    BPHPluginEntryFn entry = nullptr;
    BPHPluginExitFn exit = nullptr;
    void* hostCtx = nullptr; // per-plugin host context, freed on stop
    void* jsRuntime = nullptr; // bp::compat::JsCompatRuntime for js plugins
    BPHHost host{};          // stable host bridge; valid from start until stop
};

struct PluginPlan {
    std::vector<std::wstring> order;  // Prerequisites first on startup, dependents first on shutdown.
    std::vector<std::wstring> also;   // Other switches that need user confirmation.
    std::wstring error;
};

class PluginHost {
public:
    explicit PluginHost(fs::path workspace, HWND clientWindowResolverContext = nullptr);
    ~PluginHost();
    PluginHost(const PluginHost&) = delete;
    PluginHost& operator=(const PluginHost&) = delete;

    // Scans <workspace>/plugins/<id>/plugin.json. Invalid manifests are
    // reported in each entry's status and skipped at start.
    std::vector<PluginInfo> scan();
    // Starts one plugin by id; returns false with status set on failure.
    bool start(const std::wstring& id);
    // Stops one plugin by id; idempotent.
    void stop(const std::wstring& id);
    void startEnabled();
    std::wstring stopTimedOut();
    std::wstring takeNotice();
    HWND keyboardPanel(const std::wstring& id);
    bool hasSettings(const std::wstring& id);
    std::string editSettings(const std::wstring& id, const std::string& request);
    bool requestSettings(const std::wstring& id, const std::string& request);
    bool pollSettings(const std::wstring& id, std::string& response);
    void setPanelCss(const std::string& css);
    void adoptWorkerRegistry(const std::string& keys);
    void isolateScripts(const fs::path& executable);
    std::wstring status(const std::wstring& id) const;
    std::wstring installScript(const fs::path& source, bool undoRemoval = false);
    fs::path archiveScript(const std::wstring& id);
    bool reload(const std::wstring& id);
    void stopAll();
    // Resolves the visible native Phoenix window for overlay plugins.
    HWND clientWindow() const;
    // Sets the resolver callback (the desktop manager).
    void setClientWindowResolver(std::function<HWND()> resolver) { resolver_ = std::move(resolver); }
    bool getSetting(const std::wstring& id, const std::wstring& key, std::wstring& out) const;
    bool setSetting(const std::wstring& id, const std::wstring& key, const std::wstring& value);
    // Persists the enabled flag and starts/stops the plugin immediately.
    PluginPlan plan(const std::wstring& id, bool enable) const;
    bool setEnabled(const std::wstring& id, bool enabled, const std::vector<std::wstring>& approved = {});

private:
    struct Impl;
    Impl* impl_;
    std::function<HWND()> resolver_;
};

} // namespace bp

#endif // BETTERPHOENIX_PLUGIN_HOST_HPP