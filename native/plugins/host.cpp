// SPDX-License-Identifier: Apache-2.0
#include "host.hpp"
#include "music.hpp"
#include "plugin_store.hpp"
#include "folder_package.hpp"
#include "worker.hpp"
#include <memory>
#include "compat/js_compat.hpp"
#include "compat/source_import.hpp"
#include <fstream>
#include <list>
#include <set>
#include <algorithm>
#include <cctype>
#include <iterator>

#pragma comment(lib, "user32.lib")

namespace bp {

namespace {

std::wstring narrowToWide(const std::string& text) {
    if (text.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, nullptr, 0);
    std::wstring out(n > 0 ? n - 1 : 0, L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, out.data(), n);
    return out;
}

std::string wideToNarrow(const std::wstring& text) {
    if (text.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), -1, nullptr, 0, nullptr, nullptr);
    std::string out(n > 0 ? n - 1 : 0, '\0');
    if (n > 0) WideCharToMultiByte(CP_UTF8, 0, text.c_str(), -1, out.data(), n, nullptr, nullptr);
    return out;
}

// Isolated so callers keep C++ objects without SEH conflicts (C2712).
bool callEntry(BPHPluginEntryFn entry, const BPHHost* host, const BPHManifest* manifest) {
    __try { return entry(host, manifest); } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
void callExit(BPHPluginExitFn exit) {
    __try { if (exit) exit(); } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

struct HostCtx { PluginInfo* info; PluginHost* host; };

void copyWide(wchar_t* dst, size_t dstChars, const wchar_t* src) {
    size_t i = 0;
    for (; i + 1 < dstChars && src[i]; ++i) dst[i] = src[i];
    dst[i] = L'\0';
}

bool isScript(const fs::path& file) {
    if (vencord::generated(file)) return true;
    const auto name = file.filename().wstring();
    constexpr wchar_t suffix[] = L".plugin.js";
    return name.size() > std::size(suffix) - 1 &&
        !_wcsicmp(name.c_str() + name.size() - (std::size(suffix) - 1), suffix);
}

PluginInfo scriptInfo(const fs::path& file) {
    PluginInfo info;
    info.runtime = L"js";
    info.capabilities = BPH_CAP_OVERLAY | BPH_CAP_SETTINGS;
    info.directory = file.parent_path();
    info.entryFile = file;
    info.singleFile = true;
    info.name = file.stem().stem().wstring();
    std::error_code ec;
    if (fs::file_size(file, ec) > 8 * 1024 * 1024 || ec) {
        info.status = L"Script is unreadable or larger than 8 MiB";
        return info;
    }
    std::ifstream input(file, std::ios::binary);
    std::string header(8192, '\0');
    input.read(header.data(), static_cast<std::streamsize>(header.size()));
    header.resize(static_cast<size_t>(input.gcount()));
    const auto start = header.find("/**");
    const auto end = header.find("*/", start);
    if (start == std::string::npos || end == std::string::npos) {
        info.status = L"Expected a BetterDiscord metadata header";
        return info;
    }
    const auto field = [&](std::string tag) {
        const auto at = header.find(tag, start);
        if (at >= end) return std::wstring();
        const auto first = header.find_first_not_of(" \t", at + tag.size());
        if (first >= end) return std::wstring();
        auto part = header.substr(first, std::min(end, header.find_first_of("\r\n", first)) - first);
        part.erase(part.find_last_not_of(" \t") + 1);
        return narrowToWide(part);
    };
    info.id = field("@name ");
    info.version = field("@version ");
    info.author = field("@author ");
    if (vencord::generated(file)) {
        const auto names = field("@dependencies ");
        for (size_t first = 0; first < names.size();) {
            const auto comma = names.find(L',', first);
            const auto name = names.substr(first, comma - first);
            if (name.empty() || name.size() > 80 || info.dependencies.size() >= 32 ||
                name.find_first_not_of(L"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.- ") != name.npos) {
                info.status = L"Invalid dependency list. Import the original source again.";
                return info;
            }
            info.dependencies.push_back(name);
            if (comma == names.npos) break;
            first = comma + 1;
        }
    }
    if (vencord::generated(file)) {
        const auto media = field("@media ");
        if (media == L"playback" || media == L"read") info.capabilities |= BPH_CAP_MEDIA_READ;
        if (media == L"playback") info.capabilities |= BPH_CAP_MEDIA_CONTROL;
    }
    if (info.id.empty() || info.id.size() > 128) {
        info.status = L"Missing or invalid @name";
        return info;
    }
    const auto sprite = vencord::generated(file) ? field("@sprite ") : vencord::cachedSprite(header);
    if (!sprite.empty() && vencord::registeredSprite(sprite)) {
        const auto cache = info.directory.parent_path() / L".local" / L"bundled";
        info.spriteFile = cache / sprite;
        if (!fs::is_regular_file(info.spriteFile)) info.spriteFile = info.directory / sprite;
    }
    info.name = info.id;
    info.available = true;
    return info;
}

std::wstring switchOwner(const PluginInfo& p, const fs::path& workspace) {
    // The activation belongs to this installation, independent from saved settings.
    const auto file = p.entryFile.lexically_relative(workspace).generic_wstring();
    return L"enabled:" + std::to_wstring(p.capabilities) + L":" + std::to_wstring(p.id.size()) +
        L":" + p.id + L":" + p.runtime + L":" + file;
}

} // namespace

struct PluginHost::Impl {
    fs::path workspace;
    std::list<PluginInfo> plugins;
    fs::path workerApp;
    std::string panelCss;
    std::map<std::wstring, std::unique_ptr<addon::Worker>> workers;

    std::set<std::string> enabledKeys;
    std::string packedKeys, lastPublished;
    bool workerRegistry = false;

    // Snapshot configuration, independent of the order in which workers
    // start. Only single-file addons have an unambiguous file alias.
    void refreshRegistry(bool publish = true) {
        if (workerRegistry) return;
        std::set<std::string> keys;
        std::set<std::wstring> ids;
        for (const auto& p : plugins) ids.insert(p.id);
        for (const auto& p : plugins) {
            if (!p.available || !p.enabled) continue;
            keys.insert(wideToNarrow(p.id));
            if (p.singleFile) {
                const auto file = p.entryFile.filename().wstring();
                if (!ids.contains(file)) keys.insert(wideToNarrow(file));
            }
        }
        if (enabledKeys != keys) {
            enabledKeys.swap(keys);
            packedKeys.clear();
            for (const auto& key : enabledKeys) {
                packedKeys.append(key);
                packedKeys.push_back('\0');
            }
        }
        if (publish && packedKeys != lastPublished) {
            for (auto& [id, worker] : workers) worker->setRegistry(packedKeys);
            lastPublished = packedKeys;
        }
    }

    explicit Impl(fs::path ws) : workspace(std::move(ws)) {}
    fs::path root() const { return workspace / L"plugins"; }
    PluginInfo* byId(const std::wstring& id) {
        for (auto& p : plugins) if (p.id == id) return &p;
        return nullptr;
    }
};

PluginHost::PluginHost(fs::path workspace, HWND)
    : impl_(new Impl(std::move(workspace))) {}

void PluginHost::setPanelCss(const std::string& css) {
    if (css.size()>maxPanelCssBytes || css.find('\0')!=std::string::npos)
        throw std::runtime_error("Invalid compiled plugin stylesheet.");
    if (impl_->panelCss==css) return;
    impl_->panelCss=css;
    for (auto& [id,worker] : impl_->workers) worker->setPanelCss(css);
    for (const auto& p : impl_->plugins)
        if (p.jsRuntime) static_cast<compat::JsCompatRuntime*>(p.jsRuntime)->setPanelCss(css);
}

void PluginHost::adoptWorkerRegistry(const std::string& keys) {
    impl_->workerRegistry = true;
    impl_->enabledKeys.clear();
    for (size_t start = 0; start < keys.size();) {
        const auto end = keys.find('\0', start);
        if (end == std::string::npos) break;
        impl_->enabledKeys.emplace(keys, start, end - start);
        start = end + 1;
    }
}

void PluginHost::isolateScripts(const fs::path& executable) { impl_->workerApp = executable; }

PluginHost::~PluginHost() { stopAll(); delete impl_; }

std::vector<PluginInfo> PluginHost::scan() {
    std::list<PluginInfo> discovered;
    std::error_code ec;
    std::vector<fs::directory_entry> entries;
    for (const auto& entry : fs::directory_iterator(impl_->root(), ec)) entries.push_back(entry);
    const auto builtin = impl_->workspace / L".local" / L"bundled" / L"oneko-js";
    if (fs::is_regular_file(builtin / L"plugin.json", ec)) entries.emplace_back(builtin);
    for (const auto& entry : entries) {
        const auto attrs = GetFileAttributesW(entry.path().c_str());
        if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_REPARSE_POINT)) continue;
        if (!entry.is_directory(ec)) {
            if (isScript(entry.path()) && entry.is_regular_file(ec)) discovered.push_back(scriptInfo(entry.path()));
            continue;
        }
        PluginInfo info;
        try {
            info=package::describe(entry.path());
            if (entry.path()==builtin && std::any_of(discovered.begin(),discovered.end(),[&](const auto& p) {
                return _wcsicmp(p.id.c_str(),info.id.c_str())==0;
            })) continue;
            info.folderPackage=entry.path()!=builtin && info.runtime==L"js";
        } catch (const std::exception& error) {
            info.directory=entry.path();
            info.name=entry.path().filename().wstring();
            info.status=narrowToWide(error.what());
        }
        discovered.push_back(std::move(info));
    }
    // Keep the original node alive. Both the DLL and HostCtx hold addresses
    // inside it, and JS packages must retain their single runtime across scans.
    std::unique_ptr<addon::Store> store;
    if (!discovered.empty()) {
        try { store = std::make_unique<addon::Store>(impl_->workspace); } catch (...) {}
    }
    for (auto& candidate : discovered) {
        if (candidate.id.empty()) continue;
        const auto duplicates = std::count_if(discovered.begin(), discovered.end(), [&](const auto& p) {
            return _wcsicmp(p.id.c_str(), candidate.id.c_str()) == 0;
        });
        if (duplicates > 1) {
            candidate.status = L"Duplicate plugin ID";
            candidate.available = false;
            candidate.enabled = false;
        } else if (candidate.available) {
            try {
                if (!store) throw std::runtime_error("Plugin storage unavailable");
                const auto settings = store->load(switchOwner(candidate, impl_->workspace));
                candidate.enabled = settings.contains("enabled") && settings.at("enabled") == "1";
                // Only the manager-owned built-in can inherit the old switch.
                if (settings.empty() && candidate.directory == builtin) {
                    std::ifstream previous(builtin / L"state.json");
                    std::string text;
                    std::getline(previous, text);
                    candidate.enabled = text == "{\"enabled\":true}";
                }
                candidate.status = candidate.enabled ? L"Ready to start" : L"Disabled";
            } catch (...) {
                candidate.available = false;
                candidate.status = L"Check permissions on the portable data folder";
            }
        }
    }
    for (auto& old : impl_->plugins) {
        if (!old.running) continue;
        auto match = std::find_if(discovered.begin(), discovered.end(), [&](const auto& p) {
            return p.available && p.id == old.id && p.entryFile == old.entryFile &&
                p.runtime == old.runtime && p.version == old.version && p.dependencies == old.dependencies &&
                p.spriteFile == old.spriteFile && p.capabilities == old.capabilities;
        });
        if (match == discovered.end()) stop(old.id);
    }
    std::list<PluginInfo> next;
    while (!discovered.empty()) {
        const auto& item = discovered.front();
        auto old = std::find_if(impl_->plugins.begin(), impl_->plugins.end(), [&](const auto& p) {
            return p.running && p.id == item.id;
        });
        if (old != impl_->plugins.end()) {
            next.splice(next.end(), impl_->plugins, old);
            discovered.pop_front();
        } else {
            next.splice(next.end(), discovered, discovered.begin());
        }
    }
    impl_->plugins.swap(next);
    // A package can disappear or change while its consumers are running.
    // Never leave a live consumer pointing at a retired prerequisite.
    if (!impl_->workerRegistry) {
        for (auto& p : impl_->plugins) {
            if (!p.available || p.dependencies.empty()) continue;
            if (!p.running) {
                const auto issue = plan(p.id, true).error;
                if (!issue.empty()) p.status = issue;
                continue;
            }
            for (const auto& key : p.dependencies) {
                const auto* required = impl_->byId(key);
                if (required && required->running && required->enabled) continue;
                const auto inactive = plan(p.id, false);
                if (!setEnabled(p.id, false, inactive.also))
                    for (const auto& consumer : inactive.order) stop(consumer);
                p.status = L"Stopped because " + key + L" is unavailable.";
                break;
            }
        }
    }
    impl_->refreshRegistry();
    return {impl_->plugins.begin(), impl_->plugins.end()};
}

