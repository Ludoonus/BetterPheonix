// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <algorithm>

namespace phoenix_wallpaper {

// x/y select how much of the unused space (or overflow) lies before the image.
// Values are independent of the source resolution, surface size and monitor DPI.
struct Framing {
    bool fit = false;
    double zoom = 1.0;
    double x = 0.5, y = 0.5;

    bool centeredFill() const { return !fit && zoom == 1 && x == 0.5 && y == 0.5; }
};

struct ImageRect {
    double left, top, width, height;
};

inline ImageRect place(const Framing& f, double viewW, double viewH, double imageW, double imageH) {
    if (viewW <= 0 || viewH <= 0 || imageW <= 0 || imageH <= 0) return {};
    const double sx = viewW / imageW, sy = viewH / imageH;
    const double scale = (f.fit ? (std::min)(sx, sy) : (std::max)(sx, sy)) * f.zoom;
    const double width = imageW * scale, height = imageH * scale;
    return { (viewW - width) * f.x, (viewH - height) * f.y, width, height };
}
}
