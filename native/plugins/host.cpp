// SPDX-License-Identifier: Apache-2.0
#include "host.hpp"
#include "music.hpp"
#include "plugin_store.hpp"
#include "worker.hpp"
#include <memory>
#include "compat/js_compat.hpp"
#include "compat/source_import.hpp"
#include <fstream>
#include <list>
#include <algorithm>
#include <charconv>
#include <sstream>
#include <cctype>
#include <iterator>

#pragma comment(lib, "user32.lib")

namespace bp {

namespace {

constexpr uint32_t kKnownCapabilities =
    BPH_CAP_SETTINGS | BPH_CAP_CLIENT_WINDOW | BPH_CAP_OVERLAY |
    BPH_CAP_MEDIA_READ | BPH_CAP_MEDIA_CONTROL;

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

// Minimal JSON string extractor: finds "key": "value" pairs.
std::string jsonGetString(const std::string& json, const std::string& key) {
    const std::string needle = "\"" + key + "\"";
    size_t pos = json.find(needle);
    if (pos == std::string::npos) return {};
    pos = json.find(':', pos + needle.size());
    if (pos == std::string::npos) return {};
    pos = json.find('"', pos + 1);
    if (pos == std::string::npos) return {};
    size_t end = json.find('"', pos + 1);
    if (end == std::string::npos) return {};
    std::string raw = json.substr(pos + 1, end - pos - 1);
    // Unescape common sequences.
    std::string out;
    out.reserve(raw.size());
    for (size_t i = 0; i < raw.size(); ++i) {
        if (raw[i] == '\\' && i + 1 < raw.size()) {
            char c = raw[++i];
            switch (c) {
            case 'n': out.push_back('\n'); break;
            case 't': out.push_back('\t'); break;
            case 'r': out.push_back('\r'); break;
            default: out.push_back(c);
            }
        } else out.push_back(raw[i]);
    }
    return out;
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
    if (vencord::generated(file) && field("@media ") == L"playback")
        info.capabilities |= BPH_CAP_MEDIA_READ | BPH_CAP_MEDIA_CONTROL;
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

bool containedFile(const fs::path& root, const fs::path& file) {
    std::error_code ec;
    if (!fs::is_regular_file(file, ec)) return false;
    const auto actual = fs::canonical(file, ec);
    if (ec) return false;
    const auto base = fs::canonical(root, ec);
    if (ec) return false;
    const auto relative = actual.lexically_relative(base);
    return !relative.empty() && !relative.is_absolute() && *relative.begin() != L"..";
}

} // namespace

struct PluginHost::Impl {
    fs::path workspace;
    std::list<PluginInfo> plugins;
    fs::path workerApp;
    std::string panelCss;
    std::map<std::wstring, std::unique_ptr<addon::Worker>> workers;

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
        auto manifestPath = entry.path() / L"plugin.json";
        std::ifstream in(manifestPath);
        // BetterDiscord/Vencord-style package: manifest.json + index.js entry.
        // Discovered generically; the shared JS runtime owns the contract.
        if (!in) {
            auto bdManifest = entry.path() / L"manifest.json";
            auto bdEntry = entry.path() / L"index.js";
            if (fs::exists(bdManifest) && fs::exists(bdEntry)) {
                PluginInfo info;
                info.directory = entry.path();
                std::ifstream bdIn(bdManifest);
                std::stringstream bdBuf;
                bdBuf << bdIn.rdbuf();
                const auto bdJson = bdBuf.str();
                info.id = narrowToWide(jsonGetString(bdJson, "name"));
                if (info.id.empty()) info.id = entry.path().filename().wstring();
                info.name = info.id;
                info.version = narrowToWide(jsonGetString(bdJson, "version"));
                info.author = narrowToWide(jsonGetString(bdJson, "author"));
                info.available = containedFile(entry.path(), bdEntry);
                info.runtime = L"js";
                info.entryFile = bdEntry;
                info.capabilities = BPH_CAP_OVERLAY;
                info.status = info.enabled ? L"Ready to start" : L"Disabled";
                discovered.push_back(std::move(info));
                continue;
            }
        }
        PluginInfo info;
        info.directory = entry.path();
        if (!in) {
            info.name = entry.path().filename().wstring();
            info.status = L"No plugin.json manifest; skipped";
            discovered.push_back(std::move(info));
            continue;
        }
        std::stringstream buf;
        buf << in.rdbuf();
        const auto json = buf.str();
        info.id = narrowToWide(jsonGetString(json, "id"));
        if (entry.path() == builtin && std::any_of(discovered.begin(), discovered.end(), [&](const auto& p) {
                return _wcsicmp(p.id.c_str(), info.id.c_str()) == 0;
            })) continue;
        info.name = narrowToWide(jsonGetString(json, "name"));
        info.version = narrowToWide(jsonGetString(json, "version"));
        info.author = narrowToWide(jsonGetString(json, "author"));
        std::string entryName = jsonGetString(json, "entry");
        info.runtime = narrowToWide(jsonGetString(json, "runtime"));
        std::string spriteName = jsonGetString(json, "sprite");
        if (!spriteName.empty()) info.spriteFile = entry.path() / spriteName;
        info.entryFile = entry.path() / (entryName.empty()
            ? (info.runtime == L"js" ? std::string(info.id.empty() ? "plugin" : wideToNarrow(info.id)) + ".js"
                                     : wideToNarrow(info.id) + ".dll")
            : entryName);
        // Capability bits are decimal integers in the manifest.
        uint32_t caps = 0;
        if (const auto capPos = json.find("\"capabilities\""); capPos != std::string::npos) {
            const auto colon = json.find(':', capPos);
            const auto start = colon == std::string::npos ? colon : json.find_first_not_of(" \t\r\n", colon + 1);
            if (start == std::string::npos ||
                std::from_chars(json.data() + start, json.data() + json.size(), caps).ec != std::errc{})
                caps = ~kKnownCapabilities;
        }
        info.capabilities = caps;
        std::wstring problem;
        if (info.id.empty()) problem = L"Manifest is missing an id";
        else if (caps & ~kKnownCapabilities) problem = L"Manifest requests unknown capabilities";
        else if (!containedFile(entry.path(), info.entryFile)) problem = L"Missing entry file inside the plugin folder";
        else if (!info.spriteFile.empty() && !containedFile(entry.path(), info.spriteFile)) problem = L"Missing sprite inside the plugin folder";
        else if (!info.runtime.empty() && info.runtime != L"js" && info.runtime != L"native" && info.runtime != L"dll") problem = L"Unsupported plugin runtime";
        info.available = problem.empty();
        if (!problem.empty()) {
            info.status = problem;
        } else {
            info.status = info.enabled ? L"Ready to start" : L"Disabled";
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
                p.runtime == old.runtime && p.version == old.version &&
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
            if (!worker->launch(impl_->workerApp, impl_->workspace, *p, clientWindow(), impl_->panelCss)) return false;
            impl_->workers[id] = std::move(worker);
            p->running = true;
            p->status = L"Running in a separate process";
            return true;
        }
        auto* runtime = new bp::compat::JsCompatRuntime(clientWindow(), p->spriteFile, p->entryFile);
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
            const bool saved = setEnabled(plugin.id, false);
            if (!saved) stop(plugin.id);
            return plugin.name + (saved ? L" stopped responding and was disabled." : L" stopped responding. Check the data folder.");
        }
        const auto* runtime = static_cast<bp::compat::JsCompatRuntime*>(plugin.jsRuntime);
        if (!runtime || !runtime->timedOut()) continue;
        const bool saved = setEnabled(plugin.id, false);
        if (!saved) stop(plugin.id);
        return plugin.name + (saved ? L" took too long and was disabled." : L" timed out. Stopped for this session only.");
    }
    return {};
}