HWND PluginHost::keyboardPanel(const std::wstring& id) {
    const auto it = impl_->workers.find(id);
    if (it != impl_->workers.end()) return it->second->keyboardPanel();
    const auto* p = impl_->byId(id);
    return p && p->jsRuntime ? static_cast<compat::JsCompatRuntime*>(p->jsRuntime)->keyboardPanel() : nullptr;
}

bool PluginHost::hasSettings(const std::wstring& id) {
    const auto it = impl_->workers.find(id);
    if (it != impl_->workers.end()) return it->second->hasSettings();
    const auto* p = impl_->byId(id);
    return p && p->jsRuntime && static_cast<compat::JsCompatRuntime*>(p->jsRuntime)->hasSettings();
}

std::string PluginHost::editSettings(const std::wstring& id, const std::string& request) {
    const auto* p = impl_->byId(id);
    if (!p || !p->jsRuntime) return {};
    return static_cast<compat::JsCompatRuntime*>(p->jsRuntime)->editSettings(request);
}

bool PluginHost::requestSettings(const std::wstring& id, const std::string& request) {
    const auto it = impl_->workers.find(id);
    return it != impl_->workers.end() && it->second->requestSettings(request);
}

bool PluginHost::pollSettings(const std::wstring& id, std::string& response) {
    const auto it = impl_->workers.find(id);
    return it != impl_->workers.end() && it->second->pollSettings(response);
}

