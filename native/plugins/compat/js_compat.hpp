// SPDX-License-Identifier: Apache-2.0
//
// Shared lightweight JS compatibility runtime for original BetterDiscord/
// Vencord JS plugins. Runs the plugin source UNCHANGED against a minimal
// DOM/window stub whose bindings are backed by the native Phoenix client
// window (layered overlay, sampled cursor, 100ms message-queue timer).
// No Electron, no WebView, no whole-web-client emulation, no busy polling.
//
// Supported surface (vertical slice for oneko.js): window.requestAnimationFrame,
// window.matchMedia, window.innerWidth/innerHeight, document.createElement,
// document.addEventListener("mousemove"), document.body.appendChild,
// element.style.{left,top,backgroundPosition}, element.isConnected.
// See docs/COMPAT_COVERAGE.md for the full coverage record.
#pragma once
#ifndef BETTERPHOENIX_JS_COMPAT_HPP
#define BETTERPHOENIX_JS_COMPAT_HPP
#include <filesystem>
#include <memory>
#include <functional>
#include <string>
#include <vector>
#include <windows.h>

struct JSContext;
namespace bp::music { class Player; }

namespace bp::compat {

class JsCompatRuntime {
public:
    // clientWindow: native Phoenix window used for cursor sampling and
    // coordinate space. spriteFile: original GIF sheet. sourceFile: original
    // plugin JS, executed unmodified.
    JsCompatRuntime(HWND clientWindow, const std::filesystem::path& spriteFile,
                    const std::filesystem::path& sourceFile);
    ~JsCompatRuntime();
    JsCompatRuntime(const JsCompatRuntime&) = delete;
    JsCompatRuntime& operator=(const JsCompatRuntime&) = delete;

    // Human-readable failure reason when start() returns false.
    const std::wstring& error() const { return error_; }
    // Most recent in-run JS exception (e.g. a callback that threw). Empty
    // when no exception was observed. Reported truthfully; never swallowed.
    bool timedOut() const;
    bool loadStorage(const std::filesystem::path& workspace, const std::wstring& id);
    // A failed module or start callback must not commit partially initialized settings.
    bool flushStorage(bool accept = false);
    HWND keyboardPanel() const;
    void setPanelCss(const std::string& css);
    bool hasSettings();
    std::string editSettings(const std::string& request);
    std::wstring takeNotice();
    const std::wstring& lastError() const { return lastError_; }
    // console.* lines emitted by the plugin source, in order.
    const std::vector<std::string>& pluginLog() const;

    // Creates the runtime, evaluates the original source and starts the
    // 100ms message-queue tick timer. Returns false without side effects on
    // evaluation failure.
    bool start();
    // Drives one tick: refreshes the viewport, dispatches mousemove and
    // requestAnimationFrame, then renders the styled element.
    void tick();
    void connectMedia(std::shared_ptr<music::Player> player, bool control);
    // True when module.exports exposed function-typed start/stop (the
    // classic BetterDiscord plugin contract). The host invokes them.
    bool hasLifecycle() const;
    std::string debugRun(const char* script);
    bool remount();
    // Invokes lifecycle.start / lifecycle.stop. Returns false with lastError
    // set when the callback threw; the runtime stays usable.
    bool invokeLifecycle(const char* which);
    // Native text or styled panels for packages granted the overlay capability.
    void setPluginLookup(std::function<bool(const std::string&)> lookup) { lookup_ = std::move(lookup); }
    bool pluginEnabled(const std::string& name) const { return lookup_ && lookup_(name); }
    void setPackageRoot(const std::filesystem::path& root) { packageRoot_ = root; }
    void enableNativePanel() { nativePanel_ = true; }
    // D3D11 compositor channel: when set, every tick publishes the plugin
    // DOM tree as raw BGRA (plugin-surface.bgra) + metadata
    // (plugin-surface.json) into this directory; phoenix-themes.dll composites
    // it into the client's own frame. Empty = overlay-only rendering.
    void setSurfaceOutputDir(const std::filesystem::path& dir);
    // Explicit channel for isolated renderer probes.
    void setSurfaceName(std::string name);
    // Rasterizes the current plugin DOM tree into `out` (BGRA straight alpha).
    bool paintCompositorSurface(std::vector<uint8_t>& out, int& width, int& height);
    // Publishes the painted tree to the configured surface dir when set.
    void publishCompositorSurface();
    // Optional resolver for the live client window (host supplies it).
    void setClientWindowResolver(std::function<HWND()> resolver) { resolver_ = std::move(resolver); }
    // Stops the timer, destroys the overlay and frees the JS context.
    void stop();

    // Observable lifecycle counters for tests and the UI.
    unsigned long long tickCount() const;
    unsigned long long framesRendered() const;
    // Current value of one element style property (test/diagnostic access).
    std::wstring styleValue(const char* key) const;
    // True while the native layer exists and is shown on screen.
    // Gate assertion: rendering ticks without a visible window is a failure.
    bool overlayVisible() const;

    // Resolves the runtime that owns a native callback invocation. Multiple
    // runtimes may coexist; dispatch never crosses instances.
    static JsCompatRuntime* fromContext(JSContext* ctx);

    // Access for the native-binding C callbacks registered below.
    struct Impl;
    Impl* impl() const { return impl_; }

private:
    void deliverMedia();
    std::function<bool(const std::string&)> lookup_;
    Impl* impl_ = nullptr;
    bool nativePanel_ = false;
    std::filesystem::path packageRoot_;
    std::wstring error_;
    std::wstring lastError_;
    std::function<HWND()> resolver_;
};

} // namespace bp::compat

#endif // BETTERPHOENIX_JS_COMPAT_HPP