// SPDX-License-Identifier: Apache-2.0
#pragma once
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d11.h>
#include <atomic>
#include <cstdint>
#include <climits>

// Shared DirectComposition BeginDraw lease state. The composition hook owns
// publication (BeginDraw/EndDraw); the wallpaper draw hooks only read it and
// mark completion. The retained resource reference lasts only through the
// successful BeginDraw-to-EndDraw lease.
namespace phoenix_lease {

// Surface extents belong to the logical canvas. An update rectangle is
// only the damaged area, and the texture may be a padded, shared atlas.
struct Extent {
    UINT width = 0, height = 0;
    bool extentKnown = false;

    void resized(HRESULT result, UINT w, UINT h) {
        if (FAILED(result)) return;
        width = w;
        height = h;
        extentKnown = true;
    }

    bool resolve(const RECT* requested, RECT& result) const {
        if (!extentKnown || !width || !height || width > LONG_MAX || height > LONG_MAX) return false;
        result = requested ? *requested : RECT{0, 0, static_cast<LONG>(width), static_cast<LONG>(height)};
        return result.left >= 0 && result.top >= 0 && result.right > result.left && result.bottom > result.top &&
               result.right <= static_cast<LONG>(width) && result.bottom <= static_cast<LONG>(height);
    }
};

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