bool PluginHost::start(const std::wstring& id) {
    auto* p = impl_->byId(id);
    if (!p || !p->available) return false;
    if (p->running) return true;
    if (p->runtime == L"js") {
        if (!fs::exists(p->entryFile) || (!p->spriteFile.empty() && !fs::exists(p->spriteFile))) { p->status = L"Plugin source or sprite is missing"; return false; }
        if (!impl_->workerApp.empty()) {
            auto worker = std::make_unique<addon::Worker>();
            if (!worker->launch(impl_->workerApp, impl_->workspace, *p, clientWindow(), impl_->panelCss, impl_->packedKeys)) return false;
            impl_->workers[id] = std::move(worker);
            p->running = true;
            p->status = L"Running in a separate process";
            return true;
        }
        auto* runtime = new bp::compat::JsCompatRuntime(clientWindow(), p->spriteFile, p->entryFile);
        if (p->folderPackage && p->spriteFile.empty() && !vencord::generated(p->entryFile))
            runtime->setPackageRoot(p->directory);
        runtime->setPluginLookup([this](const std::string& key) { return impl_->enabledKeys.contains(key); });
        runtime->setClientWindowResolver([this] { return clientWindow(); });
        // Use one passive, in-memory layer per visual JS package. Discord's
        // partial redraws cannot reliably retire a stale text row or sprite.
        if (p->spriteFile.empty() && (p->capabilities & BPH_CAP_OVERLAY)) runtime->enableNativePanel();
        if (!runtime->loadStorage(impl_->workspace, p->id) || !runtime->start()) {
            p->status = runtime->error(); delete runtime; return false;
        }
        if (!impl_->panelCss.empty()) runtime->setPanelCss(impl_->panelCss);
        if (p->singleFile && !runtime->hasLifecycle()) {
            p->status = L"Missing module.exports start() and stop()";
            delete runtime;
            return false;
        }
        if (p->capabilities & BPH_CAP_MEDIA_READ) {
            try {
                runtime->connectMedia(std::make_shared<music::Player>(nullptr), (p->capabilities & BPH_CAP_MEDIA_CONTROL) != 0);
            } catch (...) {
                delete runtime;
                p->status = L"Could not start the Windows media service";
                return false;
            }
        }
        p->jsRuntime = runtime;
        p->running = true;
        // BetterDiscord contract: module.exports.start() after evaluation.
        if (runtime->hasLifecycle() && !runtime->invokeLifecycle("start")) {
            p->status = runtime->lastError();
            runtime->stop();
            delete runtime;
            p->jsRuntime = nullptr;
            p->running = false;
            return false;
        }
        if (!runtime->flushStorage(true)) {
            stop(id); p->status = L"Could not save plugin settings."; return false;
        }
        p->status = L"Running";
        return true;
    }
    if (!p->status.empty() && p->status.find(L"missing") != std::wstring::npos) return false;
    if (!fs::exists(p->entryFile)) { p->status = L"Entry DLL is missing"; return false; }
    p->module = LoadLibraryExW(p->entryFile.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!p->module) { p->status = L"Entry DLL failed to load (error " + std::to_wstring(GetLastError()) + L")"; return false; }
    p->entry = reinterpret_cast<BPHPluginEntryFn>(GetProcAddress(p->module, BPH_PLUGIN_ENTRY));
    p->exit = reinterpret_cast<BPHPluginExitFn>(GetProcAddress(p->module, BPH_PLUGIN_EXIT));
    if (!p->entry || !p->exit) {
        p->status = L"Entry or exit export missing";
        FreeLibrary(p->module);
        p->module = nullptr;
        return false;
    }
    // The bridge lives inside PluginInfo so plugins may keep the pointer
    // for their whole run; it is only touched again after stop.
    BPHHost& host = p->host;
    host.abi = BPH_PLUGIN_ABI;
    auto* cx = new HostCtx{p, this};
    p->hostCtx = cx;
    host.context = cx;
    host.GetClientWindow = [](void* c) -> HWND {
        auto* k = static_cast<HostCtx*>(c);
        return k->host->clientWindow();
    };
    host.GetSettingW = [](void* c, const wchar_t* key, wchar_t* out, uint32_t outChars) -> bool {
        auto* k = static_cast<HostCtx*>(c);
        std::wstring value;
        if (!k->host->getSetting(k->info->id, key, value)) return false;
        copyWide(out, outChars, value.c_str());
        return true;
    };
    host.SetSettingW = [](void* c, const wchar_t* key, const wchar_t* value) -> bool {
        auto* k = static_cast<HostCtx*>(c);
        return k->host->setSetting(k->info->id, key, value);
    };
    host.LogW = [](void* c, const wchar_t* message) {
        auto* k = static_cast<HostCtx*>(c);
        std::wofstream log(k->info->directory / L"plugin.log", std::ios::app);
        if (log) log << message << L"\n";
    };
    BPHManifest manifest;
    copyWide(manifest.id, std::size(manifest.id), p->id.c_str());
    copyWide(manifest.name, std::size(manifest.name), p->name.empty() ? p->id.c_str() : p->name.c_str());
    copyWide(manifest.version, std::size(manifest.version), p->version.c_str());
    manifest.api = BPH_PLUGIN_ABI;
    manifest.capabilities = p->capabilities;
    bool ok = callEntry(p->entry, &host, &manifest);
    if (!ok) {
        // Always give a failing plugin the chance to clean partial state.
        callExit(p->exit);
        p->status = L"Plugin failed to start";
        FreeLibrary(p->module);
        p->module = nullptr;
        p->entry = nullptr;
        p->exit = nullptr;
        delete cx;
        p->hostCtx = nullptr;
        return false;
    }
    p->running = true;
    p->status = L"Running";
    return true;
}

