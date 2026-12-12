// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "panel_paint.hpp"
#include <commctrl.h>
#include <functional>

namespace bp::compat::panel {

// One transient top-level window per active menu. Events wait for the worker
// tick so a plugin callback cannot run recursively inside a window procedure.
class Popup {
    struct Input { POINT point; const char* type; uint32_t range; };
    std::function<void(bool)> requestFrame_;
    HWND window_ = nullptr;
    JSValue layout_ = JS_UNDEFINED;
    POINT anchor_{};
    std::vector<Input> input_;
    std::vector<HitArea> areas_;
    uint32_t activeRange_ = 0;
    std::vector<uint8_t> frame_;
    int width_ = 0, height_ = 0;
    int pressed_ = -1;
    bool dismiss_ = false, requested_ = false, local_ = false;
    HWND foreground_ = nullptr, returnFocus_ = nullptr;

    int hit(POINT pt) const {
        for (int i = static_cast<int>(areas_.size())-1; i >= 0; --i)
            if (PtInRect(&areas_[i], pt)) return i;
        return -1;
    }
    void queue(POINT pt, const char* type, uint32_t range = 0) {
        if (input_.size() >= 32) return;
        input_.push_back({pt,type,range});
        requestFrame_(!strcmp(type,"drag"));
    }
    static LRESULT CALLBACK proc(HWND window, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data) {
        auto& self = *reinterpret_cast<Popup*>(data);
        POINT pt{static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp))};
        switch (msg) {
        case WM_PRINTCLIENT: {
            if (self.frame_.empty()) return 0;
            BITMAPINFO info{};
            info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            info.bmiHeader.biWidth = self.width_;
            info.bmiHeader.biHeight = -self.height_;
            info.bmiHeader.biPlanes = 1;
            info.bmiHeader.biBitCount = 32;
            SetDIBitsToDevice(reinterpret_cast<HDC>(wp),0,0,self.width_,self.height_,0,0,0,self.height_,
                              self.frame_.data(),&info,DIB_RGB_COLORS);
            return 0;
        }
        case WM_MOUSEMOVE: {
            if ((wp & MK_LBUTTON) && self.activeRange_) {
                if (!self.input_.empty() && !strcmp(self.input_.back().type, "drag")) self.input_.pop_back();
                self.queue(pt,"drag",self.activeRange_);
                return 0;
            }
            if (!self.input_.empty() && !strcmp(self.input_.back().type, "hover")) self.input_.pop_back();
            self.queue(pt, "hover");
            TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, window, 0};
            TrackMouseEvent(&track);
            return 0;
        }
        case WM_MOUSELEAVE: self.queue({-1,-1}, "hover"); return 0;
        case WM_LBUTTONDOWN:
            self.pressed_ = self.hit(pt);
            self.activeRange_ = self.pressed_ >= 0 ? self.areas_[self.pressed_].rangeId : 0;
            if (self.pressed_ >= 0) SetCapture(window);
            return 0;
        case WM_LBUTTONUP:
            if (self.pressed_ >= 0 && (self.activeRange_ || self.pressed_ == self.hit(pt)))
                self.queue(pt,"click",self.activeRange_);
            self.activeRange_ = 0;
            if (GetCapture()==window) ReleaseCapture();
            self.pressed_ = -1;
            return 0;
        case WM_CAPTURECHANGED:
            if (self.activeRange_ && !self.input_.empty() && self.input_.back().range == self.activeRange_ &&
                !strcmp(self.input_.back().type,"drag")) self.input_.pop_back();
            self.activeRange_ = 0;
            self.pressed_ = -1;
            return 0;
        case WM_CLOSE: case WM_KILLFOCUS: case WM_CANCELMODE: case WM_RBUTTONUP:
            self.dismiss_ = true; self.requestFrame_(false); return 0;
        case WM_KEYDOWN:
            switch (wp) {
            case VK_ESCAPE: self.dismiss_ = true; self.requestFrame_(false); break;
            case VK_UP: self.queue({}, "up"); break;
            case VK_DOWN: self.queue({}, "down"); break;
            case VK_LEFT: self.queue({}, "left"); break;
            case VK_RIGHT: self.queue({}, "right"); break;
            case VK_SPACE: case VK_RETURN: self.queue({}, "enter"); break;
            }
            return 0;
        case WM_SETCURSOR:
            SetCursor(LoadCursorW(nullptr, IDC_ARROW));
            return TRUE;
        case WM_NCDESTROY: RemoveWindowSubclass(window, proc, id); break;
        }
        return DefSubclassProc(window,msg,wp,lp);
    }

    bool present(HWND parent, const std::vector<uint8_t>& pixels, int w, int h) {
        POINT target = anchor_;
        if (!local_) {
            MONITORINFO monitor{};
            monitor.cbSize = sizeof(monitor);
            if (!GetMonitorInfoW(MonitorFromPoint(target, MONITOR_DEFAULTTONEAREST), &monitor)) return false;
            const auto& r = monitor.rcWork;
            if (w > r.right-r.left || h > r.bottom-r.top) return false;
            if (target.x+w > r.right) target.x -= w;
            if (target.y+h > r.bottom) target.y -= h;
            target.x = std::clamp(target.x,r.left,r.right-w);
            target.y = std::clamp(target.y,r.top,r.bottom-h);
        }
        const bool opening = !window_;
        if (opening) {
            window_ = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOOLWINDOW, L"Static", L"Plugin menu",
                WS_POPUP, target.x,target.y,w,h, nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
            if (!window_ || !SetWindowSubclass(window_, proc, 1, reinterpret_cast<DWORD_PTR>(this))) return false;
            SetPropW(window_, L"BetterPhoenix.PopupOwner", parent);
        }
        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth = w;
        info.bmiHeader.biHeight = -h;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        HDC dc = CreateCompatibleDC(nullptr);
        if (!dc) return false;
        void* bits{};
        HBITMAP bitmap = CreateDIBSection(dc,&info,DIB_RGB_COLORS,&bits,nullptr,0);
        bool ok = false;
        if (bitmap && bits) {
            const auto previous = SelectObject(dc,bitmap);
            if (previous && previous!=HGDI_ERROR) {
                memcpy(bits,pixels.data(),pixels.size());
                SIZE size{w,h};
                POINT source{};
                BLENDFUNCTION blend{AC_SRC_OVER,0,255,AC_SRC_ALPHA};
                ok = UpdateLayeredWindow(window_,nullptr,&target,&size,dc,&source,0,&blend,ULW_ALPHA) != FALSE;
                SelectObject(dc, previous);
            }
        }
        if (bitmap) DeleteObject(bitmap);
        DeleteDC(dc);
        if (ok && opening) {
            // Keep offscreen test hosts passive. Only a user-initiated menu
            // above the foreground client can take keyboard focus.
            ShowWindow(window_, local_ ? SW_SHOWNOACTIVATE : SW_SHOW);
            if (!local_) {
                SetForegroundWindow(window_);
                SetFocus(window_);
                foreground_ = GetForegroundWindow();
            }
        }
        return ok;
    }
