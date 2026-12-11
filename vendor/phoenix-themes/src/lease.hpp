// SPDX-License-Identifier: Apache-2.0
#pragma once
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d11.h>
#include <atomic>
#include <cstdint>

// Shared DirectComposition BeginDraw lease state. The composition hook owns
// publication (BeginDraw/EndDraw); the wallpaper draw hooks only read it and
// mark completion. The retained resource reference lasts only through the
// successful BeginDraw-to-EndDraw lease.
namespace phoenix_lease {

struct Snapshot {
    ID3D11Texture2D* resource = nullptr;
    UINT logicalWidth = 0, logicalHeight = 0;
    RECT rect{};
    POINT offset{};
    bool active = false;
    bool wallpaperDrawn = false;
};

inline SRWLOCK g_lock = SRWLOCK_INIT;
inline Snapshot g_current;

inline void BeginLease(ID3D11Texture2D* resource, UINT width, UINT height, const RECT& rect, const POINT& offset) {
    AcquireSRWLockExclusive(&g_lock);
    g_current = Snapshot{ resource, width, height, rect, offset, true, false };
    ReleaseSRWLockExclusive(&g_lock);
}
inline void EndLease() {
    AcquireSRWLockExclusive(&g_lock);
    g_current.resource = nullptr;
    g_current.active = false;
    g_current.wallpaperDrawn = false;
    ReleaseSRWLockExclusive(&g_lock);
}
inline Snapshot Get() {
    AcquireSRWLockShared(&g_lock);
    const Snapshot value = g_current;
    ReleaseSRWLockShared(&g_lock);
    return value;
}
inline void MarkWallpaperDrawn() {
    AcquireSRWLockExclusive(&g_lock);
    g_current.wallpaperDrawn = true;
    ReleaseSRWLockExclusive(&g_lock);
}

} // namespace phoenix_lease