void PluginHost::stop(const std::wstring& id) {
    auto* p = impl_->byId(id);
    if (!p || !p->running) return;
    impl_->workers.erase(id);
    if (p->jsRuntime) {
        auto* runtime = static_cast<bp::compat::JsCompatRuntime*>(p->jsRuntime);
        // BetterDiscord contract: module.exports.stop() before teardown.
        if (runtime->hasLifecycle()) runtime->invokeLifecycle("stop");
        delete runtime;
        p->jsRuntime = nullptr;
    }
    callExit(p->exit);
    if (p->module) { FreeLibrary(p->module); p->module = nullptr; }
    p->entry = nullptr;
    p->exit = nullptr;
    p->running = false;
    p->status = L"Stopped";
    if (p->hostCtx) { delete static_cast<HostCtx*>(p->hostCtx); p->hostCtx = nullptr; }
}

std::wstring PluginHost::stopTimedOut() {
    const HWND client = impl_->workers.empty() ? nullptr : clientWindow();
    for (auto& plugin : impl_->plugins) {
        if (const auto it = impl_->workers.find(plugin.id); it != impl_->workers.end()) {
            if (it->second->healthy(client)) continue;
            const bool saved = setEnabled(plugin.id, false, plan(plugin.id, false).also);
            if (!saved) stop(plugin.id);
            return plugin.name + (saved ? L" stopped responding and was disabled." : L" stopped responding. Check the data folder.");
        }
        const auto* runtime = static_cast<bp::compat::JsCompatRuntime*>(plugin.jsRuntime);
        if (!runtime || !runtime->timedOut()) continue;
        const bool saved = setEnabled(plugin.id, false, plan(plugin.id, false).also);
        if (!saved) stop(plugin.id);
        return plugin.name + (saved ? L" took too long and was disabled." : L" timed out. Stopped for this session only.");
    }
    return {};
}