public:
    explicit Popup(std::function<void(bool)> request) : requestFrame_(std::move(request)) {}
    bool active() const { return window_ || requested_; }
    void request(HWND parent, POINT pt) {
        if (!parent || !ClientToScreen(parent,&pt)) return;
        returnFocus_ = GetFocus()==parent ? parent : nullptr;
        anchor_ = pt;
        requested_ = true;
    }
    void close(JSContext* ctx, JSValue global) {
        if (!active() && JS_IsUndefined(layout_)) return;
        if (window_) {
            const bool restore=returnFocus_ && !local_ && GetForegroundWindow()==window_ && IsWindowVisible(returnFocus_);
            RemovePropW(window_,L"BetterPhoenix.PopupOwner");
            DestroyWindow(window_);
            window_ = nullptr;
            if (restore) {
                SetActiveWindow(returnFocus_);
                SetFocus(returnFocus_);
            }
        }
        returnFocus_=nullptr;
        input_.clear();
        areas_.clear();
        std::vector<uint8_t>().swap(frame_);
        width_ = height_ = 0;
        dismiss_ = requested_ = false;
        pressed_ = -1;
        activeRange_ = 0;
        JS_FreeValue(ctx,layout_);
        layout_ = JS_UNDEFINED;
        Value doc(ctx, JS_GetPropertyStr(ctx,global,"document"));
        auto root = doc.get("popup");
        if (JS_IsObject(root.v)) {
            auto fn = root.get("close");
            if (JS_IsFunction(ctx,fn.v)) {
                Value result(ctx, JS_Call(ctx,fn.v,root.v,0,nullptr));
            }
        }
        if (JS_HasException(ctx)) { Value error(ctx,JS_GetException(ctx)); }
    }

    bool tick(JSContext* ctx, JSValue global, HWND parent, HWND client, const music::Cover* cover,
              JSValue userCss, bool dirty, bool& userAction) {
        if (!active()) return false;
        DWORD pid{};
        GetWindowThreadProcessId(client,&pid);
        local_ = pid == GetCurrentProcessId();
        if (!parent || !IsWindowVisible(parent) || dismiss_ ||
            (!local_ && window_ && GetForegroundWindow()!=foreground_)) {
            close(ctx,global);
            return true;
        }
        if (!requested_ && input_.empty() && !dirty) return false;
        if (JS_IsUndefined(layout_))
            layout_ = JS_Eval(ctx, layout, sizeof(layout)-1, "<popup-layout>", JS_EVAL_TYPE_GLOBAL);
        if (!JS_IsObject(layout_)) { close(ctx,global); return true; }
        Value doc(ctx,JS_GetPropertyStr(ctx,global,"document"));
        Value fn(ctx,JS_GetPropertyStr(ctx,layout_,"event"));
        auto events = std::move(input_);
        input_.clear();
        bool changed = requested_;
        for (auto event : events) {
            Value name(ctx, JS_NewString(ctx,event.type));
            JSValue args[]{JS_NewInt32(ctx,event.point.x),JS_NewInt32(ctx,event.point.y),name.v,JS_NewUint32(ctx,event.range)};
            userAction = !strcmp(event.type,"click") || !strcmp(event.type,"enter");
            Value result(ctx, JS_Call(ctx,fn.v,layout_,4,args));
            userAction = false;
            if (JS_IsException(result.v)) { close(ctx,global); return true; }
            if (JS_ToBool(ctx,result.v)) changed = true;
            if (!JS_IsObject(doc.get("popup").v)) break;
        }
        if (!JS_IsObject(doc.get("popup").v)) { close(ctx,global); return true; }
        if (changed || dirty) {
            std::vector<uint8_t> pixels;
            int w{},h{};
            if (!paint(ctx,layout_,240,cover,pixels,w,h,areas_,userCss,true)) {
                close(ctx,global);
                return true;
            }
            if (!requested_ && pixels == frame_) return changed;
            frame_.swap(pixels);
            width_ = w;
            height_ = h;
            if (!present(parent,frame_,w,h)) {
                close(ctx,global);
                return true;
            }
        }
        requested_ = false;
        return changed;
    }
};
} // namespace bp::compat::panel
