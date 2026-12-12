// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <algorithm>
#include <string>
#include <windows.h>
#include <commctrl.h>

namespace bp::compat::panel {
struct Hint {
    RECT area{};
    std::wstring text;
    std::string side, style;
    bool fixed = false, delayed = false;
};

// An owned, click-through window, painted only when the content changes.
// Delayed titles use the worker's existing idle tick. No extra polling.
class Tooltip {
    HWND window{};
    HFONT font{};
    Hint shown;
    POINT origin{};
    UINT dpi{};
    ULONGLONG due{};
    static constexpr UINT format = DT_CENTER | DT_WORDBREAK | DT_NOPREFIX | DT_END_ELLIPSIS;

    COLORREF background() const {
        if (shown.style=="info") return RGB(66,80,198);
        if (shown.style=="success") return RGB(27,116,76);
        if (shown.style=="warn") return RGB(144,86,16);
        if (shown.style=="danger") return RGB(180,45,53);
        return RGB(24,24,28);
    }
    int px(int value) const { return MulDiv(value,static_cast<int>(dpi),96); }
    void paint(HDC dc) const {
        RECT r{};
        GetClientRect(window,&r);
        SetDCBrushColor(dc,background());
        FillRect(dc,&r,static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
        InflateRect(&r,-px(10),-px(7));
        auto previous=SelectObject(dc,font);
        SetTextColor(dc,RGB(249,249,251));
        SetBkMode(dc,TRANSPARENT);
        DrawTextW(dc,shown.text.c_str(),-1,&r,format);
        SelectObject(dc,previous);
    }
    static LRESULT CALLBACK proc(HWND w,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR data) {
        auto& self=*reinterpret_cast<Tooltip*>(data);
        if (msg==WM_NCHITTEST) return HTTRANSPARENT;
        if (msg==WM_MOUSEACTIVATE) return MA_NOACTIVATE;
        if (msg==WM_ERASEBKGND) return 1;
        if (msg==WM_PRINTCLIENT) { self.paint(reinterpret_cast<HDC>(wp)); return 0; }
        if (msg==WM_PAINT) {
            PAINTSTRUCT ps{};
            self.paint(BeginPaint(w,&ps));
            EndPaint(w,&ps);
            return 0;
        }
        if (msg==WM_NCDESTROY) {
            RemoveWindowSubclass(w,proc,id);
            self.window=nullptr;
        }
        return DefSubclassProc(w,msg,wp,lp);
    }
    SIZE measured{};
    bool create(HWND owner) {
        font=CreateFontW(-px(14),0,0,0,FW_MEDIUM,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,ANTIALIASED_QUALITY,DEFAULT_PITCH,L"Segoe UI");
        if (!font) return false;
        window=CreateWindowExW(WS_EX_NOACTIVATE|WS_EX_TRANSPARENT|WS_EX_TOOLWINDOW|WS_EX_LAYERED,
            L"Static",shown.text.c_str(),WS_POPUP,0,0,0,0,owner,nullptr,GetModuleHandleW(nullptr),nullptr);
        if (!window || !SetWindowSubclass(window,proc,1,reinterpret_cast<DWORD_PTR>(this)) ||
            !SetLayeredWindowAttributes(window,0,255,LWA_ALPHA)) return false;
        HDC dc=GetDC(window);
        if (!dc) return false;
        const auto previous=SelectObject(dc,font);
        RECT box{0,0,px(300),0};
        DrawTextW(dc,shown.text.c_str(),-1,&box,DT_WORDBREAK|DT_NOPREFIX|DT_CALCRECT);
        SelectObject(dc,previous);
        ReleaseDC(window,dc);
        const LONG width=std::min<LONG>(box.right,px(300))+px(20);
        const LONG height=std::min<LONG>(box.bottom,px(156))+px(14);
        measured={width,height};
        const int radius=px(12);
        if (auto region=CreateRoundRectRgn(0,0,width+1,height+1,radius,radius))
            if (!SetWindowRgn(window,region,FALSE)) DeleteObject(region);
        return true;
    }
    bool place() {
        const auto [width,height]=measured;
        RECT a=shown.area;
        OffsetRect(&a,origin.x,origin.y);
        const auto gap=px(7);
        LONG x=(a.left+a.right-width)/2, y=(a.top+a.bottom-height)/2;
        const bool horizontal=shown.side=="left" || shown.side=="right";
        const bool before=shown.side=="left" || shown.side=="top";
        const LONG nearEdge=horizontal ? a.left-gap-width : a.top-gap-height;
        const LONG farEdge=horizontal ? a.right+gap : a.bottom+gap;
        auto& pos=horizontal ? x : y;
        pos=before ? nearEdge : farEdge;
        MONITORINFO info{sizeof(info)};
        if (GetMonitorInfoW(MonitorFromRect(&a,MONITOR_DEFAULTTONULL),&info)) {
            const auto& r=info.rcWork;
            if (!shown.fixed) {
                if (before && pos<(horizontal?r.left:r.top)) pos=farEdge;
                if (!before && pos+(horizontal?width:height)>(horizontal?r.right:r.bottom)) pos=nearEdge;
            }
            x=std::clamp(x,r.left,std::max(r.left,r.right-width));
            y=std::clamp(y,r.top,std::max(r.top,r.bottom-height));
        }
        if (!SetWindowPos(window,HWND_TOP,x,y,width,height,SWP_SHOWWINDOW|SWP_NOACTIVATE|SWP_NOOWNERZORDER))
            return false;
        UpdateWindow(window);
        return true;
    }
    void release() {
        if (window) DestroyWindow(window);
        window=nullptr;
        if (font) DeleteObject(font);
        font=nullptr;
    }
public:
    Tooltip() = default;
    Tooltip(const Tooltip&)=delete;
    Tooltip& operator=(const Tooltip&)=delete;
    ~Tooltip() { release(); }
    void close() { release(); shown={}; }
    void update(HWND owner,POINT target,const Hint& next) {
        if (next.text.empty()) { if (!shown.text.empty()) close(); return; }
        const auto now=GetTickCount64();
        if (shown.text!=next.text || shown.delayed!=next.delayed || shown.side!=next.side ||
            shown.style!=next.style || shown.fixed!=next.fixed) {
            release();
            shown=next;
            due=now+(next.delayed?450:0);
        }
        if (now<due) return;
        const auto scale=GetDpiForWindow(owner);
        if (window && origin.x==target.x && origin.y==target.y && dpi==scale && EqualRect(&shown.area,&next.area)) return;
        if (dpi!=scale) release();
        shown.area=next.area;
        origin=target;
        dpi=scale?scale:96;
        if ((!window && !create(owner)) || !place()) close();
    }
};
} // namespace bp::compat::panel