void PluginHost::startEnabled() {
    for (auto& p : impl_->plugins) {
        if (!p.enabled || p.running || setEnabled(p.id, true)) continue;
        const auto reason = p.status;
        setEnabled(p.id, false, plan(p.id, false).also);
        p.status = reason;
    }
}

void PluginHost::stopAll() {
    for (const auto& p : impl_->plugins) {
        if (!p.running) continue;
        for (const auto& key : plan(p.id, false).order) stop(key);
    }
}

PluginPlan PluginHost::plan(const std::wstring& id, bool enable) const {
    PluginPlan result;
    auto* root = impl_->byId(id);
    if (!root || !root->available) {
        result.error = L"Refresh the plugin list and try again.";
        return result;
    }
    std::set<std::wstring> visiting, done;
    const auto visit = [&](auto&& self, PluginInfo& p) -> bool {
        if (done.contains(p.id)) return true;
        if (!visiting.insert(p.id).second) {
            if (!enable) return true; // A broken graph can still be turned off.
            result.error = L"Dependency cycle at " + p.id + L". Check the plugin requirements.";
            return false;
        }
        if (enable) {
            if (visiting.size() > 64 || visiting.size() + done.size() > 128) {
                result.error = L"Too many linked plugins to start together.";
                return false;
            }
            for (const auto& name : p.dependencies) {
                auto* required = impl_->byId(name);
                if (!required || !required->available) {
                    result.error = p.id + L" needs " + name + L". Install it or check its plugin ID.";
                    return false;
                }
                if (required->runtime != L"js") {
                    result.error = p.id + L" needs " + name + L". A script cannot activate a native DLL.";
                    return false;
                }
                if (!self(self, *required)) return false;
            }
        } else {
            for (auto& peer : impl_->plugins) {
                if (!peer.available || (!peer.running && !peer.enabled)) continue;
                const auto& deps = peer.dependencies;
                if (std::find(deps.begin(), deps.end(), p.id) != deps.end() && !self(self, peer)) return false;
            }
        }
        visiting.erase(p.id);
        done.insert(p.id);
        result.order.push_back(p.id);
        if (p.id != id && p.enabled != enable) result.also.push_back(p.id);
        return true;
    };
    visit(visit, *root);
    return result;
}

