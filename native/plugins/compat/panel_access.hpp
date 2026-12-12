// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "panel_paint.hpp"
#include <oleacc.h>
#include <memory>
#include <new>

#pragma comment(lib, "oleacc.lib")

namespace bp::compat::panel {

inline constexpr UINT accessAction = WM_APP + 92;

// Only the worker STA reads these values. The snapshot contains the same
// controls and bounds used for native input, with no pointers into QuickJS.
struct Controls {
    HWND window = nullptr;
    std::vector<HitArea> items;
    long focus = 0;

    void update(const std::vector<HitArea>& areas) {
        std::vector<HitArea> next;
        long selected = 0;
        for (const auto& item : areas) {
            if (!item.control) continue;
            next.push_back(item);
            if (item.focused) selected = static_cast<long>(next.size());
        }
        const bool changed = items.size()!=next.size() ||
            !std::equal(items.begin(),items.end(),next.begin(),[](const auto& a,const auto& b) {
                return a.control==b.control && a.role==b.role;
            });
        const bool moved = focus!=selected || changed;
        items.swap(next);
        focus = selected;
        if (changed) NotifyWinEvent(EVENT_OBJECT_REORDER,window,OBJID_CLIENT,CHILDID_SELF);
        else for (size_t i=0;i<items.size();++i) {
            if (next[i].label!=items[i].label)
                NotifyWinEvent(EVENT_OBJECT_NAMECHANGE,window,OBJID_CLIENT,static_cast<long>(i+1));
            if (next[i].value!=items[i].value)
                NotifyWinEvent(EVENT_OBJECT_VALUECHANGE,window,OBJID_CLIENT,static_cast<long>(i+1));
        }
        if (moved && selected && GetFocus()==window)
            NotifyWinEvent(EVENT_OBJECT_FOCUS,window,OBJID_CLIENT,selected);
    }
};

// Simple MSAA children use 1-based indices. A posted action carries the
// underlying node ID so a redraw cannot redirect it to a replacement.
class AccessiblePanel final : public IAccessible {
    LONG refs_ = 1;
    std::weak_ptr<Controls> controls_;
    explicit AccessiblePanel(const std::shared_ptr<Controls>& controls) : controls_(controls) {}
    std::shared_ptr<Controls> state() const {
        auto s = controls_.lock();
        return s && IsWindowVisible(s->window) ? s : nullptr;
    }
    static bool valid(const std::shared_ptr<Controls>& s, VARIANT child) {
        return s && child.vt==VT_I4 && child.lVal>=0 && static_cast<size_t>(child.lVal)<=s->items.size();
    }
    static HRESULT number(VARIANT* result, LONG v) {
        if (!result) return E_POINTER;
        VariantInit(result);
        result->vt=VT_I4;
        result->lVal=v;
        return S_OK;
    }
    static HRESULT text(BSTR* result, const wchar_t* s) {
        if (!result) return E_POINTER;
        *result=nullptr;
        if (!s || !*s) return S_FALSE;
        *result=SysAllocString(s);
        return *result ? S_OK : E_OUTOFMEMORY;
    }
    HRESULT action(VARIANT child, bool focus) {
        auto s=state();
        if (!valid(s,child) || !child.lVal) return E_INVALIDARG;
        const auto& item=s->items[child.lVal-1];
        if (!focus && item.rangeId) return S_FALSE;
        const auto control=item.control;
        if (focus && GetForegroundWindow()!=s->window && !SetForegroundWindow(s->window)) return E_FAIL;
        return PostMessageW(s->window,accessAction,control,focus?1:0) ? S_OK : E_FAIL;
    }
public:
    static LRESULT result(WPARAM wp, const std::shared_ptr<Controls>& controls) {
        auto* object=new(std::nothrow) AccessiblePanel(controls);
        if (!object) return 0;
        const auto value=LresultFromObject(IID_IAccessible,wp,object);
        object->Release();
        return value;
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid,void** p) override {
        if (!p) return E_POINTER;
        *p=nullptr;
        if (iid!=IID_IUnknown && iid!=IID_IDispatch && iid!=IID_IAccessible) return E_NOINTERFACE;
        *p=static_cast<IAccessible*>(this);
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&refs_); }
    ULONG STDMETHODCALLTYPE Release() override {
        const LONG n=InterlockedDecrement(&refs_);
        if (!n) delete this;
        return n;
    }
    HRESULT STDMETHODCALLTYPE GetTypeInfoCount(UINT* n) override {
        if (!n) return E_POINTER;
        *n=0;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetTypeInfo(UINT,LCID,ITypeInfo**) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetIDsOfNames(REFIID,LPOLESTR*,UINT,LCID,DISPID*) override { return DISP_E_UNKNOWNNAME; }
    HRESULT STDMETHODCALLTYPE Invoke(DISPID,REFIID,LCID,WORD,DISPPARAMS*,VARIANT*,EXCEPINFO*,UINT*) override { return DISP_E_MEMBERNOTFOUND; }
    HRESULT STDMETHODCALLTYPE get_accParent(IDispatch** p) override {
        if (!p) return E_POINTER;
        *p=nullptr;
        auto s=state();
        return s ? AccessibleObjectFromWindow(s->window,OBJID_WINDOW,IID_IDispatch,reinterpret_cast<void**>(p)) : S_FALSE;
    }
    HRESULT STDMETHODCALLTYPE get_accChildCount(long* n) override {
        if (!n) return E_POINTER;
        auto s=state();
        *n=s?static_cast<long>(s->items.size()):0;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_accChild(VARIANT child,IDispatch** p) override {
        if (!p) return E_POINTER;
        *p=nullptr;
        return valid(state(),child) ? S_FALSE : E_INVALIDARG;
    }
    HRESULT STDMETHODCALLTYPE get_accName(VARIANT child,BSTR* p) override {
        auto s=state();
        if (!valid(s,child)) return E_INVALIDARG;
        return text(p,child.lVal?s->items[child.lVal-1].label.c_str():L"Plugin controls");
    }
    HRESULT STDMETHODCALLTYPE get_accValue(VARIANT child,BSTR* p) override {
        auto s=state();
        if (!valid(s,child)) return E_INVALIDARG;
        return text(p,child.lVal?s->items[child.lVal-1].value.c_str():nullptr);
    }
    HRESULT STDMETHODCALLTYPE get_accRole(VARIANT child,VARIANT* p) override {
        auto s=state();
        if (!valid(s,child)) return E_INVALIDARG;
        if (!child.lVal) return number(p,ROLE_SYSTEM_PANE);
        const auto& item=s->items[child.lVal-1];
        return number(p,item.rangeId?ROLE_SYSTEM_SLIDER:item.role=="link"?ROLE_SYSTEM_LINK:ROLE_SYSTEM_PUSHBUTTON);
    }
    HRESULT STDMETHODCALLTYPE get_accState(VARIANT child,VARIANT* p) override {
        auto s=state();
        if (!valid(s,child)) return E_INVALIDARG;
        const bool focused=GetFocus()==s->window && child.lVal==s->focus;
        return number(p,STATE_SYSTEM_FOCUSABLE | (focused?STATE_SYSTEM_FOCUSED:0));
    }
    HRESULT STDMETHODCALLTYPE get_accFocus(VARIANT* p) override {
        if (!p) return E_POINTER;
        VariantInit(p);
        const auto s=state();
        return s && GetFocus()==s->window ? number(p,s->focus) : S_FALSE;
    }
    HRESULT STDMETHODCALLTYPE accSelect(long flags,VARIANT child) override {
        return flags==SELFLAG_TAKEFOCUS ? action(child,true) : E_INVALIDARG;
    }
    HRESULT STDMETHODCALLTYPE get_accDefaultAction(VARIANT child,BSTR* p) override {
        auto s=state();
        if (!valid(s,child)) return E_INVALIDARG;
        return text(p,child.lVal && !s->items[child.lVal-1].rangeId ? L"Press" : nullptr);
    }
    HRESULT STDMETHODCALLTYPE accDoDefaultAction(VARIANT child) override { return action(child,false); }
    HRESULT STDMETHODCALLTYPE accLocation(long* x,long* y,long* w,long* h,VARIANT child) override {
        if (!x||!y||!w||!h) return E_POINTER;
        auto s=state();
        if (!valid(s,child)) return E_INVALIDARG;
        RECT r{};
        if (!GetWindowRect(s->window,&r)) return E_FAIL;
        if (child.lVal) {
            RECT area=s->items[child.lVal-1];
            OffsetRect(&area,r.left,r.top);
            r=area;
        }
        *x=r.left; *y=r.top; *w=r.right-r.left; *h=r.bottom-r.top;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE accHitTest(long x,long y,VARIANT* p) override {
        if (!p) return E_POINTER;
        VariantInit(p);
        auto s=state();
        POINT point{x,y};
        RECT r{};
        if (!s || !GetWindowRect(s->window,&r) || !PtInRect(&r,point)) return S_FALSE;
        ScreenToClient(s->window,&point);
        for (size_t i=s->items.size();i;--i)
            if (PtInRect(&s->items[i-1],point)) return number(p,static_cast<long>(i));
        return number(p,CHILDID_SELF);
    }
    HRESULT STDMETHODCALLTYPE accNavigate(long direction,VARIANT start,VARIANT* p) override {
        if (!p) return E_POINTER;
        VariantInit(p);
        auto s=state();
        if (!valid(s,start)) return E_INVALIDARG;
        const auto count=static_cast<long>(s->items.size());
        if (!count) return S_FALSE;
        if (!start.lVal && direction==NAVDIR_FIRSTCHILD) return number(p,1);
        if (!start.lVal && direction==NAVDIR_LASTCHILD) return number(p,count);
        if (start.lVal && direction==NAVDIR_NEXT && start.lVal<count) return number(p,start.lVal+1);
        if (direction==NAVDIR_PREVIOUS && start.lVal>1) return number(p,start.lVal-1);
        return S_FALSE;
    }
    HRESULT STDMETHODCALLTYPE get_accSelection(VARIANT* p) override {
        if (!p) return E_POINTER;
        VariantInit(p);
        return S_FALSE;
    }
    HRESULT STDMETHODCALLTYPE get_accDescription(VARIANT,BSTR* p) override { return text(p,nullptr); }
    HRESULT STDMETHODCALLTYPE get_accHelp(VARIANT,BSTR* p) override { return text(p,nullptr); }
    HRESULT STDMETHODCALLTYPE get_accHelpTopic(BSTR*,VARIANT,long*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE get_accKeyboardShortcut(VARIANT,BSTR* p) override { return text(p,nullptr); }
    HRESULT STDMETHODCALLTYPE put_accName(VARIANT,BSTR) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE put_accValue(VARIANT,BSTR) override { return E_NOTIMPL; }
};
} // namespace bp::compat::panel
