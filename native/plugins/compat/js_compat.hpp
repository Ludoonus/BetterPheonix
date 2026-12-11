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
#include <functional>
#include <string>
#include <windows.h>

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

    // Creates the runtime, evaluates the original source and starts the
    // 100ms message-queue tick timer. Returns false without side effects on
    // evaluation failure.
    bool start();
    // Drives one tick: refreshes the viewport, dispatches mousemove and
    // requestAnimationFrame, then renders the styled element.
    void tick();
    // Optional resolver for the live client window (host supplies it).
    void setClientWindowResolver(std::function<HWND()> resolver) { resolver_ = std::move(resolver); }
    // Stops the timer, destroys the overlay and frees the JS context.
    void stop();

    // Access for the native-binding C callbacks registered below.
    struct Impl;
    Impl* impl() const { return impl_; }

private:
    Impl* impl_ = nullptr;
    std::wstring error_;
    std::function<HWND()> resolver_;
};

} // namespace bp::compat

#endif // BETTERPHOENIX_JS_COMPAT_HPP