bool PluginHost::setEnabled(const std::wstring& id, bool enabled, const std::vector<std::wstring>& approved) {
    auto* root = impl_->byId(id);
    if (!root || !root->available) return false;
    const auto changes = plan(id, enabled);
    if (!changes.error.empty() || changes.also != approved) {
        if (!changes.error.empty()) root->status = changes.error;
        else if (!changes.also.empty()) root->status = (enabled ? L"Enable " : L"Disable ") + changes.also.front() + L" first.";
        else root->status = L"Plugin requirements changed. Try again.";
        return false;
    }

    std::vector<PluginInfo*> changed, started;
    std::vector<std::wstring> owners;
    for (const auto& key : changes.order) {
        auto* p = impl_->byId(key);
        if (p->enabled == enabled) continue;
        changed.push_back(p);
        owners.push_back(switchOwner(*p, impl_->workspace));
    }
    // Give new workers the same configuration at module initialization.
    // Existing workers receive it only after every start and the DB commit.
    const auto rollback = [&](std::wstring reason) {
        for (auto it = started.rbegin(); it != started.rend(); ++it) stop((*it)->id);
        for (auto* p : changed) p->enabled = !enabled;
        impl_->refreshRegistry();
        root->status = std::move(reason);
        return false;
    };
    if (enabled) {
        for (auto* p : changed) p->enabled = true;
        impl_->refreshRegistry(false);
        if (impl_->packedKeys.size() > sizeof(addon::Channel::registry))
            return rollback(L"Enabled plugin names exceed the 64 KiB worker limit.");
        for (const auto& key : changes.order) {
            auto* p = impl_->byId(key);
            if (p->running) continue;
            try {
                if (!start(key)) return rollback(p == root ? p->status : L"Could not start " + key + L". " + p->status);
            } catch (const std::exception&) {
                stop(key);
                return rollback(L"Could not start " + key + L". Check its installed files.");
            }
            started.push_back(p);
        }
    }
    try {
        if (!owners.empty()) addon::Store(impl_->workspace).setSwitches(owners, enabled);
    } catch (...) {
        return rollback(L"Could not save changes in the portable data folder.");
    }
    if (!enabled) {
        for (const auto& key : changes.order) stop(key);
        for (auto* p : changed) p->enabled = false;
    }
    impl_->refreshRegistry();
    return true;
}