void PluginHost::startEnabled() {
    for (auto& p : impl_->plugins) {
        if (!p.enabled || start(p.id)) continue;
        const auto reason = p.status;
        setEnabled(p.id, false);
        p.status = reason;
    }
}

void PluginHost::stopAll() {
    for (const auto& p : impl_->plugins) stop(p.id);
}

bool PluginHost::setEnabled(const std::wstring& id, bool enabled) {
    auto* p = impl_->byId(id);
    if (!p || !p->available) return false;
    const bool wasRunning = p->running;
    if (enabled && !start(id)) return false;
    try {
        addon::Store db(impl_->workspace);
        const auto key = switchOwner(*p, impl_->workspace);
        if (!db.save(key, db.load(key), {{"enabled", enabled ? "1" : "0"}}))
            throw std::runtime_error("Plugin activation was not saved");
    } catch (...) {
        if (!wasRunning && enabled) stop(id);
        p->status = L"Could not save changes in the portable data folder.";
        return false;
    }
    if (!enabled) stop(id);
    p->enabled = enabled;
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
    stop(id);
    scan();
    p = impl_->byId(id);
    return p && p->available && p->enabled && start(id);
}

fs::path PluginHost::archiveScript(const std::wstring& id) {
    auto* p = impl_->byId(id);
    if (!p || !p->available || !p->singleFile) throw std::runtime_error("Select an installed script.");
    const auto workspace = fs::canonical(impl_->workspace);
    const auto file = p->entryFile;
    const auto attrs = GetFileAttributesW(file.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) ||
        fs::canonical(file) != workspace / L"plugins" / file.filename() || !isScript(file) ||
        scriptInfo(file).id != id)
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

std::wstring PluginHost::installScript(const fs::path& source) {
    vencord::Output compiled;
    PluginInfo candidate;
    auto filename = source.filename();
    if (fs::is_directory(source) || vencord::entry(source)) {
        compiled = vencord::compile(source);
        candidate.runtime = L"js";
        candidate.capabilities = BPH_CAP_OVERLAY | BPH_CAP_SETTINGS;
        if (compiled.media) candidate.capabilities |= BPH_CAP_MEDIA_READ | BPH_CAP_MEDIA_CONTROL;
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
    auto installed = candidate;
    installed.entryFile = root / filename;
    addon::Store db(impl_->workspace);
    const auto key = switchOwner(installed, impl_->workspace);
    if (!db.save(key, db.load(key), {{"enabled", "0"}})) throw std::runtime_error("Could not save plugin preferences.");
    std::error_code ec;
    if (!compiled.script.empty()) vencord::publish(installed.entryFile, compiled.script);
    else if (!fs::copy_file(source, installed.entryFile, fs::copy_options::none, ec))
        throw std::runtime_error("Could not copy the plugin. Check for an existing file with that name.");
    return installed.id;
}

} // namespace bp