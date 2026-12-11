// SPDX-License-Identifier: Apache-2.0
// BetterPhoenix plugin ABI. A plugin is a Windows x64 DLL that exports
// BPHPluginEntry and BPHPluginExit. The host calls Entry once when a plugin
// starts and Exit exactly once after it stops; Exit must be safe to call
// repeatedly and must remove every window, timer and resource the plugin
// created. All strings are UTF-16 and null-terminated.
#pragma once
#ifndef BETTERPHOENIX_PLUGIN_API_HPP
#define BETTERPHOENIX_PLUGIN_API_HPP
#include <windows.h>
#include <cstdint>

#define BPH_PLUGIN_ABI 1
#define BPH_PLUGIN_ENTRY "BPHPluginEntry"
#define BPH_PLUGIN_EXIT "BPHPluginExit"

// Capability bits declared in a manifest. The host rejects manifests that
// request unknown capabilities so a mismatch is visible at install time.
enum BPHCapability : uint32_t {
    BPH_CAP_SETTINGS = 1u << 0,      // typed per-plugin settings persistence
    BPH_CAP_CLIENT_WINDOW = 1u << 1, // passive client window handle + bounds
    BPH_CAP_OVERLAY = 1u << 2,       // noninteractive windows bound to the client
    BPH_CAP_MEDIA_READ = 1u << 3,    // Spotify track/session metadata
    BPH_CAP_MEDIA_CONTROL = 1u << 4, // Spotify playback transport commands
};

struct BPHManifest {
    wchar_t id[64];
    wchar_t name[64];
    wchar_t version[32];
    uint32_t api;
    uint32_t capabilities;
};

// Host services. The struct is stable for the plugin's whole run (from the
// Entry call until Exit); plugins may keep the pointer and call through it.
struct BPHHost {
    uint32_t abi;
    void* context;
    // Returns the visible native Phoenix client window, or NULL when no
    // client session is reporting status.
    HWND (*GetClientWindow)(void* context);
    // Reads/writes one namespaced setting. Get copies at most outChars-1
    // characters and returns false when the key is unknown.
    bool (*GetSettingW)(void* context, const wchar_t* key, wchar_t* out, uint32_t outChars);
    bool (*SetSettingW)(void* context, const wchar_t* key, const wchar_t* value);
    // Appends one line to the plugin log. Messages are kept per plugin.
    void (*LogW)(void* context, const wchar_t* message);
};

extern "C" {
// Starts the plugin. Returning false fails the start cleanly; the host will
// call Exit even when Entry fails so partial setup can be removed.
typedef bool (*BPHPluginEntryFn)(const BPHHost* host, const BPHManifest* manifest);
// Stops the plugin and releases every resource it owns.
typedef void (*BPHPluginExitFn)();
}

#endif // BETTERPHOENIX_PLUGIN_API_HPP