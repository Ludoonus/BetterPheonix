// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <algorithm>
#include <charconv>
#include <chrono>
#include <cmath>
#include <gdiplus.h>
#include "js_compat.hpp"
#include "panel_tooltip.hpp"
#include "../music.hpp"
#include "../../../vendor/quickjs-ng/quickjs.h"

namespace bp::compat::panel {
inline constexpr char layout[] =
#include "panel_layout.inc"
;

struct GraphicsRuntime {
    ULONG_PTR token{};
    GraphicsRuntime() {
        Gdiplus::GdiplusStartupInput input;
        if (Gdiplus::GdiplusStartup(&token, &input, nullptr) != Gdiplus::Ok) token = 0;
    }
    ~GraphicsRuntime() { if (token) Gdiplus::GdiplusShutdown(token); }
};

// Keep all QuickJS references scoped to a frame, including failed draws.
struct Value {
    JSContext* c;
    JSValue v;
    Value(JSContext* ctx, JSValue value) : c(ctx), v(value) {}
    Value(const Value&) = delete;
    ~Value() { JS_FreeValue(c, v); }
    Value at(uint32_t i) const { return {c, JS_GetPropertyUint32(c, v, i)}; }
    Value get(const char* name) const { return {c, JS_GetPropertyStr(c, v, name)}; }
    uint32_t u32() const {
        uint32_t n = 0;
        if (JS_IsNumber(v)) JS_ToUint32(c, &n, v);
        return n;
    }
    float number(uint32_t index) const {
        auto a = at(index);
        double n{};
        if (!JS_IsNumber(a.v) || JS_ToFloat64(c, &n, a.v) || !std::isfinite(n)) return 0;
        return static_cast<float>(std::clamp(n, -16384., 16384.));
    }
    std::string text() const {
        if (!JS_IsString(v)) return {};
        size_t n{};
        const char* s = JS_ToCStringLen(c, &n, v);
        if (!s) return {};
        std::string result(s, std::min<size_t>(n, 8192));
        JS_FreeCString(c, s);
        return result;
    }
};

// SVG path data. Unsupported commands discard the path instead of drawing
// the remainder with an incorrect current point.
inline bool geometry(std::string_view d, Gdiplus::GraphicsPath& path) {
    using Gdiplus::PointF;
    PointF p{}, start{}, last{};
    char command{}, previous{};
    auto trim = [&] {
        while (!d.empty() && (d.front() == ',' || d.front() <= ' ')) d.remove_prefix(1);
    };
    auto read = [&](float& v) {
        trim();
        if (d.empty()) return false;
        const auto r = std::from_chars(d.data(), d.data() + d.size(), v);
        if (r.ec != std::errc{} || !std::isfinite(v) || std::abs(v) > 32768) return false;
        d.remove_prefix(static_cast<size_t>(r.ptr - d.data()));
        return true;
    };
    trim();
    for (int i = 0; !d.empty() && i < 1024; ++i) {
        if ((d.front() >= 'a' && d.front() <= 'z') || (d.front() >= 'A' && d.front() <= 'Z')) {
            command = d.front();
            d.remove_prefix(1);
        }
        if (!command) return false;
        const bool relative = command >= 'a';
        const char op = static_cast<char>(relative ? command - 'a' + 'A' : command);
        auto point = [&](PointF& out) {
            if (!read(out.X) || !read(out.Y)) return false;
            if (relative) out = out + p;
            return true;
        };
        PointF q = p, a{}, b{};
        if (op == 'Z') {
            path.CloseFigure(); p = start; command = 0;
        } else if (op == 'M') {
            if (!point(q)) return false;
            path.StartFigure(); p = start = q;
            command = relative ? 'l' : 'L';
        } else if (op == 'C' || op == 'S') {
            if (op == 'C') { if (!point(a)) return false; }
            else a = (previous == 'C' || previous == 'S') ? p + (p - last) : p;
            if (!point(b) || !point(q)) return false;
            path.AddBezier(p, a, b, q); last = b; p = q;
        } else {
            if (op == 'H') {
                if (!read(q.X)) return false;
                if (relative) q.X += p.X;
            } else if (op == 'V') {
                if (!read(q.Y)) return false;
                if (relative) q.Y += p.Y;
            } else if (op != 'L' || !point(q)) return false;
            path.AddLine(p, q); p = q;
        }
        previous = op;
        trim();
    }
    return d.empty() && path.GetPointCount() > 0;
}

inline void rounded(Gdiplus::GraphicsPath& shape, Gdiplus::RectF r, float radius) {
    const float d = std::min({2*radius, r.Width, r.Height});
    if (d <= 0) { shape.AddRectangle(r); return; }
    const float x = r.GetRight() - d, y = r.GetBottom() - d;
    shape.AddArc(r.X, r.Y, d, d, 180.f, 90.f);
    shape.AddArc(x, r.Y, d, d, 270.f, 90.f);
    shape.AddArc(x, y, d, d, 0.f, 90.f);
    shape.AddArc(r.X, y, d, d, 90.f, 90.f);
    shape.CloseFigure();
}

inline void draw(Gdiplus::Graphics& g, const Value& op, const music::Cover* cover, uint32_t kind) {
    using namespace Gdiplus;
    const RectF rect(op.number(1), op.number(2), op.number(3), op.number(4));
    if (!(rect.Width > 0 && rect.Height > 0)) return;
    SolidBrush brush(Color(op.at(5).u32()));
    if (kind == 0) {
        GraphicsPath path;
        rounded(path, rect, op.number(6));
        g.FillPath(&brush, &path);
    } else if (kind == 1) {
        const auto utf8 = op.at(6).text();
        if (utf8.empty()) return;
        const int count = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
        std::wstring text(count, L' ');
        MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), text.data(), count);
        const bool bold = op.number(8) >= 600;
        const auto family = op.number(9) ? L"Consolas" : (bold ? L"Segoe UI Semibold" : L"Segoe UI");
        Font font(family, std::clamp(op.number(7), 1.f, 128.f), op.at(11).u32() ? FontStyleUnderline : FontStyleRegular, UnitPixel);
        StringFormat format(StringFormat::GenericTypographic());
        format.SetFormatFlags(StringFormatFlagsNoWrap);
        format.SetLineAlignment(StringAlignmentCenter);
        format.SetAlignment(static_cast<StringAlignment>(std::min(2u, op.at(10).u32())));
        format.SetTrimming(StringTrimmingEllipsisCharacter);
        g.DrawString(text.data(), count, &font, rect, &format, &brush);
    } else if (kind == 2) {
        const float w = op.number(9), h = op.number(10);
        if (w < 1 || h < 1) return;
        GraphicsPath path(FillModeWinding);
        if (!geometry(op.at(6).text(), path)) return;
        const float scale = std::min(rect.Width / w, rect.Height / h);
        Matrix matrix(scale, 0, 0, scale, rect.X + (rect.Width - w * scale)/2 - op.number(7)*scale,
            rect.Y + (rect.Height - h * scale)/2 - op.number(8)*scale);
        path.Transform(&matrix);
        const auto state = g.Save();
        g.SetClip(rect);
        g.FillPath(&brush, &path);
        g.Restore(state);
    } else if (kind == 3 && cover) {
        const auto state = g.Save();
        GraphicsPath clip;
        rounded(clip, rect, op.number(6));
        g.SetClip(&clip);
        constexpr int size = music::Cover::size;
        Bitmap image(size, size, size*4, PixelFormat32bppRGB,
            reinterpret_cast<BYTE*>(const_cast<uint32_t*>(cover->pixels.data())));
        ImageAttributes attr;
        attr.SetWrapMode(WrapModeTileFlipXY);
        const float brightness = std::clamp(op.number(7), 0.f, 8.f);
        if (brightness != 1.f) {
            ColorMatrix matrix{};
            for (int i=0; i<5; ++i) matrix.m[i][i] = i<3 ? brightness : 1.f;
            attr.SetColorMatrix(&matrix);
        }
        g.DrawImage(&image, rect, 0.f, 0.f, static_cast<float>(size), static_cast<float>(size), UnitPixel, &attr);
        g.Restore(state);
    }
}

