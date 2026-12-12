// SPDX-License-Identifier: Apache-2.0
#include "host.hpp"
#include "compat/js_compat.hpp"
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

bool jsonGetBool(const std::string& json, const std::string& key, bool fallback) {
    const std::string needle = "\"" + key + "\"";
    size_t pos = json.find(needle);
    if (pos == std::string::npos) return fallback;
    pos = json.find(':', pos + needle.size());
    if (pos == std::string::npos) return fallback;
    size_t rest = pos + 1;
    while (rest < json.size() && isspace(static_cast<unsigned char>(json[rest]))) ++rest;
    if (json.compare(rest, 4, "true") == 0) return true;
    if (json.compare(rest, 5, "false") == 0) return false;
    return fallback;
}

// state.json lives beside the manifest and stores only the enabled flag.
bool readEnabled(const fs::path& dir) {
    std::ifstream in(dir / L"state.json");
    if (!in) return false;
    std::stringstream buf;
    buf << in.rdbuf();
    return jsonGetBool(buf.str(), "enabled", false);
}

} // namespace

struct PluginHost::Impl {
    fs::path workspace;
    std::list<PluginInfo> plugins;

    explicit Impl(fs::path ws) : workspace(std::move(ws)) {}
    fs::path root() const { return workspace / L"plugins"; }
    PluginInfo* byId(const std::wstring& id) {
        for (auto& p : plugins) if (p.id == id) return &p;
        return nullptr;
    }
};

PluginHost::PluginHost(fs::path workspace, HWND)
    : impl_(new Impl(std::move(workspace))) {}

PluginHost::~PluginHost() { stopAll(); delete impl_; }

std::vector<PluginInfo> PluginHost::scan() {
    std::list<PluginInfo> discovered;
    std::error_code ec;
    std::vector<fs::directory_entry> entries;
    for (const auto& entry : fs::directory_iterator(impl_->root(), ec)) entries.push_back(entry);
    const auto builtin = impl_->workspace / L".local" / L"bundled" / L"oneko-js";
    if (fs::is_regular_file(builtin / L"plugin.json", ec)) entries.emplace_back(builtin);
    for (const auto& entry : entries) {
        if (!entry.is_directory()) continue;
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
                info.enabled = readEnabled(entry.path());
                std::ifstream bdIn(bdManifest);
                std::stringstream bdBuf;
                bdBuf << bdIn.rdbuf();
                const auto bdJson = bdBuf.str();
                info.id = narrowToWide(jsonGetString(bdJson, "name"));
                if (info.id.empty()) info.id = entry.path().filename().wstring();
                info.name = info.id;
                info.available = true;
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
        info.enabled = readEnabled(entry.path());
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
        else if (!fs::exists(info.entryFile)) problem = L"Entry DLL is missing";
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
    for (auto& candidate : discovered) {
        if (candidate.id.empty()) continue;
        const auto duplicates = std::count_if(discovered.begin(), discovered.end(), [&](const auto& p) {
            return _wcsicmp(p.id.c_str(), candidate.id.c_str()) == 0;
        });
        if (duplicates > 1) {
            candidate.status = L"Duplicate plugin ID";
            candidate.available = false;
            candidate.enabled = false;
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

bool PluginHost::start(const std::wstring& id) {
    auto* p = impl_->byId(id);
    if (!p || !p->available) return false;
    if (p->running) return true;
    if (p->runtime == L"js") {
        if (!fs::exists(p->entryFile) || (!p->spriteFile.empty() && !fs::exists(p->spriteFile))) { p->status = L"Plugin source or sprite is missing"; return false; }
        auto* runtime = new bp::compat::JsCompatRuntime(clientWindow(), p->spriteFile, p->entryFile);
        runtime->setClientWindowResolver([this] { return clientWindow(); });
        // Use one passive, in-memory layer per visual JS package. Discord's
        // partial redraws cannot reliably retire a stale text row or sprite.
        if (p->spriteFile.empty() && (p->capabilities & BPH_CAP_OVERLAY)) runtime->enableNativePanel();
        if (!runtime->start()) { p->status = runtime->error(); delete runtime; return false; }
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
    for (auto& plugin : impl_->plugins) {
        const auto* runtime = static_cast<bp::compat::JsCompatRuntime*>(plugin.jsRuntime);
        if (!runtime || !runtime->timedOut()) continue;
        const bool saved = setEnabled(plugin.id, false);
        if (!saved) stop(plugin.id);
        return plugin.name + (saved ? L" took too long and was disabled." : L" timed out. Stopped for this session only.");
    }
    return {};
}

void PluginHost::startEnabled() {
    for (const auto& p : impl_->plugins) if (p.enabled) start(p.id);
}

void PluginHost::stopAll() {
    for (const auto& p : impl_->plugins) stop(p.id);
}

bool PluginHost::setEnabled(const std::wstring& id, bool enabled) {
    auto* p = impl_->byId(id);
    if (!p || !p->available) return false;
    const bool wasRunning = p->running;
    if (enabled && !start(id)) return false;
    const auto file = p->directory / L"state.json";
    const auto tmp = p->directory / L"state.json.tmp";
    std::ofstream out(tmp, std::ios::trunc);
    out << "{\"enabled\":" << (enabled ? "true" : "false") << "}\n";
    out.close();
    if (!out || !MoveFileExW(tmp.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        if (!wasRunning && enabled) stop(id);
        std::error_code ec;
        fs::remove(tmp, ec);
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
    std::ifstream in(impl_->root() / id / L"settings.json");
    if (!in) return false;
    std::stringstream buf;
    buf << in.rdbuf();
    const auto json = buf.str();
    const auto value = jsonGetString(json, wideToNarrow(key));
    if (value.empty()) return false;
    out = narrowToWide(value);
    return true;
}

bool PluginHost::setSetting(const std::wstring& id, const std::wstring& key, const std::wstring& value) {
    const auto dir = impl_->root() / id;
    std::error_code ec;
    fs::create_directories(dir, ec);
    // Read-modify-write preserving other keys.
    std::string json;
    {
        std::ifstream in(dir / L"settings.json");
        if (in) { std::stringstream buf; buf << in.rdbuf(); json = buf.str(); }
    }
    const std::string valueUtf8 = wideToNarrow(value);
    const std::string needle = "\"" + wideToNarrow(key) + "\"";
    if (const auto pos = json.find(needle); pos != std::string::npos) {
        const auto colon = json.find(':', pos);
        const auto q1 = json.find('"', json.find('"', colon + 1));
        const auto q2 = json.find('"', q1 + 1);
        if (q1 != std::string::npos && q2 != std::string::npos) {
            json.replace(q1, q2 - q1 + 1, "\"" + valueUtf8 + "\"");
        }
    } else {
        if (json.empty() || json.front() != '{') json = "{";
        else if (json.back() != '}') json = json.substr(0, json.size() - 1);
        if (json.size() > 1) json += ",";
        json += "\"" + wideToNarrow(key) + "\":\"" + valueUtf8 + "\"}";
    }
    std::ofstream out(dir / L"settings.json", std::ios::trunc);
    out << json << "\n";
    return true;
}

} // namespace bp