HWND PluginHost::clientWindow() const {
    return resolver_ ? resolver_() : nullptr;
}

bool PluginHost::getSetting(const std::wstring& id, const std::wstring& key, std::wstring& out) const {
    try {
        const auto data = addon::Store(impl_->workspace).load(L"native:" + id);
        auto it = data.find(wideToNarrow(key));
        if (it == data.end()) return false;
        out = narrowToWide(it->second);
        return true;
    } catch (...) { return false; }
}

bool PluginHost::setSetting(const std::wstring& id, const std::wstring& key, const std::wstring& value) {
    try {
        addon::Store db(impl_->workspace);
        const auto owner = L"native:" + id;
        auto before = db.load(owner), next = before;
        next[wideToNarrow(key)] = wideToNarrow(value);
        return db.save(owner, before, next);
    } catch (...) { return false; }
}

std::wstring PluginHost::takeNotice() {
    for (auto& pair : impl_->workers) {
        auto message = pair.second->takeNotice();
        if (!message.empty()) return message;
    }
    for (const auto& p : impl_->plugins) {
        if (!p.jsRuntime) continue;
        auto text = static_cast<compat::JsCompatRuntime*>(p.jsRuntime)->takeNotice();
        if (!text.empty()) return p.name + L"  ·  " + text;
    }
    return {};
}

std::wstring PluginHost::status(const std::wstring& id) const {
    auto* p = impl_->byId(id);
    return p ? p->status : L"Package is no longer installed.";
}

bool PluginHost::reload(const std::wstring& id) {
    auto* p = impl_->byId(id);
    if (!p || !p->enabled || !p->available) return false;
    const auto dependents = plan(id, false).also;
    if (!dependents.empty()) { p->status = L"Disable " + dependents.front() + L" before reloading " + id + L"."; return false; }
    stop(id);
    scan();
    p = impl_->byId(id);
    return p && p->available && p->enabled && setEnabled(id, true);
}

fs::path PluginHost::archiveScript(const std::wstring& id) {
    auto* p = impl_->byId(id);
    if (!p || !p->removable()) throw std::runtime_error("Select an installed JavaScript plugin.");
    const auto dependents = plan(id, false).also;
    if (!dependents.empty()) throw std::runtime_error("Disable " + wideToNarrow(dependents.front()) + " before removing this plugin.");
    const auto workspace=fs::canonical(impl_->workspace);
    const auto file=p->folderPackage ? p->directory : p->entryFile;
    package::ordinary(file);
    if (file!=workspace/L"plugins"/file.filename())
        throw std::runtime_error("Choose a plugin directly inside your plugins folder.");
    if (p->folderPackage) {
        const auto current=package::describe(file);
        if (current.id!=id || current.runtime!=L"js" || current.entryFile!=p->entryFile ||
            current.capabilities!=p->capabilities || current.version!=p->version)
            throw std::runtime_error("The plugin changed. Refresh the list and try again.");
    } else if (!fs::is_regular_file(file) || !isScript(file) || scriptInfo(file).id!=id)
        throw std::runtime_error("The plugin changed. Refresh the list and try again.");

    const auto backup = workspace / L".local" / L"removed-plugins";
    if (fs::canonical(backup.parent_path()) != backup.parent_path())
        throw std::runtime_error("Check the portable data folder.");
    fs::create_directory(backup);
    if (fs::canonical(backup) != backup)
        throw std::runtime_error("Choose a normal backup folder.");
    // Make a fresh directory for each removal. Keep the original filename so
    // the normal installer can restore it later without changing the ID.
    const auto dest = backup / (std::to_wstring(GetTickCount64()) + L"-" + std::to_wstring(GetCurrentProcessId()));
    if (!fs::create_directory(dest)) throw std::runtime_error("Could not create a unique backup. Try again.");
    const auto copy = dest / file.filename();
    if (!setEnabled(id, false) || !MoveFileW(file.c_str(), copy.c_str())) {
        RemoveDirectoryW(dest.c_str());
        throw std::runtime_error("Could not remove the plugin. Check the file and folder permissions.");
    }
    return copy;
}