// Node identity survives a relayout. A replacement control cannot inherit a drag.
struct HitArea : RECT {
    uint32_t rangeId, control;
    std::wstring label, value;
    std::string role;
    bool focused, hand;
};

inline std::wstring controlText(const Value& field) {
    const auto text=field.text();
    if (text.empty()) return {};
    const int length=MultiByteToWideChar(CP_UTF8,0,text.data(),static_cast<int>(text.size()),nullptr,0);
    std::wstring out(length,L'\0');
    if (length) MultiByteToWideChar(CP_UTF8,0,text.data(),static_cast<int>(text.size()),out.data(),length);
    return out;
}

inline bool reducedMotion() {
    BOOL enabled = TRUE;
    return SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &enabled, 0) && !enabled;
}

inline bool paint(JSContext* ctx, JSValue renderer, int available, const music::Cover* cover,
                  std::vector<uint8_t>& out, int& width, int& height, std::vector<HitArea>& regions, JSValue userCss, bool popup = false, bool* animating = nullptr, Hint* hint = nullptr) {
    Value paintFn(ctx, JS_GetPropertyStr(ctx, renderer, "paint"));
    const auto now = std::chrono::steady_clock::now().time_since_epoch();
    JSValue args[]{JS_NewInt32(ctx, available), JS_NewBool(ctx, popup), userCss,
        JS_NewFloat64(ctx, std::chrono::duration<double, std::milli>(now).count()), JS_NewBool(ctx, reducedMotion())};
    Value frame(ctx, JS_Call(ctx, paintFn.v, renderer, 5, args));
    if (JS_IsException(frame.v)) return false;
    const int h = static_cast<int>(frame.number(0));
    if (h < 1 || h > 2048) return false;
    if (hint) {
        *hint={};
        const auto spec=frame.at(4);
        if (JS_IsArray(spec.v)) {
            RECT area{static_cast<LONG>(spec.number(0)),static_cast<LONG>(spec.number(1)),0,0};
            area.right=area.left+static_cast<LONG>(spec.number(2));
            area.bottom=area.top+static_cast<LONG>(spec.number(3));
            const RECT viewport{0,0,available,h};
            if (IntersectRect(&area,&area,&viewport))
                *hint={area,controlText(spec.at(4)),spec.at(5).text(),spec.at(6).text(),
                       spec.at(7).u32()!=0,spec.at(8).u32()!=0};
        }
    }
    const auto ops = frame.at(1);
    const auto count = ops.get("length").u32();
    if (!count || count > 4096) return false;
    static GraphicsRuntime runtime;
    if (!runtime.token) return false;
    width = available;
    height = h;
    out.assign(static_cast<size_t>(width) * h * 4, 0);
    Gdiplus::Bitmap canvas(width, height, width*4, PixelFormat32bppPARGB, out.data());
    Gdiplus::Graphics g(&canvas);
    if (g.GetLastStatus() != Gdiplus::Ok) return false;
    g.SetPageUnit(Gdiplus::UnitPixel);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
    g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
    // Opacity applies once to the composited subtree. Interpolating from
    // its saved backdrop preserves overlaps and premultiplied edge alpha.
    struct Group { unsigned alpha; std::vector<uint8_t> backdrop; };
    std::vector<Group> groups;
    size_t budget = 16 * 1024 * 1024;
    for (uint32_t i = 0; i < count; i++) {
        const auto op = ops.at(i);
        const auto kind = op.at(0).u32();
        if (kind == 4) {
            if (out.size() > budget || groups.size() >= 16) return false;
            budget -= out.size();
            g.Flush(Gdiplus::FlushIntentionSync);
            groups.push_back({std::min(op.at(1).u32(), 255u), out});
        } else if (kind == 5) {
            if (groups.empty()) return false;
            g.Flush(Gdiplus::FlushIntentionSync);
            const auto& group = groups.back();
            for (size_t j = 0; j < out.size(); ++j)
                out[j] = static_cast<uint8_t>((group.backdrop[j]*(255-group.alpha) + out[j]*group.alpha + 127)/255);
            groups.pop_back();
        } else draw(g, op, cover, kind);
    }
    if (!groups.empty()) return false;
    if (animating) *animating = frame.at(3).u32() != 0;
    const auto bounds = frame.at(2);
    const auto areas = bounds.get("length").u32();
    if (areas > 2048) return false;
    regions.clear();
    for (uint32_t index = 0; index < areas; ++index) {
        const auto region = bounds.at(index);
        RECT rect{static_cast<LONG>(std::floor(region.number(0))), static_cast<LONG>(std::floor(region.number(1))),
                  static_cast<LONG>(std::ceil(region.number(2))), static_cast<LONG>(std::ceil(region.number(3)))};
        const RECT viewport{0, 0, width, height};
        if (IntersectRect(&rect, &rect, &viewport)) regions.push_back({rect,region.at(4).u32(),region.at(5).u32(),
            controlText(region.at(6)),controlText(region.at(8)),region.at(7).text(),region.at(9).u32()!=0,region.at(10).u32()!=0});
    }
    if (!regions.empty()) {
        g.Flush(Gdiplus::FlushIntentionSync);
        // Windows hit-tests alpha-zero pixels as holes. Give only interactive
        // regions coverage, including the gaps between an icon's strokes.
        auto alpha = out.data() + 3;
        size_t remaining = static_cast<size_t>(width) * height * 8;
        for (const auto& r : regions) {
            const size_t area = static_cast<size_t>(r.right - r.left) * (r.bottom - r.top);
            if (area > remaining) return false;
            remaining -= area;
            for (LONG y = r.top; y < r.bottom; ++y) {
                for (LONG x = r.left; x < r.right; ++x) {
                    auto& a = alpha[4 * (y * width + x)];
                    if (a == 0) a = 1;
                }
            }
        }
    }
    return true;
}
} // namespace bp::compat::panel