std::wstring PluginHost::installScript(const fs::path& source, bool undoRemoval) {
    vencord::Output compiled;
    PluginInfo candidate;
    auto filename = source.filename();
    const auto folder=package::selectedRoot(source);
    if (!folder.empty()) {
        candidate=package::describe(folder);
        if (candidate.runtime!=L"js")
            throw std::runtime_error("Add plugin accepts JavaScript packages. Native DLLs require manual installation.");
        filename=folder.filename();
        if (filename.empty() || filename.native().front()==L'.')
            throw std::runtime_error("Select the named folder containing the plugin.");
        candidate.folderPackage=true;
    } else if (fs::is_directory(source) || vencord::entry(source)) {
        compiled = vencord::compile(source);
        candidate.runtime = L"js";
        candidate.capabilities = BPH_CAP_OVERLAY | BPH_CAP_SETTINGS;
        if (compiled.media) candidate.capabilities |= BPH_CAP_MEDIA_READ;
        if (compiled.control) candidate.capabilities |= BPH_CAP_MEDIA_CONTROL;
        candidate.id = narrowToWide(compiled.name);
        filename = L"vc-" + candidate.id + L".vencord.js";
    } else {
        if (!isScript(source) || !fs::is_regular_file(source))
            throw std::runtime_error("Choose a BetterDiscord .plugin.js or a Vencord index.ts or index.tsx.");
        candidate = scriptInfo(source);
        if (!candidate.available) throw std::runtime_error("Expected a script with a valid name, up to 8 MiB.");
    }
    for (const auto& p : scan())
        if (!_wcsicmp(p.id.c_str(), candidate.id.c_str())) throw std::runtime_error("This plugin is already installed.");
    const auto root = impl_->root();
    fs::create_directories(root);
    if (fs::canonical(root) != fs::canonical(impl_->workspace) / L"plugins") throw std::runtime_error("Choose a normal plugins folder.");
    if (fs::exists(root/filename))
        throw std::runtime_error("A plugin with this file or folder name already exists.");
    auto installed = candidate;
    std::vector<package::File> files;
    if (candidate.folderPackage) {
        if (undoRemoval) {
            const auto backup=fs::canonical(impl_->workspace)/L".local"/L"removed-plugins";
            if (source!=folder || folder.parent_path().parent_path()!=backup)
                throw std::runtime_error("Select the original backup to undo a removal.");
        } else {
            files=package::snapshot(folder,false);
            package::checkEntry(files,candidate.entryFile.lexically_relative(folder));
        }
        installed.directory=root/filename;
        installed.entryFile=installed.directory/candidate.entryFile.lexically_relative(folder);
    } else installed.entryFile=root/filename;
    addon::Store db(impl_->workspace);
    const auto key = switchOwner(installed, impl_->workspace);
    if (!db.save(key, db.load(key), {{"enabled", "0"}})) throw std::runtime_error("Could not save plugin preferences.");
    std::error_code ec;
    if (candidate.folderPackage && undoRemoval) {
        // A user may have edited the installed copy. Restore it intact,
        // including files that the importer would not copy from a download.
        if (!MoveFileW(folder.c_str(),installed.directory.c_str()))
            throw std::runtime_error("Could not restore the folder. Your backup was kept.");
        RemoveDirectoryW(folder.parent_path().c_str()); // Only succeeds when empty.
    } else if (candidate.folderPackage) package::publish(impl_->workspace,installed,files);
    else if (!compiled.script.empty()) vencord::publish(installed.entryFile, compiled.script);
    else if (!fs::copy_file(source, installed.entryFile, fs::copy_options::none, ec))
        throw std::runtime_error("Could not copy the plugin. Check for an existing file with that name.");
    return installed.id;
}

} // namespace bp