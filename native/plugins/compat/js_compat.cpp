// SPDX-License-Identifier: Apache-2.0
#include "js_compat.hpp"
#include "../plugin_store.hpp"
#include "../package_files.hpp"
#include "../music.hpp"
#include "../../../vendor/quickjs-ng/quickjs.h"
#include <algorithm>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <unordered_map>
#include <vector>
#include <wincodec.h>
#include <dwmapi.h>
#include <commctrl.h>
#include "panel_paint.hpp"
#include "panel_access.hpp"
#include "popup.hpp"
#include <shellapi.h>
#include "vencord_runtime.hpp"
#include "account_anchor.hpp"



#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "dwmapi.lib")

namespace bp::compat {

namespace {

// Callback dispatch registry: native bindings receive only a JSContext, so
// ownership is resolved per invoking context. All dispatch happens on the
// UI thread that owns the tick timers; runtimes never cross-call.
struct RuntimeRegistry {
    std::unordered_map<JSContext*, JsCompatRuntime*> byContext;
};
RuntimeRegistry& registry() {
    static RuntimeRegistry r;
    return r;
}

constexpr UINT_PTR kTickTimer = 101;
constexpr UINT_PTR kInputTimer = 102;
constexpr UINT_PTR kMotionTimer = 103;
constexpr UINT kInputFrame = WM_APP + 1;
constexpr int kCell = 32;

std::string wideToNarrow(const std::wstring& text) {
    if (text.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), -1, nullptr, 0, nullptr, nullptr);
    std::string out(n > 0 ? n - 1 : 0, '\0');
    if (n > 0) WideCharToMultiByte(CP_UTF8, 0, text.c_str(), -1, out.data(), n, nullptr, nullptr);
    return out;
}

std::wstring narrowToWide(const std::string& text) {
    if (text.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, nullptr, 0);
    std::wstring out(n > 0 ? n - 1 : 0, L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, out.data(), n);
    return out;
}

// Decodes the first GIF frame into a top-down BGRA sheet buffer.
bool decodeSheet(const std::filesystem::path& file, std::vector<uint32_t>& pixels, uint32_t& width, uint32_t& height) {
    // Host apps (the manager's UI thread) may not initialize COM; WIC needs it
    // on the calling thread. S_FALSE means COM was already initialized here.
    const HRESULT comHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const bool ownCom = SUCCEEDED(comHr);
    IWICImagingFactory* factory = nullptr;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)))) {
        if (ownCom) CoUninitialize();
        return false;
    }
    IWICBitmapDecoder* decoder = nullptr;
    bool ok = SUCCEEDED(factory->CreateDecoderFromFilename(file.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnLoad, &decoder)) && decoder;
    if (ok) {
        IWICBitmapFrameDecode* frame = nullptr;
        ok = SUCCEEDED(decoder->GetFrame(0, &frame)) && frame;
        if (ok) {
            // GIF frames decode natively as palette indices; convert to
            // 32bpp BGRA so the alpha channel (GIF transparency) survives.
            IWICFormatConverter* converter = nullptr;
            ok = SUCCEEDED(factory->CreateFormatConverter(&converter)) && converter;
            if (ok) {
                ok = SUCCEEDED(converter->Initialize(frame, GUID_WICPixelFormat32bppBGRA,
                        WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeMedianCut)) && converter;
            }
            if (ok) {
                ok = SUCCEEDED(frame->GetSize(&width, &height)) && width >= kCell && height >= kCell && width <= 2048 && height <= 2048;
            }
            if (ok) {
                pixels.assign(width * height, 0);
                WICRect rect{ 0, 0, static_cast<INT>(width), static_cast<INT>(height) };
                ok = SUCCEEDED(converter->CopyPixels(&rect, width * 4, width * height * 4,
                        reinterpret_cast<BYTE*>(pixels.data())));
            }
            if (converter) converter->Release();
            frame->Release();
        }
        decoder->Release();
    }
    factory->Release();
    if (ownCom) CoUninitialize();
    return ok;
}

std::wstring readStyleString(JSContext* ctx, JSValue style, const char* key) {
    if (!JS_IsObject(style)) return {};
    JSValue value = JS_GetPropertyStr(ctx, style, key);
    const char* text = JS_ToCString(ctx, value);
    std::wstring out = text ? narrowToWide(text) : std::wstring();
    if (text) JS_FreeCString(ctx, text);
    JS_FreeValue(ctx, value);
    return out;
}

} // namespace

struct JsCompatRuntime::Impl {
    HWND clientWindow = nullptr;
    std::filesystem::path spriteFile;
    std::filesystem::path sourceFile;
    JSRuntime* runtime = nullptr;
    std::shared_ptr<music::Player> media;
    music::State snapshot;
    bool allowMediaControl{};
    ULONGLONG deadline = 0;
    bool interrupted = false;
    void budget(DWORD ms) { deadline = GetTickCount64() + ms; }
    JSContext* context = nullptr;
    JSValue global = JS_UNDEFINED;
    struct Frame { uint32_t id; JSValue callback; };
    uint32_t nextFrame = 0;
    std::vector<Frame> frames;
    JSValue mouseCallback = JS_UNDEFINED;
    std::vector<std::pair<std::string, JSValue>> windowListeners;
    JSValue tree = JS_UNDEFINED;
    panel::Value spriteStyle() {
        budget(10);
        JSValue style = JS_GetPropertyStr(context, tree, "spriteStyle");
        if (JS_IsException(style)) {
            JS_FreeValue(context, JS_GetException(context));
            return {context, JS_UNDEFINED};
        }
        return {context, style};
    }
    std::filesystem::path surfaceDir;
    std::string surfaceName = "plugin-surface";
    std::vector<uint8_t> lastSurfaceBuf;
    bool lastSurfaceEmpty = true;
    unsigned long long surfaceSeq = 0;
    // Surface placement on the client frame (compositor maps meta x/y).
    int surfaceX = 20, surfaceY = 20;
    int publishedX = 0, publishedY = 0, publishedW = 0, publishedH = 0;
    const char* bootScript = nullptr;
    std::vector<uint32_t> sheet;
    uint32_t sheetWidth = 0, sheetHeight = 0;
    HWND overlay = nullptr;
    HWND tickHwnd = nullptr;
    bool inputPending = false, dragTimer = false;
    std::chrono::steady_clock::time_point lastDrag{};
    void requestInputFrame(bool dragging = false) {
        if (inputPending || !tickHwnd) return;
        // Discrete actions go through the queue immediately. Limit repeated
        // drag updates and let release supersede a pending timer.
        if (dragging && std::chrono::steady_clock::now()-lastDrag < std::chrono::milliseconds(16)) {
            if (!dragTimer) dragTimer = SetTimer(tickHwnd,kInputTimer,16,nullptr) != 0;
            if (dragTimer) return;
        }
        if (dragging) lastDrag = std::chrono::steady_clock::now();
        inputPending = PostMessageW(tickHwnd,kInputFrame,0,0) != 0;
    }
    std::chrono::steady_clock::time_point startedAt;
    int left = 0, top = 0;
    HDC layerDc = nullptr;
    HBITMAP layerBitmap = nullptr;
    HGDIOBJ previousBitmap = nullptr;
    uint32_t* pixels = nullptr;
    POINT lastPosition{};
    int lastCellX = -1, lastCellY = -1;

    int layerWidth = 0, layerHeight = 0;
    bool panelDirty = true;
    bool animating = false, motionTimer = false;
    void setMotionTimer(bool active) {
        if (!tickHwnd || active == motionTimer) return;
        if (active) motionTimer = SetTimer(tickHwnd,kMotionTimer,16,nullptr) != 0;
        else {
            KillTimer(tickHwnd,kMotionTimer);
            motionTimer = false;
        }
    }
    std::unique_ptr<panel::AccountAnchor> anchor;
    int availableWidth = 320;
    int viewportWidth = 0, viewportHeight = 0;

    std::vector<panel::HitArea> hitRegions;
    panel::Hint hint;
    panel::Tooltip tooltip;
    uint32_t activeRange = 0;
    int pressed = -1;
    int hovered = -1;
    POINT pointer{};
    bool hoverChanged = false;
    bool acceptsInput = false;
    struct Press { POINT point; bool context; uint32_t range; bool drag; };
    std::vector<Press> clicks;
    panel::Popup popup{[this](bool dragging) { requestInputFrame(dragging); }};
    bool rightPressed = false;
    bool userAction = false;

    std::shared_ptr<panel::Controls> controls;
    struct Key { const char* type; uint32_t control; };
    std::vector<Key> keys;
    bool keyboard = false;
    void queueKey(const char* type, uint32_t control = 0) {
        if (keys.size() < 32) keys.push_back({type,control});
        requestInputFrame();
    }
    void endFocus() {
        keys.clear();
        if (keyboard) queueKey("key:blur");
        keyboard = false;
    }
    void returnToClient() {
        if (!overlay || !keyboard || GetForegroundWindow()!=overlay) return;
        const HWND target=static_cast<HWND>(GetPropW(overlay,L"BetterPhoenix.LayerClient"));
        if (target && IsWindowVisible(target) && !IsIconic(target)) SetForegroundWindow(target);
    }
    void processKeys() {
        if (!JS_IsObject(panelLayout) || keys.empty()) return;
        panel::Value fn(context, JS_GetPropertyStr(context,panelLayout,"event"));
        auto pending=std::move(keys);
        keys.clear();
        for (const auto& key:pending) {
            if (!keyboard && !key.control && strcmp(key.type,"key:blur")) continue;
            panel::Value type(context,JS_NewString(context,key.type));
            JSValue args[]{JS_NewInt32(context,0),JS_NewInt32(context,0),type.v,JS_NewUint32(context,key.control)};
            userAction = !key.control && (!strcmp(key.type,"key:Enter") || !strcmp(key.type,"key: "));
            panel::Value handled(context,JS_Call(context,fn.v,panelLayout,4,args));
            userAction=false;
            if (JS_IsException(handled.v)) {
                panel::Value error(context,JS_GetException(context));
                break;
            }
            if (JS_IsObject(handled.v) && !strcmp(key.type,"key:ContextMenu"))
                popup.request(overlay,{static_cast<LONG>(handled.number(0)),static_cast<LONG>(handled.number(1))});
            if (JS_ToBool(context,handled.v)) panelDirty=true;
        }
    }

    int hit(POINT p) const {
        for (int n = static_cast<int>(hitRegions.size()) - 1; n >= 0; --n)
            if (PtInRect(&hitRegions[n], p)) return n;
        return -1;
    }

    // This subclass only runs on the worker's own layered window. Queue
    // callbacks until the tick to avoid re-entering JS while presenting.
    static LRESULT CALLBACK panelProc(HWND w, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data) {
        auto& self = *reinterpret_cast<Impl*>(data);
        POINT point{static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp))};
        switch (msg) {
        case WM_GETOBJECT:
            if (static_cast<LONG>(lp)==OBJID_CLIENT && self.controls && !self.controls->items.empty())
                return panel::AccessiblePanel::result(wp,self.controls);
            break;
        case panel::accessAction:
            if (self.controls && IsWindowVisible(w) && wp && (!lp || GetFocus()==w))
                self.queueKey(lp ? "key:focus" : "key:Enter",static_cast<uint32_t>(wp));
            return 0;
        case WM_SETFOCUS:
            self.keyboard = true;
            self.queueKey("key:focus");
            return 0;
        case WM_KILLFOCUS:
            if (GetPropW(reinterpret_cast<HWND>(wp),L"BetterPhoenix.PopupOwner")!=w) self.endFocus();
            return 0;
        case WM_GETDLGCODE:
            return DLGC_WANTALLKEYS;
        case WM_KEYDOWN:
            if (!self.keyboard || self.popup.active()) return 0;
            switch (wp) {
            case VK_ESCAPE: self.returnToClient(); self.endFocus(); return 0;
            case VK_TAB: self.queueKey(GetKeyState(VK_SHIFT)<0?"key:BackTab":"key:Tab"); break;
            case VK_RETURN: case VK_SPACE:
                if (!(lp & (1LL<<30))) self.queueKey(wp==VK_RETURN?"key:Enter":"key: ");
                break;
            case VK_LEFT: self.queueKey("key:ArrowLeft"); break;
            case VK_RIGHT: self.queueKey("key:ArrowRight"); break;
            case VK_UP: self.queueKey("key:ArrowUp"); break;
            case VK_DOWN: self.queueKey("key:ArrowDown"); break;
            case VK_HOME: self.queueKey("key:Home"); break;
            case VK_END: self.queueKey("key:End"); break;
            case VK_F10: if (GetKeyState(VK_SHIFT)<0) self.queueKey("key:ContextMenu"); break;
            case VK_APPS: self.queueKey("key:ContextMenu"); break;
            }
            return 0;
        case WM_CLOSE:
            self.returnToClient();
            self.endFocus();
            return 0;
        case WM_NCHITTEST:
            ScreenToClient(w, &point);
            return self.hit(point) >= 0 ? HTCLIENT : HTTRANSPARENT;
        case WM_SETCURSOR: {
            POINT cursor{};
            GetCursorPos(&cursor);
            ScreenToClient(w,&cursor);
            const bool hand=std::any_of(self.hitRegions.begin(),self.hitRegions.end(),
                [&](const auto& area){ return area.hand && PtInRect(&area,cursor); });
            SetCursor(LoadCursorW(nullptr,hand?IDC_HAND:IDC_ARROW));
            return TRUE;
        }
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;
        case WM_RBUTTONDOWN:
        case WM_LBUTTONDOWN:
            self.tooltip.close();
            self.rightPressed = msg == WM_RBUTTONDOWN;
            self.pressed = self.hit(point);
            self.activeRange = self.pressed >= 0 && !self.rightPressed ? self.hitRegions[self.pressed].rangeId : 0;
            if (self.pressed >= 0) SetCapture(w);
            return 0;
        case WM_RBUTTONUP:
        case WM_LBUTTONUP:
            if (self.pressed >= 0 && self.rightPressed == (msg == WM_RBUTTONUP) &&
                (self.activeRange || self.pressed == self.hit(point)) && self.clicks.size() < 8)
                self.clicks.push_back({point,self.rightPressed,self.activeRange,false});
            if (!self.clicks.empty()) self.requestInputFrame();
            self.activeRange = 0;
            self.pressed = -1;
            if (GetCapture() == w) ReleaseCapture();
            return 0;
        case WM_CANCELMODE:
        case WM_CAPTURECHANGED:
            if (self.activeRange && !self.clicks.empty() && self.clicks.back().drag &&
                self.clicks.back().range == self.activeRange) self.clicks.pop_back();
            self.activeRange = 0;
            self.pressed = -1;
            if (msg == WM_CANCELMODE && GetCapture()==w) ReleaseCapture();
            return 0;
        case WM_MOUSEMOVE: {
            if ((wp & MK_LBUTTON) && self.activeRange) {
                // Coalesce high-frequency samples and reserve room for release.
                if (!self.clicks.empty() && self.clicks.back().drag && self.clicks.back().range == self.activeRange)
                    self.clicks.back().point = point;
                else if (self.clicks.size() < 7)
                    self.clicks.push_back({point,false,self.activeRange,true});
            }
            const int next = self.hit(point);
            if (next != self.hovered) {
                self.hovered = next;
                self.pointer = point;
                self.hoverChanged = true;
                TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, w, 0};
                TrackMouseEvent(&track);
            }
            if (self.hoverChanged || !self.clicks.empty()) self.requestInputFrame(self.activeRange!=0);
            return 0;
        }
        case WM_MOUSELEAVE:
            self.tooltip.close();
            self.hovered = -1;
            self.pointer = {-1, -1};
            self.hoverChanged = true;
            self.requestInputFrame();
            return 0;
        case WM_NCDESTROY:
            RemoveWindowSubclass(w, panelProc, id);
            break;
        }
        return DefSubclassProc(w, msg, wp, lp);
    }

    void processPointer() {
        if (!JS_IsObject(panelLayout) || (!hoverChanged && clicks.empty())) return;
        panel::Value fn(context, JS_GetPropertyStr(context, panelLayout, "event"));
        auto invoke = [&](POINT pt, const char* type, uint32_t range = 0) {
            JSValue args[]{JS_NewInt32(context, pt.x), JS_NewInt32(context, pt.y), JS_NewString(context, type),JS_NewUint32(context,range)};
            panel::Value handled(context, JS_Call(context, fn.v, panelLayout, 4, args));
            JS_FreeValue(context, args[2]);
            if (JS_IsException(handled.v)) {
                panel::Value error(context, JS_GetException(context));
                return;
            }
            if (JS_ToBool(context, handled.v)) panelDirty = true;
        };
        if (hoverChanged) { invoke(pointer, "hover"); hoverChanged = false; }
        auto pending = std::move(clicks);
        clicks.clear();
        for (const auto& press : pending) {
            if (popup.active()) popup.close(context,global);
            userAction = !press.context && !press.drag;
            invoke(press.point, press.context ? "context" : press.drag ? "drag" : "click",press.range);
            userAction = false;
            if (press.context) popup.request(overlay,press.point);
        }
    }

    void resetPointer() {
        tooltip.close();
        if (overlay && GetCapture() == overlay) ReleaseCapture();
        activeRange = 0;
        pressed = hovered = -1;
        pointer = {-1, -1};
        hoverChanged = true;
        clicks.clear();
    }

    bool allocateBitmap(int width, int height) {
        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth = width;
        info.bmiHeader.biHeight = -height;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        layerDc = CreateCompatibleDC(nullptr);
        if (!layerDc) return false;
        void* bits = nullptr;
        layerBitmap = CreateDIBSection(layerDc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (!layerBitmap || !bits) { clearLayer(); return false; }
        previousBitmap = SelectObject(layerDc, layerBitmap);
        if (!previousBitmap || previousBitmap == HGDI_ERROR) { clearLayer(); return false; }
        pixels = static_cast<uint32_t*>(bits);
        layerWidth = width;
        layerHeight = height;
        return true;
    }

    bool createLayer(int width, int height, const wchar_t* title, bool interactive = false) {
        if (!allocateBitmap(width, height)) return false;
        overlay = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOOLWINDOW | (interactive ? 0 : WS_EX_TRANSPARENT) | WS_EX_NOACTIVATE,
            L"Static", title, WS_POPUP, 0, 0, width, height, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
        if (!overlay) { clearLayer(); return false; }
        if (interactive && !SetWindowSubclass(overlay, panelProc, 1, reinterpret_cast<DWORD_PTR>(this))) {
            clearLayer();
            return false;
        }
        if (interactive) {
            controls = std::make_shared<panel::Controls>();
            controls->window=overlay;
        }
        acceptsInput = interactive;
        return true;
    }

    void clearLayer() {
        setMotionTimer(false);
        returnToClient();
        endFocus();
        controls.reset();
        if (context) popup.close(context,global);
        resetPointer();
        acceptsInput = false;
        if (overlay) {
            RemovePropW(overlay, L"BetterPhoenix.LayerClient");
            DestroyWindow(overlay);
        }
        overlay = nullptr;
        releaseBitmap();
    }

    void releaseBitmap() {
        if (layerDc && previousBitmap && previousBitmap != HGDI_ERROR) SelectObject(layerDc, previousBitmap);
        if (layerBitmap) DeleteObject(layerBitmap);
        if (layerDc) DeleteDC(layerDc);
        previousBitmap = nullptr;
        layerDc = nullptr;
        layerBitmap = nullptr;
        pixels = nullptr;
        layerWidth = layerHeight = 0;
        lastCellX = lastCellY = -1;
    }

    void hideLayer() {
        tooltip.close();
        setMotionTimer(false);
        if (animating) panelDirty = true;
        if (context) popup.close(context,global);
        if (overlay && IsWindowVisible(overlay)) { endFocus(); resetPointer(); ShowWindow(overlay, SW_HIDE); }
    }

    bool presentLayer(HWND client, POINT target, bool changed) {
        const bool moved = lastPosition.x != target.x || lastPosition.y != target.y;
        if (changed) {
            POINT source{};
            SIZE size{layerWidth, layerHeight};
            BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
            if (!UpdateLayeredWindow(overlay, nullptr, &target, &size, layerDc, &source, 0, &blend, ULW_ALPHA)) {
                hideLayer();
                return false;
            }
            ++framesRendered;
        }
        // Keep sibling layers together without reordering them on every tick.
        if (GetPropW(overlay, L"BetterPhoenix.LayerClient") != client)
            SetPropW(overlay, L"BetterPhoenix.LayerClient", client);
        HWND before = GetWindow(client, GW_HWNDPREV);
        HWND sibling = before;
        for (unsigned n = 0; sibling && sibling != overlay && n < 64; ++n) {
            if (GetPropW(sibling, L"BetterPhoenix.LayerClient") != client) break;
            sibling = GetWindow(sibling, GW_HWNDPREV);
        }
        const bool reorder = sibling != overlay && !(keyboard && GetForegroundWindow()==overlay);
        if (!reorder && !moved && IsWindowVisible(overlay)) return true;
        if (!before || (GetWindowLongPtrW(before, GWL_EXSTYLE) & WS_EX_TOPMOST)) before = HWND_TOP;
        const UINT flags = SWP_SHOWWINDOW | SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_NOSIZE |
            (reorder ? 0u : SWP_NOZORDER);
        if (!SetWindowPos(overlay, before, target.x, target.y, 0, 0, flags)) { hideLayer(); return false; }
        lastPosition = target;
        return true;
    }

    void presentSprite(HWND client, POINT origin, int width, int height, int sx, int sy) {
        if (!client || width < kCell || height < kCell) { hideLayer(); return; }
        POINT target{origin.x + std::clamp(left, 0, width - kCell),
                     origin.y + std::clamp(top, 0, height - kCell)};
        const bool changed = lastCellX != sx || lastCellY != sy;
        if (changed) {
            for (int row = 0; row < kCell; ++row) {
                const auto* source = sheet.data() + (sy + row) * sheetWidth + sx;
                std::memcpy(pixels + row * kCell, source, kCell * sizeof(uint32_t));
            }
        }
        if (presentLayer(client, target, changed)) { lastCellX = sx; lastCellY = sy; }
    }
    bool started = false;
    unsigned long long ticks = 0;
    unsigned long long framesRendered = 0;
    std::vector<std::string> log;
    struct Timer {
        unsigned long long id;
        JSValue callback;
        std::chrono::steady_clock::time_point due;
        std::chrono::milliseconds interval;
    };
    std::vector<Timer> timers;
    unsigned long long nextTimerId = 1;
    addon::Values storage, saved;
    std::filesystem::path workspace;
    std::wstring owner, notice;
    bool dirty = false, accepted = false;
    ULONGLONG nextFlush = 0;
    bool store(const std::string& key, const std::string& value) {
        if (key.size() > addon::maxKey || value.size() > addon::maxValue) return false;
        const auto found = storage.find(key);
        if (found != storage.end() && found->second == value) return true;
        if (storage.size() >= addon::maxEntries && found == storage.end()) return false;
        size_t total = key.size() + value.size();
        for (const auto& [k, v] : storage)
            if (k != key) total += k.size() + v.size();
        if (total > addon::maxBytes) return false;
        storage[key] = value;
        dirty = true;
        return true;
    }
    // BD lifecycle: module.exports captured when it is an object with
    // function-typed start/stop members; retained beyond the eval scope.
    JSValue panelLayout = JS_UNDEFINED;
    JSValue userCss = JS_UNDEFINED;
    JSValue cleanup = JS_UNDEFINED;
    JSValue lifecycle = JS_UNDEFINED;
    bool hasLifecycle = false;
};

JsCompatRuntime* JsCompatRuntime::fromContext(JSContext* ctx) {
    auto it = registry().byContext.find(ctx);
    return it == registry().byContext.end() ? nullptr : it->second;
}

void JsCompatRuntime::setPanelCss(const std::string& css) {
    auto* i=impl_;
    if (!i->context || !nativePanel_ || i->interrupted) return;
    // Hold one string per revision. Keep it out of the plugin's DOM and storage.
    JSValue next=css.empty() ? JS_UNDEFINED : JS_NewStringLen(i->context,css.data(),css.size());
    if (JS_IsException(next)) {
        JS_FreeValue(i->context,JS_GetException(i->context));
        lastError_=L"Could not apply plugin styles.";
        return;
    }
    JS_FreeValue(i->context,i->userCss);
    i->userCss=next;
    i->panelDirty=true;
    i->requestInputFrame();
}

HWND JsCompatRuntime::keyboardPanel() const {
    auto* i=impl_;
    return i && i->controls && !i->controls->items.empty() && IsWindowVisible(i->overlay) ? i->overlay : nullptr;
}

bool JsCompatRuntime::timedOut() const { return impl_->interrupted; }
unsigned long long JsCompatRuntime::tickCount() const { return impl_->ticks; }
unsigned long long JsCompatRuntime::framesRendered() const { return impl_->framesRendered; }

std::wstring JsCompatRuntime::styleValue(const char* key) const {
    if (!impl_->context || !JS_IsObject(impl_->tree)) return {};
    return readStyleString(impl_->context, impl_->spriteStyle().v, key);
}

bool JsCompatRuntime::overlayVisible() const {
    return impl_->overlay != nullptr && IsWindowVisible(impl_->overlay) != FALSE;
}


const std::vector<std::string>& JsCompatRuntime::pluginLog() const { return impl_->log; }

static JSValue bpRequestAnimationFrame(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    auto* self = JsCompatRuntime::fromContext(ctx);
    if (!self) return JS_ThrowInternalError(ctx, "requestAnimationFrame: unknown runtime context");
    if (argc < 1 || !JS_IsFunction(ctx, argv[0])) return JS_ThrowTypeError(ctx, "requestAnimationFrame expects a function");
    auto& state = *self->impl();
    if (state.frames.size() >= 4096) return JS_ThrowRangeError(ctx, "Too many pending animation callbacks");
    const auto id = ++state.nextFrame;
    state.frames.push_back({id, JS_DupValue(ctx, argv[0])});
    return JS_NewUint32(ctx, id);
}

static JSValue bpCancelAnimationFrame(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    auto* self = JsCompatRuntime::fromContext(ctx);
    if (!self || argc < 1) return JS_UNDEFINED;
    uint32_t id = 0;
    if (JS_ToUint32(ctx, &id, argv[0]) < 0) return JS_EXCEPTION;
    auto& frames = self->impl()->frames;
    auto found = std::find_if(frames.begin(), frames.end(), [id](const auto& f) { return f.id == id; });
    if (found != frames.end()) {
        JS_FreeValue(ctx, found->callback);
        frames.erase(found);
    }
    return JS_UNDEFINED;
}

static JSValue bpMatchMedia(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    size_t length{};
    const char* raw = argc ? JS_ToCStringLen(ctx, &length, argv[0]) : nullptr;
    if (argc && !raw) return JS_EXCEPTION;
    std::string query;
    if (raw && length <= 512) {
        for (size_t n = 0; n < length; ++n) {
            const char c = raw[n];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f') continue;
            query += c >= 'A' && c <= 'Z' ? static_cast<char>(c + 'a' - 'A') : c;
        }
    }
    JSValue media = JS_NewStringLen(ctx, raw ? raw : "", length);
    if (raw) JS_FreeCString(ctx, raw);
    const bool reduced = panel::reducedMotion();
    const bool matches = query == "(prefers-reduced-motion:no-preference)" ? !reduced :
        reduced && (query == "(prefers-reduced-motion:reduce)" || query == "(prefers-reduced-motion)");
    JSValue result = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, result, "media", media);
    JS_SetPropertyStr(ctx, result, "matches", JS_NewBool(ctx, matches));
    return result;
}



static JSValue bpAddEventListener(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    if (argc < 2) return JS_ThrowTypeError(ctx, "Missing argument");
    auto* self = JsCompatRuntime::fromContext(ctx);
    if (!self) return JS_ThrowInternalError(ctx, "addEventListener: unknown runtime context");
    const char* name = JS_ToCString(ctx, argv[0]);
    if (name && strcmp(name, "mousemove") == 0) {
        if (!JS_IsFunction(ctx, argv[1])) {
            if (name) JS_FreeCString(ctx, name);
            return JS_ThrowTypeError(ctx, "addEventListener(\"mousemove\") expects a function");
        }
        JS_DupValue(ctx, (JSValue)argv[1]);
        JS_FreeValue(ctx, self->impl()->mouseCallback);
        self->impl()->mouseCallback = argv[1];
    }
    if (name) JS_FreeCString(ctx, name);
    return JS_UNDEFINED;
}

// ---------------------------------------------------------------------------
// The shared JS prototype in addon_dom.inc implements tree mutations.

static JSValue bpCreateRealElement(JSContext* ctx, JSValueConst doc, const char* tag) {
    JSValue element = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, element, "nodeType", JS_NewInt32(ctx, 1));
    JS_SetPropertyStr(ctx, element, "tagName", JS_NewString(ctx, tag));
    JS_SetPropertyStr(ctx, element, "nodeName", JS_NewString(ctx, tag));
    JS_SetPropertyStr(ctx, element, "style", JS_NewObject(ctx));
    JS_SetPropertyStr(ctx, element, "dataset", JS_NewObject(ctx));
    JS_SetPropertyStr(ctx, element, "childNodes", JS_NewArray(ctx));
    JS_SetPropertyStr(ctx, element, "parentNode", JS_NULL);
    JS_SetPropertyStr(ctx, element, "ownerDocument", JS_DupValue(ctx, doc));
    return element;
}

static JSValue bpCreateElementV2(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    auto* self = JsCompatRuntime::fromContext(ctx);
    if (!self) return JS_ThrowInternalError(ctx, "createElement: unknown runtime context");
    std::string tag = "DIV";
    if (argc >= 1) {
        const char* name = JS_ToCString(ctx, argv[0]);
        if (name) { tag = name; JS_FreeCString(ctx, name); }
    }
    // Uppercase the tag like the DOM does.
    for (char& c : tag) c = static_cast<char>(toupper(static_cast<unsigned char>(c)));
    JSValue doc = JS_GetPropertyStr(ctx, self->impl()->global, "document");
    JSValue element = bpCreateRealElement(ctx, doc, tag.c_str());
    JS_FreeValue(ctx, doc);
    return element;
}

// window.addEventListener/removeEventListener: newer oneko.js revisions
// register beforeunload listeners with an AbortSignal. Listeners are stored
// per runtime; beforeunload is dispatched once from stop().
static JSValue bpWindowAddEventListener(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    auto* self = JsCompatRuntime::fromContext(ctx);
    if (!self || argc < 2 || !JS_IsFunction(ctx, argv[1])) return JS_ThrowTypeError(ctx, "window.addEventListener expects (type, function)");
    const char* type = JS_ToCString(ctx, argv[0]);
    std::string name = type ? type : "";
    if (type) JS_FreeCString(ctx, type);
    // An already-aborted signal means the listener never registers.
    if (argc >= 3 && JS_IsObject(argv[2])) {
        JSValue signal = JS_GetPropertyStr(ctx, argv[2], "signal");
        bool aborted = false;
        if (JS_IsObject(signal)) {
            JSValue flag = JS_GetPropertyStr(ctx, signal, "aborted");
            aborted = JS_ToBool(ctx, flag) == 1;
            JS_FreeValue(ctx, flag);
        }
        JS_FreeValue(ctx, signal);
        if (aborted) return JS_UNDEFINED;
    }
    if (name.size() > 256 || self->impl()->windowListeners.size() >= 1024)
        return JS_ThrowRangeError(ctx, "Listener limit reached");
    JS_DupValue(ctx, argv[1]);
    self->impl()->windowListeners.push_back({ name, argv[1] });
    return JS_UNDEFINED;
}

static JSValue bpWindowRemoveEventListener(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    auto* self = JsCompatRuntime::fromContext(ctx);
    if (!self || argc < 2) return JS_UNDEFINED;
    const char* type = JS_ToCString(ctx, argv[0]);
    std::string name = type ? type : "";
    if (type) JS_FreeCString(ctx, type);
    auto& list = self->impl()->windowListeners;
    for (auto it = list.begin(); it != list.end(); ++it) {
        if (it->first == name && JS_IsStrictEqual(ctx, it->second, argv[1])) {
            JS_FreeValue(ctx, it->second);
            list.erase(it);
            break;
        }
    }
    return JS_UNDEFINED;
}

// AbortController: signal{aborted} + abort() flipping it; new-able.
static JSValue bpAbortFn(JSContext* ctx, JSValueConst this_val, int, JSValueConst*) {
    JSValue signal = JS_GetPropertyStr(ctx, this_val, "signal");
    if (JS_IsObject(signal)) {
        JS_SetPropertyStr(ctx, signal, "aborted", JS_NewBool(ctx, true));
    }
    JS_FreeValue(ctx, signal);
    return JS_UNDEFINED;
}

static JSValue bpAbortControllerCtor(JSContext* ctx, JSValueConst this_val, int, JSValueConst*) {
    if (!JS_IsObject(this_val)) return JS_ThrowTypeError(ctx, "AbortController must be constructed with new");
    JSValue signal = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, signal, "aborted", JS_NewBool(ctx, false));
    JS_SetPropertyStr(ctx, this_val, "signal", signal);
    JS_SetPropertyStr(ctx, this_val, "abort", JS_NewCFunction(ctx, bpAbortFn, "abort", 0));
    return JS_DupValue(ctx, this_val);
}

// console.* → per-plugin log, in order, truthfully.
static const char* kConsoleLevels[] = { "log", "warn", "error", "info", "debug" };
template <int Idx>
static JSValue bpConsoleMethodMagic(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv, int) {
    auto* self = JsCompatRuntime::fromContext(ctx);
    std::string line = kConsoleLevels[Idx];
    line += ": ";
    for (int i = 0; i < argc; ++i) {
        if (i) line += " ";
        const char* text = JS_ToCString(ctx, argv[i]);
        if (text) line.append(text, (std::min)(std::strlen(text), size_t{4096} - (std::min)(line.size(), size_t{4096})));
        else line += "?";
        if (text) JS_FreeCString(ctx, text);
        if (line.size() >= 4096) break;
    }
    if (self && self->impl()->log.size() < 256) self->impl()->log.push_back(std::move(line));
    return JS_UNDEFINED;
}

// Use elapsed time for deadlines. Extra input, render or test ticks must
// never move time forward or flush a debounced callback early.
static JSValue bpScheduleTimer(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv, bool repeat) {
    auto* self = JsCompatRuntime::fromContext(ctx);
    if (!self) return JS_ThrowInternalError(ctx, "timer: unknown runtime context");
    if (argc < 1 || !JS_IsFunction(ctx, argv[0])) return JS_ThrowTypeError(ctx, "timer expects a callback function");
    int32_t delay = 0;
    if (argc >= 2 && JS_ToInt32(ctx, &delay, argv[1]) < 0) return JS_EXCEPTION;
    const auto wait = std::chrono::milliseconds(std::max(0,delay));
    auto* i = self->impl();
    if (i->timers.size() >= 4096) return JS_ThrowRangeError(ctx, "Too many pending timers");
    const auto period = repeat ? std::max(wait,std::chrono::milliseconds(1)) : std::chrono::milliseconds(0);
    JS_DupValue(ctx, argv[0]);
    i->timers.push_back({ i->nextTimerId++, argv[0], std::chrono::steady_clock::now() + wait, period });
    return JS_NewInt64(ctx, (int64_t)i->nextTimerId - 1);
}


static JSValue bpSetTimeout(JSContext* ctx, JSValueConst t, int n, JSValueConst* a) { return bpScheduleTimer(ctx, t, n, a, false); }
static JSValue bpSetInterval(JSContext* ctx, JSValueConst t, int n, JSValueConst* a) { return bpScheduleTimer(ctx, t, n, a, true); }

static JSValue bpClearTimer(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    auto* self = JsCompatRuntime::fromContext(ctx);
    if (!self || argc == 0) return JS_UNDEFINED;
    int64_t id = 0;
    if (JS_ToInt64(ctx, &id, argv[0]) < 0) return JS_EXCEPTION;
    auto& timers = self->impl()->timers;
    const auto it = std::find_if(timers.begin(), timers.end(),
        [id](const auto& timer) { return timer.id == static_cast<unsigned long long>(id); });
    if (it != timers.end()) {
        JS_FreeValue(ctx, it->callback);
        timers.erase(it);
    }
    return JS_UNDEFINED;
}

// Native bindings are captured by the installed API, never exported separately.
static bool readString(JSContext* ctx, JSValueConst v, std::string& out) {
    size_t n = 0;
    const char* bytes = JS_ToCStringLen(ctx, &n, v);
    if (!bytes) return false;
    out.assign(bytes, n);
    JS_FreeCString(ctx, bytes);
    return true;
}
static JSValue storageRead(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    auto* self = JsCompatRuntime::fromContext(ctx);
    if (!self || argc < 1) return JS_ThrowTypeError(ctx, "Missing key");
    std::string key;
    if (!readString(ctx, argv[0], key)) return JS_EXCEPTION;
    auto& values = self->impl()->storage;
    const auto entry = values.find(key);
    if (entry == values.end()) return JS_UNDEFINED;
    return JS_NewStringLen(ctx, entry->second.data(), entry->second.size());
}

static JSValue storageWrite(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    auto* self = JsCompatRuntime::fromContext(ctx);
    if (!self || argc < 1) return JS_ThrowTypeError(ctx, "Missing key");
    std::string key, value;
    if (!readString(ctx, argv[0], key)) return JS_EXCEPTION;
    auto* state = self->impl();
    if (argc == 1) {
        if (state->storage.erase(key)) state->dirty = true;
    } else {
        if (!readString(ctx, argv[1], value)) return JS_EXCEPTION;
        if (!state->store(key, value)) return JS_ThrowRangeError(ctx, "Plugin storage limit reached");
    }
    return JS_UNDEFINED;
}

static JSValue storageKeys(JSContext* ctx, JSValueConst, int, JSValueConst*) {
    auto* self = JsCompatRuntime::fromContext(ctx);
    if (!self) return JS_EXCEPTION;
    JSValue result = JS_NewArray(ctx);
    uint32_t index = 0;
    for (const auto& [key, value] : self->impl()->storage)
        if (!key.empty() && key.front() == 'L')
            JS_SetPropertyUint32(ctx, result, index++, JS_NewStringLen(ctx, key.data() + 1, key.size() - 1));
    return result;
}

static JSValue pluginEnabledQuery(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    auto* self = JsCompatRuntime::fromContext(ctx);
    if (!self || !argc || !JS_IsString(argv[0])) return JS_FALSE;
    std::string key;
    if (!readString(ctx, argv[0], key)) return JS_EXCEPTION;
    return JS_NewBool(ctx, !key.empty() && key.size() <= 1024 && key.find('\0') == std::string::npos &&
        self->pluginEnabled(key));
}

static JSValue notifyHost(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    auto* self = JsCompatRuntime::fromContext(ctx);
    if (!self || !argc) return JS_ThrowTypeError(ctx, "Missing notice text");
    std::string text;
    if (!readString(ctx, argv[0], text)) return JS_EXCEPTION;
    if (text.size() > 512) return JS_ThrowRangeError(ctx, "Notice exceeds 512 UTF-8 bytes");
    self->impl()->notice = narrowToWide(text);
    return JS_UNDEFINED;
}

// Only a synchronous click or keyboard activation can request a desktop
// action. Never give the plugin a window handle, clipboard read, or shell API.
static JSValue desktopAction(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv, int open) {
    auto* self = JsCompatRuntime::fromContext(ctx);
    if (!self || !self->impl()->userAction || argc != 1 || !JS_IsString(argv[0])) return JS_FALSE;
    auto* state = self->impl();
    state->userAction = false;
    HWND window = state->overlay;
    DWORD clientPid{};
    GetWindowThreadProcessId(reinterpret_cast<HWND>(GetPropW(window,L"BetterPhoenix.LayerClient")), &clientPid);
    if (!clientPid || clientPid == GetCurrentProcessId() || !IsWindowVisible(window)) return JS_FALSE;
    std::string input;
    if (!readString(ctx,argv[0],input)) return JS_EXCEPTION;
    if (input.empty() || input.size()>8192 || input.find('\0')!=input.npos) return JS_FALSE;
    const auto value = narrowToWide(input);
    if (value.empty()) return JS_FALSE;
    if (open) {
        // The original plugin chooses the URL. Reject credentials, other
        // protocols, incomplete media URIs and unsafe command characters.
        if (input.size()>2048 || input.find_first_of("\"<>\\ \r\n\t")!=input.npos ||
            std::any_of(input.begin(),input.end(),[](unsigned char c){return c<32 || c==127;})) return JS_FALSE;
        if (input.starts_with("https://")) {
            const auto end = input.find_first_of("/?#",8);
            const auto host = input.substr(8,end-8);
            if (host.empty() || host.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.-")!=host.npos)
                return JS_FALSE;
        } else if (!input.starts_with("spotify:") || input.ends_with(":") ||
                   input.find(':',8)==input.npos ||
                   input.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789:-")!=input.npos)
            return JS_FALSE;
        return JS_NewBool(ctx, reinterpret_cast<INT_PTR>(ShellExecuteW(window,L"open",value.c_str(),nullptr,nullptr,SW_SHOWNORMAL))>32);
    }
    const auto bytes = (value.size()+1)*sizeof(wchar_t);
    HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE,bytes);
    if (!memory) return JS_FALSE;
    auto* data = GlobalLock(memory);
    if (!data) { GlobalFree(memory); return JS_FALSE; }
    memcpy(data,value.c_str(),bytes);
    GlobalUnlock(memory);
    bool copied = false;
    if (OpenClipboard(window)) {
        copied = EmptyClipboard() && SetClipboardData(CF_UNICODETEXT,memory);
        CloseClipboard();
    }
    if (!copied) GlobalFree(memory);
    return JS_NewBool(ctx,copied);
}

static JSValue loadReactHost(JSContext* ctx, JSValueConst, int, JSValueConst*) {
    const auto source = vencord::hostCode() + "(false)";
    return JS_Eval(ctx, source.c_str(), source.size(), "<shared-react-host>", JS_EVAL_TYPE_GLOBAL);
}

static JSValue localResource(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    if (argc != 1 || !JS_IsString(argv[0])) return JS_UNDEFINED;
    std::string url;
    if (!readString(ctx, argv[0], url)) return JS_EXCEPTION;
    const auto data = vencord::cachedText(url);
    return data.empty() ? JS_UNDEFINED : JS_NewStringLen(ctx, data.data(), data.size());
}

static bool installPluginApi(JSContext* ctx, JSValue& cleanup, JSValue& pluginTree) {
    static const char tree[] =
#include "addon_dom.inc"
    ;
    JSValue dom = JS_Eval(ctx, tree, sizeof(tree)-1, "<plugin-tree>", JS_EVAL_TYPE_GLOBAL);
    if (JS_IsException(dom)) return false;
    pluginTree = JS_DupValue(ctx, dom);
    static const char source[] = R"JS(
((get, put, keys, toast, dom, loadReact, resource, isEnabled) => {
    const stringify = JSON.stringify, parse = JSON.parse;
    const scoped = (type, name, key) => type + stringify([String(name), String(key)]);
    const local = {
        get length() { return keys().length; },
        key(index) { return keys()[Number(index) >>> 0] ?? null; },
        getItem(key) { return get('L' + String(key)) ?? null; },
        setItem(key, value) { put('L' + String(key), String(value)); },
        removeItem(key) { put('L' + String(key)); },
        clear() { for (const key of keys()) put('L' + key); }
    };
    globalThis.localStorage = window.localStorage = local;
    const data = {
        load(name, key) {
            const encoded = get(scoped('D', name, key));
            return encoded === undefined ? undefined : parse(encoded);
        },
        save(name, key, value) {
            const encoded = stringify(value);
            if (encoded === undefined) throw new TypeError('Settings must be JSON serializable');
            put(scoped('D', name, key), encoded);
        },
        delete(name, key) { put(scoped('D', name, key)); }
    };
    const legacy = {
        get(name, key) { return get(scoped('S', name, key)); },
        set(name, key, value) { put(scoped('S', name, key), String(value)); },
        delete(name, key) { put(scoped('S', name, key)); }
    };
    const element = (cls, label) => {
        const node = document.createElement("div");
        node.className = cls;
        if (label != null) node.textContent = String(label);
        return node;
    };
    const menu = {
        buildItem(item) {
            if (item.type === "separator") return element("bp-menu-separator");
            if (item.type === "group") {
                const group = element("");
                if (item.label) group.appendChild(element("bp-menu-hint", item.label));
                for (const child of item.items || []) if (child) group.appendChild(menu.buildItem(child));
                return group;
            }
            if (!["text","toggle","radio","default",undefined].includes(item.type))
                throw Error("Unsupported menu item: " + item.type);
            const node = element("bp-menu-item");
            node.id = item.id || "";
            node.appendChild(element("", item.label));
            if (item.checked || item.active) {
                const mark = element("", "\u2713");
                mark.style.width = "16px";
                node.appendChild(mark);
            }
            if (item.disabled) node.style.color = "#85858e";
            else node.onclick = event => {
                try { item.action?.(event); }
                finally { if (!item.dontCloseOnAction) menu.close(); }
            };
            return node;
        },
        buildMenu(items) {
            return () => {
                const node = element("bp-menu");
                for (const item of items) if (item) node.appendChild(menu.buildItem(item));
                return node;
            };
        },
        open(event, render, options = {}) {
            event?.preventDefault?.();
            menu.close();
            const node = typeof render === "function" ? render({onClose:menu.close}) : render;
            node.close = () => {
                if (document.popup !== node) return;
                delete document.popup;
                options.onClose?.();
            };
            document.popup = node;
        },
        close() { document.popup?.close(); }
    };
    const ui = { createTooltip: dom.createTooltip, showToast(message) { toast(String(message)); } };
    const plugins = Object.freeze({isEnabled});
)JS"
#include "patcher.inc"
R"JS(
    function Api(name) {
        if (!new.target || typeof name !== 'string' || !name) throw new TypeError('Use new BdApi(pluginName)');
        this.Data = {
            load: key => data.load(name, key),
            save: (key, value) => data.save(name, key, value),
            delete: key => data.delete(name, key)
        };
        this.UI = ui;
        this.Plugins = plugins;
        this.Patcher = patches.scope(name);
        this.ContextMenu = menu;
        this.DOM = dom.scope(name);
    }
    Object.assign(Api, {Plugins: plugins, Patcher: patches.scope(), Data: data, DataStore: legacy, UI: ui, ContextMenu: menu,
        loadData: data.load, saveData: data.save, deleteData: data.delete});
    for (const name of ['Components','Alerts','Modal','webpack','Logger','Notifier']) {
        const descriptor = {get() { throw new Error('unsupported contract: BdApi.' + name + ' is unavailable in native Phoenix'); }};
        Object.defineProperty(Api, name, descriptor);
        Object.defineProperty(Api.prototype, name, descriptor);
    }
    let renderer;
    const react = () => {
        if (!renderer) {
            renderer = loadReact();
            // The bundler's namespace contains read-only getters. Expose
            // the actual worker-local module to Patcher and Webpack lookups.
            const exports = renderer.React.default;
            if (exports && exports.createElement === renderer.React.createElement) {
                if (!("default" in exports))
                    Object.defineProperty(exports, "default", {value: exports, configurable: true});
                renderer.React = exports;
            }
        }
        return renderer;
    };
)JS"
#include "flux.inc"
R"JS(
    const byKeys = (...keys) => obj => obj != null && keys.every(key => key in obj);
    const webpack = {
        Filters: { byKeys },
        getModule(filter) {
            if (filter(flux.dispatcher)) return flux.dispatcher;
            return [react().React, react().ReactDOM].find(m => filter(m));
        },
        getByKeys(...keys) {
            if (typeof keys.at(-1) === "object") keys.pop();
            return webpack.getModule(byKeys(...keys));
        }
    };
    window.fetch = globalThis.fetch = async input => {
        const body = resource(String(input));
        if (body === undefined) throw TypeError("This resource is unavailable offline.");
        return { ok: true, status: 200, text: async () => body };
    };
    for (const target of [Api, Api.prototype]) {
        Object.defineProperties(target, {
            React: {get: () => react().React},
            ReactDOM: {get: () => react().ReactDOM},
            Webpack: {value: webpack}
        });
    }
    Api.DOM = dom.scope();
    globalThis.BdApi = window.BdApi = Api;
    const dispose = () => {
        try { renderer?.dispose(); }
        finally { patches.clear(); flux.clear(); dom.dispose(); }
    };
    dispose.media = flux.media;
    return dispose;
})
)JS";
    JSValue factory = JS_Eval(ctx, source, sizeof(source) - 1, "<plugin-api>", JS_EVAL_TYPE_GLOBAL);
    if (JS_IsException(factory)) { JS_FreeValue(ctx, dom); return false; }
    JSValue args[] = {
        JS_NewCFunction(ctx, storageRead, "get", 1),
        JS_NewCFunction(ctx, storageWrite, "put", 2),
        JS_NewCFunction(ctx, storageKeys, "keys", 0),
        JS_NewCFunction(ctx, notifyHost, "notice", 1),
        dom,
        JS_NewCFunction(ctx, loadReactHost, "loadReact", 0),
        JS_NewCFunction(ctx, localResource, "resource", 1),
        JS_NewCFunction(ctx, pluginEnabledQuery, "isEnabled", 1)
    };
    JSValue result = JS_Call(ctx, factory, JS_UNDEFINED, static_cast<int>(std::size(args)), args);
    for (auto& arg : args) JS_FreeValue(ctx, arg);
    JS_FreeValue(ctx, factory);
    if (JS_IsFunction(ctx,result)) { cleanup = result; return true; }
    JS_FreeValue(ctx, result);
    return false;
}

// Unsupported contracts fail loudly and actionably instead of faking success.
static const char* kUnsupportedNames[] = { "BdApi", "Vencord", "require" };
template <int Idx>
static JSValue unsupportedGetter(JSContext* ctx, JSValueConst, int, JSValueConst*) {
    return JS_ThrowTypeError(ctx,
        "unsupported contract: %s is a BetterDiscord/Vencord host API that is not implemented yet; see docs/COMPAT_COVERAGE.md",
        kUnsupportedNames[Idx]);
}

bool JsCompatRuntime::loadStorage(const std::filesystem::path& workspace, const std::wstring& id) {
    auto* i = impl_;
    if (i->started) return false;
    try {
        i->owner = L"js:" + id;
        i->workspace = workspace;
        i->storage = addon::Store(workspace).load(i->owner);
        i->saved = i->storage;
        i->accepted = i->dirty = false;
        return true;
    } catch (...) {
        error_ = L"Cannot read plugin settings. Check the portable data folder.";
        return false;
    }
}

bool JsCompatRuntime::flushStorage(bool accept) {
    auto* i = impl_;
    if (accept) i->accepted = true;
    if (!i->accepted || !i->dirty || i->workspace.empty()) return true;
    try {
        if (addon::Store(i->workspace).save(i->owner, i->saved, i->storage)) {
            i->saved = i->storage;
            i->dirty = false;
            return true;
        }
    } catch (...) {}
    lastError_ = L"Could not save plugin settings. Check the portable data folder.";
    return false;
}

std::wstring JsCompatRuntime::takeNotice() {
    std::wstring value;
    value.swap(impl_->notice);
    return value;
}

LRESULT CALLBACK tickWindowProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
    if (message == kInputFrame || (message == WM_TIMER && (wparam == kTickTimer || wparam == kInputTimer || wparam == kMotionTimer))) {
        auto* self = reinterpret_cast<JsCompatRuntime*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (self) {
            auto* state = self->impl();
            if (message == kInputFrame && !state->inputPending) return 0;
            if (message == WM_TIMER && wparam == kInputTimer && !state->dragTimer) return 0;
            if (message == WM_TIMER && wparam == kMotionTimer) {
                if (!state->motionTimer) return 0;
                state->panelDirty = true;
            }
            self->tick();
            const auto now = GetTickCount64();
            if (state->dirty && !state->interrupted && now >= state->nextFlush) {
                state->nextFlush = now + 1000;
                self->flushStorage();
            }
        }
        return 0;
    }
    return DefWindowProcW(hwnd, message, wparam, lparam);
}

JsCompatRuntime::JsCompatRuntime(HWND client, const std::filesystem::path& sprite, const std::filesystem::path& source)
    : impl_(new Impl()), error_() {
    impl_->clientWindow = client;
    impl_->spriteFile = sprite;
    impl_->sourceFile = source;
}

JsCompatRuntime::~JsCompatRuntime() { stop(); delete impl_; }

// Only the typed media operations below cross the QuickJS boundary. There
// are no raw device handles, network requests or service credentials in JS.
static JSValue mediaRequest(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    auto* runtime = JsCompatRuntime::fromContext(ctx);
    if (!runtime || argc != 2 || !JS_IsString(argv[0]) || !JS_IsNumber(argv[1])) return JS_FALSE;
    auto* state = runtime->impl();
    if (!state->media || !state->allowMediaControl) return JS_FALSE;
    double value{};
    if (JS_ToFloat64(ctx, &value, argv[1]) < 0 || !(value >= 0 && value <= 9007199254740991.0)) return JS_FALSE;
    const char* key = JS_ToCString(ctx, argv[0]);
    if (!key) return JS_EXCEPTION;
    using music::Action;
    static constexpr std::pair<const char*, Action> commands[] = {
        {"play", Action::play}, {"pause", Action::pause}, {"next", Action::next},
        {"previous", Action::previous}, {"seek", Action::seek}, {"volume", Action::volume},
        {"shuffle", Action::shuffle}, {"repeat", Action::repeat}
    };
    const auto match = std::find_if(std::begin(commands), std::end(commands), [&](auto& item) {
        return std::strcmp(key, item.first) == 0;
    });
    JS_FreeCString(ctx, key);
    if (match == std::end(commands)) return JS_FALSE;
    const auto argument = static_cast<int64_t>(value);
    if (static_cast<double>(argument) != value) return JS_FALSE;
    return JS_NewBool(ctx, state->media->request(state->snapshot, match->second, argument));
}

void JsCompatRuntime::connectMedia(std::shared_ptr<music::Player> player, bool control) {
    auto* i = impl_;
    i->media = std::move(player);
    i->allowMediaControl = control;
    i->snapshot = {};
    auto* ctx = i->context;
    auto api = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, api, "request", JS_NewCFunction(ctx, mediaRequest, "request", 2));
    JS_SetPropertyStr(ctx, api, "onChange", JS_GetPropertyStr(ctx, i->cleanup, "media"));
    JS_SetPropertyStr(ctx, i->global, "BetterPhoenixMedia", api);
}

void JsCompatRuntime::deliverMedia() {
    auto* i = impl_;
    if (!i->media) return;
    auto snapshot = i->media->state();
    if (snapshot.revision == i->snapshot.revision || snapshot.pending) return;
    i->snapshot = std::move(snapshot);
    const auto& s = i->snapshot;
    auto* ctx = i->context;
    JSValue api = JS_GetPropertyStr(ctx, i->global, "BetterPhoenixMedia");
    JSValue fn = JS_GetPropertyStr(ctx, api, "onChange");
    if (JS_IsFunction(ctx, fn)) {
        JSValue event = JS_NewObject(ctx);
        auto string = [&](const char* key, const std::wstring& text) {
            JS_SetPropertyStr(ctx, event, key, JS_NewString(ctx, wideToNarrow(text).c_str()));
        };
        string("title", s.title); string("artist", s.artist); string("album", s.album);
        string("repeat", s.repeat == music::Repeat::track ? L"track" : s.repeat == music::Repeat::list ? L"context" : L"off");
        JS_SetPropertyStr(ctx, event, "active", JS_NewBool(ctx, !s.source.empty()));
        JS_SetPropertyStr(ctx, event, "playing", JS_NewBool(ctx, s.playing));
        JS_SetPropertyStr(ctx, event, "shuffle", JS_NewBool(ctx, s.shuffle));
        JS_SetPropertyStr(ctx, event, "position", JS_NewInt64(ctx, s.elapsed()));
        JS_SetPropertyStr(ctx, event, "duration", JS_NewInt64(ctx, s.duration));
        JS_SetPropertyStr(ctx, event, "volume", JS_NewInt32(ctx, s.volume));
        JS_SetPropertyStr(ctx, event, "cover", JS_NewBool(ctx, !!s.cover));
        JSValue result = JS_Call(ctx, fn, api, 1, &event);
        if (JS_IsException(result)) {
            JSValue exception = JS_GetException(ctx);
            const char* message = JS_ToCString(ctx, exception);
            lastError_ = L"Media event failed: " + narrowToWide(message ? message : "unknown");
            if (message) JS_FreeCString(ctx, message);
            JS_FreeValue(ctx, exception);
        }
        JS_FreeValue(ctx, result);
        JS_FreeValue(ctx, event);
        i->panelDirty = true;
    }
    JS_FreeValue(ctx, fn);
    JS_FreeValue(ctx, api);
}

static JSValue evaluatePackage(JSContext* ctx,JSValue global,const std::filesystem::path& root,
                               const std::filesystem::path& entry) {
    static constexpr char loader[] =
#include "commonjs.inc"
    ;
    panel::Value run(ctx,JS_Eval(ctx,loader,sizeof(loader)-1,"<folder loader>",JS_EVAL_TYPE_GLOBAL));
    if (JS_IsException(run.v)) return JS_EXCEPTION;
    panel::Value files(ctx,JS_NewObjectProto(ctx,JS_NULL));
    if (JS_IsException(files.v)) return JS_EXCEPTION;
    const auto relative=entry.lexically_relative(root);
    bool found=false;
    try {
        for (const auto& file : package::snapshot(root,true)) {
            const auto path=wideToNarrow(file.name.generic_wstring());
            if (file.name==relative) found=true;
            auto value=JS_NewStringLen(ctx,file.bytes.data(),file.bytes.size());
            if (JS_IsException(value) || JS_SetPropertyStr(ctx,files.v,path.c_str(),value)<0) return JS_EXCEPTION;
        }
    } catch (const std::exception& error) {
        return JS_ThrowTypeError(ctx,"%s",error.what());
    }
    if (!found) return JS_ThrowTypeError(ctx,"The plugin entry is missing from the folder.");
    panel::Value name(ctx,JS_NewString(ctx,wideToNarrow(relative.generic_wstring()).c_str()));
    panel::Value main(ctx,JS_GetPropertyStr(ctx,global,"module"));
    if (JS_IsException(name.v) || JS_IsException(main.v)) return JS_EXCEPTION;
    JSValue args[]{name.v,files.v,main.v};
    return JS_Call(ctx,run.v,JS_UNDEFINED,3,args);
}

bool JsCompatRuntime::start() {
    auto* i = impl_;
    if (i->started) return true;
    i->startedAt = std::chrono::steady_clock::now();
    // The sprite sheet is optional: BD/Vencord plugins without an overlay
    // asset still run their logic; they simply render nothing.
    if (!i->spriteFile.empty() && !decodeSheet(i->spriteFile, i->sheet, i->sheetWidth, i->sheetHeight)) {
        error_ = L"Original sprite sheet could not be decoded";
        return false;
    }
    i->runtime = JS_NewRuntime();
    if (!i->runtime) { error_ = L"Could not allocate the JavaScript runtime"; return false; }
    i->interrupted = false;
    JS_SetMemoryLimit(i->runtime, 64u * 1024 * 1024);
    JS_SetInterruptHandler(i->runtime, [](JSContext*, void* data) -> int {
        auto& state = *static_cast<Impl*>(data);
        if (GetTickCount64() >= state.deadline) state.interrupted = true;
        return state.interrupted ? 1 : 0;
    }, i);
    i->budget(1000);
    i->context = JS_NewContext(i->runtime);
    if (!i->runtime || !i->context) { error_ = L"Could not create the JavaScript runtime"; return false; }
    i->global = JS_GetGlobalObject(i->context);
    JS_SetRuntimeOpaque(i->runtime, this);
    registry().byContext[i->context] = this;

    JSValue win = JS_NewObject(i->context);
    JSValue doc = JS_NewObject(i->context);
    JSValue body = bpCreateRealElement(i->context, doc, "BODY");
    JS_SetPropertyStr(i->context, win, "requestAnimationFrame",
        JS_NewCFunction(i->context, bpRequestAnimationFrame, "requestAnimationFrame", 1));
    JS_SetPropertyStr(i->context, win, "cancelAnimationFrame",
        JS_NewCFunction(i->context, bpCancelAnimationFrame, "cancelAnimationFrame", 1));
    JS_SetPropertyStr(i->context, win, "matchMedia",
        JS_NewCFunction(i->context, bpMatchMedia, "matchMedia", 1));
    JS_SetPropertyStr(i->context, i->global, "matchMedia", JS_GetPropertyStr(i->context, win, "matchMedia"));
    JS_SetPropertyStr(i->context, win, "addEventListener",
        JS_NewCFunction(i->context, bpWindowAddEventListener, "addEventListener", 0));
    JS_SetPropertyStr(i->context, win, "removeEventListener",
        JS_NewCFunction(i->context, bpWindowRemoveEventListener, "removeEventListener", 0));
    JSValue abortCtor = JS_NewCFunction2(i->context, bpAbortControllerCtor, "AbortController", 0, JS_CFUNC_constructor, 0);
    JS_SetPropertyStr(i->context, win, "AbortController", abortCtor);
    // Bare `new AbortController()` (as upstream oneko.js writes it) resolves
    // through the global scope, not the window object.
    JS_SetPropertyStr(i->context, i->global, "AbortController", JS_DupValue(i->context, abortCtor));
    JS_SetPropertyStr(i->context, doc, "createElement",
        JS_NewCFunction(i->context, bpCreateElementV2, "createElement", 0));
    JS_SetPropertyStr(i->context, doc, "addEventListener",
        JS_NewCFunction(i->context, bpAddEventListener, "addEventListener", 0));
    JS_SetPropertyStr(i->context, doc, "body", body);
    JSValue head = bpCreateRealElement(i->context, doc, "HEAD");
    JS_SetPropertyStr(i->context, doc, "head", head);
    JSValue currentScript = JS_NewObject(i->context);
    JS_SetPropertyStr(i->context, currentScript, "dataset", JS_NewObject(i->context));
    JS_SetPropertyStr(i->context, doc, "currentScript", currentScript);
    JS_SetPropertyStr(i->context, win, "innerWidth", JS_NewInt32(i->context, 800));
    JS_SetPropertyStr(i->context, win, "innerHeight", JS_NewInt32(i->context, 600));
    JS_SetPropertyStr(i->context, i->global, "window", win);
    JS_SetPropertyStr(i->context, i->global, "document", doc);
    constexpr char lookup[] = R"JS(
        document.getElementById = function(id) {
            const stack = [document.body, document.head];
            for (let n=0; stack.length && n<2048; n++) {
                const node = stack.pop();
                if (node.id === id) return node;
                const children = node.childNodes || [];
                if (children.length > 2048) return null;
                for (let j=children.length-1; j>=0; j--) stack.push(children[j]);
            }
            return null;
        };
    )JS";
    auto lookupResult = JS_Eval(i->context, lookup, sizeof(lookup)-1, "<dom>", JS_EVAL_TYPE_GLOBAL);
    if (JS_IsException(lookupResult)) { error_ = L"Could not create DOM lookup."; stop(); return false; }
    JS_FreeValue(i->context, lookupResult);
    // React resolves containerInfo.ownerDocument.defaultView — point it at global
    // which carries the HTML classes and window properties.
    JS_SetPropertyStr(i->context, doc, "defaultView", JS_DupValue(i->context, i->global));

    JS_SetPropertyStr(i->context, i->global, "requestAnimationFrame",
        JS_NewCFunction(i->context, bpRequestAnimationFrame, "requestAnimationFrame", 1));
    JS_SetPropertyStr(i->context, i->global, "cancelAnimationFrame",
        JS_NewCFunction(i->context, bpCancelAnimationFrame, "cancelAnimationFrame", 1));

    // Shared contract surface for ordinary BD/Vencord packages.
    JSValue console = JS_NewObject(i->context);
    JSValue consoleLevels[] = {
        JS_NewCFunctionMagic(i->context, bpConsoleMethodMagic<0>, "log", 0, JS_CFUNC_generic_magic, 0),
        JS_NewCFunctionMagic(i->context, bpConsoleMethodMagic<1>, "warn", 0, JS_CFUNC_generic_magic, 1),
        JS_NewCFunctionMagic(i->context, bpConsoleMethodMagic<2>, "error", 0, JS_CFUNC_generic_magic, 2),
        JS_NewCFunctionMagic(i->context, bpConsoleMethodMagic<3>, "info", 0, JS_CFUNC_generic_magic, 3),
        JS_NewCFunctionMagic(i->context, bpConsoleMethodMagic<4>, "debug", 0, JS_CFUNC_generic_magic, 4),
    };
    for (size_t n = 0; n < std::size(kConsoleLevels); ++n)
        JS_SetPropertyStr(i->context, console, kConsoleLevels[n], consoleLevels[n]);
    JS_SetPropertyStr(i->context, i->global, "console", console);
    // Peers live exclusively in this context. QuickJS traces both directions
    // and owns the queued delivery closures until the next timer turn.
    constexpr char ports[] = R"JS(
        globalThis.MessageChannel = class MessageChannel {
            constructor() {
                const make = () => ({
                    onmessage: null,
                    closed: false,
                    close() { this.closed = true; this.onmessage = null; }
                });
                const a = this.port1 = make(), b = this.port2 = make();
                const send = (from, to, data) => {
                    if (!from.closed) setTimeout(() => {
                        if (!to.closed && typeof to.onmessage === 'function') to.onmessage({ data });
                    }, 0);
                };
                a.postMessage = data => send(a, b, data);
                b.postMessage = data => send(b, a, data);
            }
        };
    )JS";
    JSValue portsResult = JS_Eval(i->context, ports, sizeof(ports) - 1, "<ports>", JS_EVAL_TYPE_GLOBAL);
    if (JS_IsException(portsResult)) { error_ = L"MessageChannel initialization failed"; stop(); return false; }
    JS_FreeValue(i->context, portsResult);

    JS_SetPropertyStr(i->context, i->global, "setTimeout",
        JS_NewCFunction(i->context, bpSetTimeout, "setTimeout", 0));
    JS_SetPropertyStr(i->context, i->global, "setInterval",
        JS_NewCFunction(i->context, bpSetInterval, "setInterval", 0));
    JS_SetPropertyStr(i->context, i->global, "clearTimeout",
        JS_NewCFunction(i->context, bpClearTimer, "clearTimeout", 0));
    JS_SetPropertyStr(i->context, i->global, "clearInterval",
        JS_NewCFunction(i->context, bpClearTimer, "clearInterval", 0));
    JSValue desktop = JS_NewObject(i->context);
    JS_SetPropertyStr(i->context,desktop,"copy",
        JS_NewCFunctionMagic(i->context,desktopAction,"copy",1,JS_CFUNC_generic_magic,0));
    JS_SetPropertyStr(i->context,desktop,"open",
        JS_NewCFunctionMagic(i->context,desktopAction,"open",1,JS_CFUNC_generic_magic,1));
    JS_SetPropertyStr(i->context,i->global,"BetterPhoenixUI",desktop);
    if (!installPluginApi(i->context, i->cleanup, i->tree)) {
        error_ = L"Unable to initialize the plugin API.";
        stop();
        return false;
    }
    // CommonJS lifecycle surface used by classic BetterDiscord plugins:
    // module.exports = { start(), stop() }. exports is an alias of the
    // initial exports object (module reassignment wins, as in CJS).
    JSValue moduleObj = JS_NewObject(i->context);
    JSValue exportsObj = JS_NewObject(i->context);
    JS_SetPropertyStr(i->context, i->global, "exports", JS_DupValue(i->context, exportsObj));
    JS_SetPropertyStr(i->context, moduleObj, "exports", exportsObj);
    JS_SetPropertyStr(i->context, i->global, "module", moduleObj);
    JSValue unsupportedGetters[] = {
        JS_NewCFunction(i->context, unsupportedGetter<1>, "Vencord", 0),
        JS_NewCFunction(i->context, unsupportedGetter<2>, "require", 0),
    };
    for (size_t n = 0; n < std::size(unsupportedGetters); ++n) {
        const char* names[] = { "Vencord", "require" };
        const JSAtom key = JS_NewAtom(i->context, names[n]);
        JS_DefinePropertyGetSet(i->context, i->global, key, unsupportedGetters[n], JS_UNDEFINED, JS_PROP_CONFIGURABLE);
        JS_FreeAtom(i->context, key);
    }

    JSValue result;
    if (!packageRoot_.empty()) {
        i->budget(500);
        result=evaluatePackage(i->context,i->global,packageRoot_,i->sourceFile);
    } else {
        // Evaluate the ORIGINAL plugin source, unmodified.
        std::ifstream source(i->sourceFile, std::ios::binary | std::ios::ate);
        if (!source) { error_ = L"Original plugin source is missing"; stop(); return false; }
        const auto length = static_cast<std::streamoff>(source.tellg());
        if (length < 0 || length > 8 * 1024 * 1024) { error_ = L"Plugin source exceeds 8 MiB."; stop(); return false; }
        std::string text(static_cast<size_t>(length), 0);
        source.seekg(0);
        if (!source.read(text.data(), length)) { error_ = L"Could not read plugin source."; stop(); return false; }
        if (i->sourceFile.filename().wstring().ends_with(L".vencord.js") && !vencord::attachHost(text)) {
            error_ = L"This plugin needs a different BetterPhoenix host version. Update the app or import the source again.";
            stop();
            return false;
        }

        i->budget(500);
        result = JS_Eval(i->context, text.c_str(), text.size(), "<plugin>", JS_EVAL_TYPE_GLOBAL);
    }
    if (JS_IsException(result)) {
        JSValue exception = JS_GetException(i->context);
        const char* message = JS_ToCString(i->context, exception);
        error_ = L"Original source failed to evaluate: " + narrowToWide(message ? message : "unknown");
        if (message) JS_FreeCString(i->context, message);
        JS_FreeValue(i->context, exception);
        JS_FreeValue(i->context, result);
        stop();
        return false;
    }
    JS_FreeValue(i->context, result);

    // BetterDiscord accepts both a CommonJS lifecycle object and a class.
    JSValue moduleVal = JS_GetPropertyStr(i->context, i->global, "module");
    JSValue exportsVal = JS_GetPropertyStr(i->context, moduleVal, "exports");
    JS_FreeValue(i->context, moduleVal);
    if (JS_IsConstructor(i->context, exportsVal)) {
        JSValue instance = JS_CallConstructor(i->context, exportsVal, 0, nullptr);
        JS_FreeValue(i->context, exportsVal);
        exportsVal = instance;
    }
    if (JS_IsException(exportsVal)) {
        JSValue detail = JS_GetException(i->context);
        const char* message = JS_ToCString(i->context, detail);
        error_ = L"Plugin constructor failed: " + narrowToWide(message ? message : "unknown");
        if (message) JS_FreeCString(i->context, message);
        JS_FreeValue(i->context, detail);
        stop();
        return false;
    }
    if (JS_IsObject(exportsVal)) {
        JSValue start = JS_GetPropertyStr(i->context, exportsVal, "start");
        JSValue stopMethod = JS_GetPropertyStr(i->context, exportsVal, "stop");
        i->hasLifecycle = JS_IsFunction(i->context, start) || JS_IsFunction(i->context, stopMethod);
        if (i->hasLifecycle) i->lifecycle = JS_DupValue(i->context, exportsVal);
        JS_FreeValue(i->context, start);
        JS_FreeValue(i->context, stopMethod);
    }
    JS_FreeValue(i->context, exportsVal);

    static bool classRegistered = false;
    if (!classRegistered) {
        WNDCLASSEXW windowClass{ sizeof(WNDCLASSEXW) };
        windowClass.lpfnWndProc = tickWindowProc;
        windowClass.hInstance = GetModuleHandleW(nullptr);
        windowClass.lpszClassName = L"BetterPhoenixJsCompat";
        classRegistered = RegisterClassExW(&windowClass) != 0;
    }
    i->tickHwnd = CreateWindowExW(0, L"BetterPhoenixJsCompat", L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!i->tickHwnd) { error_ = L"Could not create the tick window"; return false; }
    SetWindowLongPtrW(i->tickHwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
    if (!SetTimer(i->tickHwnd, kTickTimer, 100, nullptr)) {
        error_ = L"Could not start the plugin timer."; stop(); return false;
    }

    if (i->surfaceDir.empty() && !i->sheet.empty() && !i->createLayer(kCell, kCell, L"BetterPhoenix.Sprite")) {
        error_ = L"Could not create the native sprite layer.";
        stop();
        return false;
    }
    i->started = true;
    return true;
}

// --- D3D11 compositor surface (task SCR-D3D11) ---------------------------------
// Rasterizes the plugin DOM tree into a straight-alpha BGRA buffer that the
// injected phoenix-themes.dll composites into the client's own frame. This is
// the same surface the overlay window shows, exported for in-frame compositing.

namespace {

struct CompositorColor { uint8_t r, g, b, a; };

bool parseCssColor(const char* s, CompositorColor& out) {
    if (!s) return false;
    while (*s == ' ' || *s == '\t') ++s;
    if (*s == '#') {
        auto val = [](char ch) -> int {
            if (ch >= '0' && ch <= '9') return ch - '0';
            if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
            if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
            return -1;
        };
        auto hex2 = [&](const char* p, unsigned& o) {
            int hi = val(p[0]), lo = val(p[1]);
            if (hi < 0 || lo < 0) return false;
            o = (unsigned)(hi * 16 + lo);
            return true;
        };
        const char* p = s + 1;
        size_t len = strlen(p);
        unsigned rv = 0, gv = 0, bv = 0, av = 255;
        if (len == 3) {
            if (!hex2(&p[0], rv) || !hex2(&p[1], gv) || !hex2(&p[2], bv)) return false;
            rv *= 17; gv *= 17; bv *= 17;
        } else if (len == 6 || len == 8) {
            if (!hex2(&p[0], rv) || !hex2(&p[2], gv) || !hex2(&p[4], bv)) return false;
            if (len == 8 && !hex2(&p[6], av)) return false;
        } else {
            return false;
        }
        out = { (uint8_t)rv, (uint8_t)gv, (uint8_t)bv, (uint8_t)av };
        return true;
    }
    if (_strnicmp(s, "rgba(", 5) == 0 || _strnicmp(s, "rgb(", 4) == 0) {
        const char* open = strchr(s, '(');
        if (!open) return false;
        unsigned vals[4] = { 0, 0, 0, 255 };
        int n = 0;
        const char* p = open + 1;
        while (*p && n < 4) {
            if (*p >= '0' && *p <= '9') {
                unsigned v = 0;
                while (*p >= '0' && *p <= '9') v = v * 10 + (*p++ - '0');
                vals[n++] = v;
            } else if (*p == ',' || *p == '/' || *p == ' ') ++p;
            else if (*p == ')' || *p == '%') ++p;
            else break;
        }
        if (n < 3) return false;
        out = { (uint8_t)vals[0], (uint8_t)vals[1], (uint8_t)vals[2], (uint8_t)vals[3] };
        return true;
    }
    return false;
}

// Reads one style property as a NUL-terminated C string; frees after use.
bool styleString(JSContext* ctx, JSValueConst style, const char* prop, char* buf, size_t cap) {
    JSValue v = JS_GetPropertyStr(ctx, style, prop);
    if (JS_IsException(v)) return false;
    bool ok = false;
    if (JS_IsString(v)) {
        const char* s = JS_ToCString(ctx, v);
        if (s) { strncpy_s(buf, cap, s, _TRUNCATE); ok = true; JS_FreeCString(ctx, s); }
    }
    JS_FreeValue(ctx, v);
    return ok;
}

std::wstring jsToW(std::string_view sv) {
    int n = MultiByteToWideChar(CP_UTF8, 0, sv.data(), (int)sv.size(), nullptr, 0);
    std::wstring out(n > 0 ? n : 1, L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, sv.data(), (int)sv.size(), out.data(), n);
    return out;
}

} // namespace

// Walks body.childNodes and rasterizes into `out` (BGRA, straight alpha).
// Returns false when the tree is empty or cannot be measured.
bool JsCompatRuntime::paintCompositorSurface(std::vector<uint8_t>& out, int& width, int& height) {
    auto* i = impl_;
    if (!i || !i->context) return false;
    // Sprite plugins (oneko): publish the live 32x32 animation cell at the
    // engine's current position; the compositor places it via meta x/y.
    if (!i->sheet.empty()) {
        const auto style = i->spriteStyle();
        const std::wstring bgText = readStyleString(i->context, style.v, "backgroundPosition");
        int posX = 0, posY = 0;
        if (!bgText.empty() && i->sheetWidth && i->sheetHeight &&
            swscanf_s(bgText.c_str(), L"%dpx %dpx", &posX, &posY) == 2) {
            const std::wstring leftText = readStyleString(i->context, style.v, "left");
            const std::wstring topText = readStyleString(i->context, style.v, "top");
            swscanf_s(leftText.c_str(), L"%dpx", &i->left);
            swscanf_s(topText.c_str(), L"%dpx", &i->top);
            const auto sheetX = ((-static_cast<int64_t>(posX)) % static_cast<int>(i->sheetWidth) + static_cast<int>(i->sheetWidth)) % static_cast<int>(i->sheetWidth);
            const auto sheetY = ((-static_cast<int64_t>(posY)) % static_cast<int>(i->sheetHeight) + static_cast<int>(i->sheetHeight)) % static_cast<int>(i->sheetHeight);
            if (sheetX + kCell > static_cast<int>(i->sheetWidth) || sheetY + kCell > static_cast<int>(i->sheetHeight)) return false;
            out.assign(static_cast<size_t>(kCell) * kCell * 4, 0);
            for (int row = 0; row < kCell; ++row) {
                const uint32_t* src = i->sheet.data() + (sheetY + row) * i->sheetWidth + sheetX;
                memcpy(out.data() + static_cast<size_t>(row) * kCell * 4, src, static_cast<size_t>(kCell) * 4);
            }
            i->surfaceX = i->left;
            i->surfaceY = i->top;
            width = kCell;
            height = kCell;
            return true;
        }
    }
    // Keep sprite and unstyled plugin costs independent of the CSS engine.
    const panel::Value document(i->context, JS_GetPropertyStr(i->context, i->global, "document"));
    if (JS_IsObject(i->panelLayout) || JS_ToBool(i->context, document.get("interactive").v) || document.get("head").get("childNodes").get("length").u32()) {
        i->budget(50);
        if (JS_IsUndefined(i->panelLayout)) {
            i->panelLayout = JS_Eval(i->context, panel::layout, sizeof(panel::layout) - 1,
                "<panel-layout>", JS_EVAL_TYPE_GLOBAL);
        }
        const bool painted = JS_IsObject(i->panelLayout) &&
            panel::paint(i->context, i->panelLayout, i->availableWidth, i->snapshot.cover.get(), out, width, height, i->hitRegions, i->userCss, false, &i->animating, &i->hint);
        if (JS_HasException(i->context)) {
            panel::Value error(i->context, JS_GetException(i->context));
            const char* message = JS_ToCString(i->context, error.v);
            lastError_ = L"Panel layout failed: " + narrowToWide(message ? message : "unknown");
            if (message) JS_FreeCString(i->context, message);
            return false;
        }
        return painted;
    }
    JSValue doc = JS_GetPropertyStr(i->context, i->global, "document");
    if (JS_IsException(doc)) { JS_FreeValue(i->context, doc); return false; }
    JSValue body = JS_GetPropertyStr(i->context, doc, "body");
    if (JS_IsException(body)) { JS_FreeValue(i->context, body); JS_FreeValue(i->context, doc); return false; }
    JSValue kids = JS_GetPropertyStr(i->context, body, "childNodes");
    if (JS_IsException(kids)) { JS_FreeValue(i->context, body); JS_FreeValue(i->context, doc); return false; }
    JSValue lenVal = JS_GetPropertyStr(i->context, kids, "length");
    int32_t count = 0;
    if (!JS_IsException(lenVal) && JS_ToInt32(i->context, &count, lenVal) == 0) { /* ok */ }
    JS_FreeValue(i->context, lenVal);
    if (count <= 0) { JS_FreeValue(i->context, kids); JS_FreeValue(i->context, body); JS_FreeValue(i->context, doc); return false; }

    constexpr int W = 320;

    // First pass: measure total height (rows).
    struct Row { int y, h; bool hasBg; CompositorColor bg; bool hasText; std::wstring text; int fontSize; CompositorColor fg; };
    std::vector<Row> rows;
    struct Walker {
        unsigned remaining = 2048;
        bool overflow = false;
        int walk(JSContext* ctx, JSValueConst node, int y, std::vector<Row>& rows, unsigned depth) {
            if (depth > 48 || !remaining) { overflow = true; return y; }
            --remaining;
            if (JS_VALUE_GET_TAG(node) != JS_TAG_OBJECT) return y;
            JSValue kids = JS_GetPropertyStr(ctx, node, "childNodes");
            JSValue lenVal = JS_GetPropertyStr(ctx, kids, "length");
            uint32_t n = 0;
            if (!JS_IsException(lenVal) && JS_ToUint32(ctx, &n, lenVal) == 0) {
                for (uint32_t k = 0; k < n && !overflow; ++k) {
                    JSValue child = JS_GetPropertyUint32(ctx, kids, k);
                    y = walk(ctx, child, y, rows, depth + 1);
                    JS_FreeValue(ctx, child);
                }
            }
            JS_FreeValue(ctx, lenVal);
            JS_FreeValue(ctx, kids);
            // Element's own box (if it has content) occupies this row band.
            char textBuf[256];
            JSValue style = JS_GetPropertyStr(ctx, node, "style");
            int rowH = 18;
            bool hasBg = false;
            CompositorColor bg{0,0,0,0};
            if (!JS_IsException(style)) {
                char bgStr[64];
                if (styleString(ctx, style, "background", bgStr, sizeof bgStr) ||
                    styleString(ctx, style, "background-color", bgStr, sizeof bgStr)) {
                    if (parseCssColor(bgStr, bg)) hasBg = true;
                }
                char hStr[32];
                if (styleString(ctx, style, "height", hStr, sizeof hStr)) {
                    float f = 0; if (sscanf_s(hStr, "%f", &f) == 1 && f > 4 && f <= 2048) rowH = (int)f;
                }
                JS_FreeValue(ctx, style);
            }
            JSValue tc = JS_GetPropertyStr(ctx, node, "textContent");
            if (JS_IsString(tc)) {
                const char* s = JS_ToCString(ctx, tc);
                if (s) { strncpy_s(textBuf, sizeof textBuf, s, _TRUNCATE); JS_FreeCString(ctx, s); }
                else textBuf[0] = 0;
                if (textBuf[0]) {
                    Row r; r.y = y; r.h = rowH; r.hasBg = hasBg; r.bg = bg;
                    r.hasText = true; r.text = jsToW(textBuf); r.fontSize = 14; r.fg = {235,235,235,255};
                    rows.push_back(r);
                    y += rowH;
                }
            }
            JS_FreeValue(ctx, tc);
            return y;
        }
    };
    Walker walker;
    int H = 0;
    for (int32_t k = 0; k < count && !walker.overflow; ++k) {
        JSValue child = JS_GetPropertyUint32(i->context, kids, k);
        H = walker.walk(i->context, child, H, rows, 0);
        JS_FreeValue(i->context, child);
    }
    JS_FreeValue(i->context, kids);
    JS_FreeValue(i->context, body);
    JS_FreeValue(i->context, doc);
    if (walker.overflow || H > 2048) { lastError_ = L"Plugin layout exceeds the supported size."; return false; }
    if (rows.empty()) return false;

    out.assign((size_t)W * H * 4, 0);
    // Second pass: rasterize into a top-down 32-bit DIB so the compositor
    // surface receives the real pixels (a bare memory DC never reaches `out`).
    HDC screen = GetDC(nullptr);
    HDC mem = CreateCompatibleDC(screen);
    BITMAPINFO dibInfo{};
    dibInfo.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    dibInfo.bmiHeader.biWidth = W;
    dibInfo.bmiHeader.biHeight = -H; // top-down
    dibInfo.bmiHeader.biPlanes = 1;
    dibInfo.bmiHeader.biBitCount = 32;
    void* bits = nullptr;
    HBITMAP bitmap = CreateDIBSection(screen, &dibInfo, DIB_RGB_COLORS, &bits, nullptr, 0);
    HBITMAP old = bitmap ? (HBITMAP)SelectObject(mem, bitmap) : nullptr;
    if (!mem || !bitmap || !bits || !old || old == HGDI_ERROR) {
        if (mem) DeleteDC(mem);
        if (bitmap) DeleteObject(bitmap);
        if (screen) ReleaseDC(nullptr, screen);
        return false;
    }
    std::memset(bits, 0, out.size());
    int y = 0;
    for (const auto& r : rows) {
        if (r.hasBg) {
            RECT rc{0, y, W, y + r.h};
            HBRUSH b = CreateSolidBrush(RGB(r.bg.r, r.bg.g, r.bg.b));
            FillRect(mem, &rc, b);
            DeleteObject(b);
        }
        if (r.hasText && r.fg.a) {
            HFONT font = CreateFontW(-MulDiv(r.fontSize, screen ? GetDeviceCaps(screen, LOGPIXELSY) : 96, 72),
                0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
            HFONT oldFont = (HFONT)SelectObject(mem, font);
            SetBkMode(mem, TRANSPARENT);
            SetTextColor(mem, RGB(r.fg.r, r.fg.g, r.fg.b));
            RECT rc{6, y + (r.h - r.fontSize) / 2, W - 6, y + (r.h - r.fontSize) / 2 + r.fontSize + 4};
            DrawTextW(mem, r.text.c_str(), (int)r.text.size(), &rc, DT_NOPREFIX | DT_SINGLELINE);
            SelectObject(mem, oldFont);
            DeleteObject(font);
        }
        y += r.h;
    }
    if (bitmap && bits) {
        GdiFlush();
        // GDI never writes the alpha channel; make painted pixels opaque so
        // the compositor's alpha blend shows the plugin UI.
        unsigned char* p = (unsigned char*)bits;
        for (const auto& row : rows)
            for (size_t n = static_cast<size_t>(W) * row.h; n > 0; --n, p += 4)
                if (row.hasBg || p[0] || p[1] || p[2]) p[3] = 255;
        out.resize((size_t)W * (size_t)H * 4);
        memcpy(out.data(), bits, out.size());
    }
    if (old) SelectObject(mem, old);
    if (bitmap) DeleteObject(bitmap);
    DeleteDC(mem);
    ReleaseDC(nullptr, screen);
    width = W; height = H;
    return true;
}

// Writes the surface to the data dir (plugin-surface.bgra + plugin-surface.json)
// only when pixels or placement change. seq increments on every new publish.
void JsCompatRuntime::publishCompositorSurface() {
    auto* i = impl_;
    if (!i || i->surfaceDir.empty()) return;
    std::vector<uint8_t> buf;
    int w = 0, h = 0;
    if (!paintCompositorSurface(buf, w, h)) {
        if (!i->lastSurfaceEmpty) {
            i->lastSurfaceEmpty = true;
            i->lastSurfaceBuf.clear();
            std::error_code ec;
            std::filesystem::remove(i->surfaceDir / (i->surfaceName + ".bgra"), ec);
            std::filesystem::remove(i->surfaceDir / (i->surfaceName + ".json"), ec);
        }
        return;
    }
    const bool pixelsChanged = buf != i->lastSurfaceBuf;
    if (!pixelsChanged && !i->lastSurfaceEmpty && i->surfaceX == i->publishedX && i->surfaceY == i->publishedY &&
        w == i->publishedW && h == i->publishedH) return;
    std::error_code ec;
    std::filesystem::create_directories(i->surfaceDir, ec);
    if (ec) return;
    const auto replace = [](const std::filesystem::path& file, const void* data, size_t bytes) {
        const auto temporary = file.wstring() + L".tmp";
        FILE* f = nullptr;
        if (_wfopen_s(&f, temporary.c_str(), L"wb") || !f) return false;
        const bool written = fwrite(data, 1, bytes, f) == bytes;
        const bool closed = fclose(f) == 0;
        if (written && closed && MoveFileExW(temporary.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING)) return true;
        DeleteFileW(temporary.c_str());
        return false;
    };
    if (pixelsChanged && !replace(i->surfaceDir / (i->surfaceName + ".bgra"), buf.data(), buf.size())) return;
    char meta[256];
    const auto next = i->surfaceSeq + 1;
    snprintf(meta, sizeof meta, "{\"w\":%d,\"h\":%d,\"x\":%d,\"y\":%d,\"seq\":%llu}", w, h, i->surfaceX, i->surfaceY, next);
    if (!replace(i->surfaceDir / (i->surfaceName + ".json"), meta, strlen(meta))) {
        // Retry both files even if the old image becomes current again.
        i->lastSurfaceBuf.clear();
        i->lastSurfaceEmpty = false;
        return;
    }
    i->surfaceSeq = next;
    i->publishedX = i->surfaceX; i->publishedY = i->surfaceY;
    i->publishedW = w; i->publishedH = h;
    i->lastSurfaceEmpty = false;
    if (pixelsChanged) i->lastSurfaceBuf = std::move(buf);
}


void JsCompatRuntime::setSurfaceOutputDir(const std::filesystem::path& dir) {
    if (impl_) impl_->surfaceDir = dir;
}

void JsCompatRuntime::setSurfaceName(std::string name) {
    if (impl_ && !name.empty()) impl_->surfaceName = std::move(name);
}

void JsCompatRuntime::tick() {
    auto* i = impl_;
    if (!i) return;
    i->inputPending = false;
    if (i->dragTimer) {
        KillTimer(i->tickHwnd,kInputTimer);
        i->lastDrag = std::chrono::steady_clock::now();
        i->dragTimer = false;
    }
    if (!i->started || !i->context || i->interrupted) return;
    const HWND client = resolver_ ? resolver_() : i->clientWindow;
    // A host resolver is authoritative. Never fall back to an old HWND or
    // sample global pointer coordinates while a client is unavailable.
    if (nativePanel_ || (resolver_ && !i->surfaceDir.empty()) || i->overlay) {
        DWORD cloaked = 0;
        if (!client || !IsWindow(client) || !IsWindowVisible(client) || IsIconic(client) ||
            (SUCCEEDED(DwmGetWindowAttribute(client, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked)) {
            i->hideLayer();
            return;
        }
    }
    i->budget(50);
    i->processKeys();
    i->processPointer();
    deliverMedia();
    // Drain microtasks (React 19 uses queueMicrotask for scheduling)
    for (int iter = 0; iter < 1000; ++iter) {
        JSContext* drainCtx = i->context;
        int ran = JS_ExecutePendingJob(i->runtime, &drainCtx);
        if (ran <= 0) break;
        i->panelDirty = true;
    }
    i->ticks += 1;

    RECT bounds{};
    int width = 800, height = 600;
    POINT origin{ 0, 0 };
    if (client && IsWindow(client)) {
        GetClientRect(client, &bounds);
        width = bounds.right - bounds.left;
        height = bounds.bottom - bounds.top;
        origin.x = bounds.left; origin.y = bounds.top;
        ClientToScreen(client, &origin);
    }

    // Keep window.innerWidth/innerHeight current for clamping and wall scratch.
    {
        JSValue win = JS_GetPropertyStr(i->context, i->global, "window");
        JS_SetPropertyStr(i->context, win, "innerWidth", JS_NewInt32(i->context, width));
        JS_SetPropertyStr(i->context, win, "innerHeight", JS_NewInt32(i->context, height));
        JS_FreeValue(i->context, win);
    }

    // BD fires document mousemove only while the cursor is inside the
    // viewport, with viewport-relative coordinates. Sampling the global
    // cursor every tick made the plugin chase the pointer off-window, so
    // the clipped cat blinked out and jumped. Dispatch only inside bounds.
    if (!JS_IsUndefined(i->mouseCallback)) {
        POINT cursor{};
        GetCursorPos(&cursor);
        POINT local = cursor;
        bool insideViewport = true;
        if (client && IsWindow(client)) {
            ScreenToClient(client, &local);
            insideViewport = local.x >= 0 && local.y >= 0 && local.x < width && local.y < height;
        }
        if (insideViewport && (!i->overlay || GetAncestor(WindowFromPoint(cursor), GA_ROOT) == client)) {
            i->panelDirty = true;
            JSValue event = JS_NewObject(i->context);
            JS_SetPropertyStr(i->context, event, "clientX", JS_NewInt32(i->context, local.x));
            JS_SetPropertyStr(i->context, event, "clientY", JS_NewInt32(i->context, local.y));
            JSValue argv[1] = { event };
            JSValue returned = JS_Call(i->context, i->mouseCallback, i->mouseCallback, 1, argv);
            if (JS_IsException(returned)) {
                JSValue exception = JS_GetException(i->context);
                const char* message = JS_ToCString(i->context, exception);
                lastError_ = L"mousemove callback threw: " + narrowToWide(message ? message : "unknown");
                if (message) JS_FreeCString(i->context, message);
                JS_FreeValue(i->context, exception);
            }
            JS_FreeValue(i->context, returned);
            JS_FreeValue(i->context, event);
        }
    }
    // A frame request runs once. New requests wait a tick. Cancellation
    // before a callback's turn must still take effect.
    std::vector<uint32_t> frameIds;
    for (const auto& frame : i->frames) frameIds.push_back(frame.id);
    const auto elapsed = std::chrono::steady_clock::now() - i->startedAt;
    const auto frameTime = std::chrono::duration<double, std::milli>(elapsed).count();
    for (const auto id : frameIds) {
        const auto at = std::find_if(i->frames.begin(), i->frames.end(), [id](const auto& f) { return id == f.id; });
        if (at == i->frames.end()) continue;
        JSValue callback = at->callback;
        i->panelDirty = true;
        i->frames.erase(at);
        JSValue argv[1] = { JS_NewFloat64(i->context, frameTime) };
        JSValue returned = JS_Call(i->context, callback, i->global, 1, argv);
        JS_FreeValue(i->context, callback);
        if (JS_IsException(returned)) {
            JSValue exception = JS_GetException(i->context);
            const char* message = JS_ToCString(i->context, exception);
            lastError_ = L"animation-frame callback threw: " + narrowToWide(message ? message : "unknown");
            if (message) JS_FreeCString(i->context, message);
            JS_FreeValue(i->context, exception);
        }
        JS_FreeValue(i->context, returned);
        JS_FreeValue(i->context, argv[0]);
    }

    // Snapshot IDs only. A callback may erase itself, cancel a later callback
    // or grow the vector. Newly scheduled work belongs to the next tick.
    const auto timerNow = std::chrono::steady_clock::now();
    std::vector<unsigned long long> due;
    for (const auto& timer : i->timers)
        if (timer.due <= timerNow) due.push_back(timer.id);
    for (const auto id : due) {
        const auto it = std::find_if(i->timers.begin(), i->timers.end(),
            [id](const auto& timer) { return timer.id == id; });
        if (it == i->timers.end()) continue;
        i->panelDirty = true;
        JSValue callback = JS_DupValue(i->context, it->callback);
        if (it->interval.count()) {
            // Skip missed periods after suspension without drifting or replaying a backlog.
            it->due += it->interval * (1 + (timerNow - it->due) / it->interval);
        } else {
            JS_FreeValue(i->context, it->callback);
            i->timers.erase(it);
        }
        JSValue returned = JS_Call(i->context, callback, i->global, 0, nullptr);
        JS_FreeValue(i->context, callback);
        if (JS_IsException(returned)) {
            JSValue exception = JS_GetException(i->context);
            const char* message = JS_ToCString(i->context, exception);
            lastError_ = L"timer callback threw: " + narrowToWide(message ? message : "unknown");
            if (message) JS_FreeCString(i->context, message);
            JS_FreeValue(i->context, exception);
        }
        JS_FreeValue(i->context, returned);
    }
    if (nativePanel_) {
        RECT account{};
        DWORD clientPid{};
        GetWindowThreadProcessId(client, &clientPid);
        bool needsAccount = false;
        if (clientPid != GetCurrentProcessId()) {
            const panel::Value doc(i->context, JS_GetPropertyStr(i->context, i->global, "document"));
            auto root = doc.get("body").get("childNodes").at(0);
            needsAccount = JS_IsObject(root.v) && root.get("slot").text() == "accountPanel" &&
                root.get("childNodes").get("length").u32() != 0;
        }
        if (needsAccount) {
            if (!i->anchor || !i->anchor->owns(client, clientPid))
                i->anchor = std::make_unique<panel::AccountAnchor>(client, clientPid);
            if (!i->anchor->read(bounds, account)) {
                i->hideLayer();
                i->panelDirty = true;
                return;
            }
        } else i->anchor.reset();
        if (i->popup.active()) {
            i->budget(50);
            if (i->popup.tick(i->context, i->global, i->overlay, client, i->snapshot.cover.get(),
                              i->userCss, i->panelDirty, i->userAction)) i->panelDirty = true;
            if (!i->popup.active() && i->keyboard && clientPid!=GetCurrentProcessId() && GetFocus()!=i->overlay)
                i->endFocus();
        }
        const int available = needsAccount ? account.right - account.left : 320;
        if (i->availableWidth != available) {
            i->availableWidth = available;
            i->panelDirty = true;
        }
        // Without executed JS or a resize the previous bitmap is still current.
        // Movement and visibility changes only reposition the native window.
        bool changed = false;
        if (i->panelDirty || i->viewportWidth != width || i->viewportHeight != height) {
            i->panelDirty = false;
            i->viewportWidth = width;
            i->viewportHeight = height;
            std::vector<uint8_t> next;
            int w = 0, h = 0;
            if (!paintCompositorSurface(next, w, h) || w <= 0 || h <= 0 || w > width || h > height ||
                next.size() != static_cast<size_t>(w) * h * 4) {
                i->setMotionTimer(false);
                i->clearLayer();
                i->lastSurfaceBuf.clear();
                return;
            }
            const bool interactive = !i->hitRegions.empty();
            if (!i->overlay || i->acceptsInput != interactive) {
                i->clearLayer();
                if (!i->createLayer(w, h, L"BetterPhoenix.Panel", interactive)) {
                    lastError_ = L"Could not create the plugin panel.";
                    i->panelDirty = true;
                    return;
                }
                changed = true;
            } else if (i->layerWidth != w || i->layerHeight != h) {
                // A hover rule may resize the panel. Keep mouse tracking and
                // the HWND alive so resizing cannot trigger a spurious leave.
                i->releaseBitmap();
                if (!i->allocateBitmap(w, h)) {
                    i->clearLayer();
                    i->panelDirty = true;
                    return;
                }
                changed = true;
            }
            i->setMotionTimer(i->animating);
            if (i->controls) i->controls->update(i->hitRegions);
            if (changed || next != i->lastSurfaceBuf) {
                // The layered window expects premultiplied BGRA.
                std::memcpy(i->pixels, next.data(), next.size());
                i->lastSurfaceBuf.swap(next);
                changed = true;
            }
        }
        if (i->overlay) {
            if (needsAccount && account.top < i->layerHeight) { i->hideLayer(); return; }
            const POINT target = needsAccount ?
                POINT{origin.x + account.left, origin.y + account.top - i->layerHeight} :
                POINT{origin.x + std::min(i->surfaceX, width - i->layerWidth),
                      origin.y + std::min(i->surfaceY, height - i->layerHeight)};
            if (!i->presentLayer(client, target, changed)) {
                i->lastSurfaceBuf.clear();
                i->panelDirty = true;
            } else if (i->popup.active() || i->pressed>=0) i->tooltip.close();
            else i->tooltip.update(i->overlay,target,i->hint);
        }
        return;
    }
    publishCompositorSurface();

    // Render whatever style the original engine last set.
    if (!i->overlay || i->sheet.empty()) return;
    const auto style = i->spriteStyle();
    if (!JS_IsObject(style.v)) { i->hideLayer(); return; }
    const std::wstring leftText = readStyleString(i->context, style.v, "left");
    const std::wstring topText = readStyleString(i->context, style.v, "top");
    const std::wstring bgText = readStyleString(i->context, style.v, "backgroundPosition");
    if (bgText.empty()) return;
    int posX = 0, posY = 0;
    if (swscanf_s(bgText.c_str(), L"%dpx %dpx", &posX, &posY) != 2) return;
    // Cell origin in sheet pixels (background-position is negative offsets).
    const auto sheetX = ((-static_cast<int64_t>(posX)) % static_cast<int>(i->sheetWidth) + static_cast<int>(i->sheetWidth)) % static_cast<int>(i->sheetWidth);
    const auto sheetY = ((-static_cast<int64_t>(posY)) % static_cast<int>(i->sheetHeight) + static_cast<int>(i->sheetHeight)) % static_cast<int>(i->sheetHeight);
    swscanf_s(leftText.c_str(), L"%dpx", &i->left);
    swscanf_s(topText.c_str(), L"%dpx", &i->top);

    if (sheetX + kCell > static_cast<int>(i->sheetWidth) || sheetY + kCell > static_cast<int>(i->sheetHeight)) return;
    i->presentSprite(client, origin, width, height, static_cast<int>(sheetX), static_cast<int>(sheetY));
}

std::string JsCompatRuntime::debugRun(const char* script) {
    auto* impl = impl_;
    if (!impl || !impl->context) { fprintf(stderr, "debugRun: no context\n"); return ""; }
    impl->panelDirty = true;
    impl->budget(500);
    JSValue val = JS_Eval(impl->context, script, std::strlen(script), "<debug>", JS_EVAL_TYPE_GLOBAL);
    std::string result;
    if (JS_IsException(val)) {
        JSValue exc = JS_GetException(impl->context);
        const char* msg = JS_ToCString(impl->context, exc);
        result = msg ? msg : "unknown error";
        if (msg) JS_FreeCString(impl->context, msg);
        JS_FreeValue(impl->context, exc);
    } else {
        const char* str = JS_ToCString(impl->context, val);
        result = str ? str : "";
        if (str) JS_FreeCString(impl->context, str);
    }
    JS_FreeValue(impl->context, val);
    return result;
}

bool JsCompatRuntime::remount() {
    // Re-eval the bundle in the same context (used by the gate after start).
    if (!impl_ || !impl_->context) return false;
    const char* bootScript = impl_->bootScript;
    if (!bootScript) return false;
    impl_->budget(500);
    JSValue val = JS_Eval(impl_->context, bootScript, std::strlen(bootScript), "<remount>", JS_EVAL_TYPE_GLOBAL);
    if (JS_IsException(val)) { JS_FreeValue(impl_->context, val); return false; }
    JS_FreeValue(impl_->context, val);
    return true;
}

bool JsCompatRuntime::hasSettings() {
    auto* i = impl_;
    if (!i || !i->context || !i->hasLifecycle || i->interrupted) return false;
    i->budget(50);
    panel::Value fn(i->context, JS_GetPropertyStr(i->context, i->lifecycle, "editSettings"));
    if (JS_IsException(fn.v)) {
        panel::Value error(i->context, JS_GetException(i->context));
        return false;
    }
    return JS_IsFunction(i->context, fn.v);
}

std::string JsCompatRuntime::editSettings(const std::string& request) {
    if (!hasSettings()) return {};
    auto* i = impl_;
    auto* ctx = i->context;
    i->budget(150);
    panel::Value fn(ctx, JS_GetPropertyStr(ctx, i->lifecycle, "editSettings"));
    panel::Value arg(ctx, JS_NewStringLen(ctx, request.data(), request.size()));
    if (JS_IsException(fn.v) || JS_IsException(arg.v)) {
        panel::Value error(ctx, JS_GetException(ctx));
        return {};
    }
    panel::Value result(ctx, JS_Call(ctx, fn.v, i->lifecycle, 1, &arg.v));
    if (JS_IsException(result.v)) {
        panel::Value error(ctx, JS_GetException(ctx));
        return {};
    }
    if (!request.empty()) i->panelDirty = true;
    std::string out;
    if (!JS_IsString(result.v) || !readString(ctx, result.v, out) || !flushStorage()) return {};
    return out;
}

bool JsCompatRuntime::hasLifecycle() const { return impl_ && impl_->hasLifecycle; }

bool JsCompatRuntime::invokeLifecycle(const char* which) {
    auto* i = impl_;
    if (!i || !i->hasLifecycle || !i->context || i->interrupted) return false;
    i->budget(250);
    i->panelDirty = true;
    JSValue fn = JS_GetPropertyStr(i->context, i->lifecycle, which);
    if (!JS_IsFunction(i->context, fn)) { JS_FreeValue(i->context, fn); return false; }
    JSValue returned = JS_Call(i->context, fn, i->lifecycle, 0, nullptr);
    JS_FreeValue(i->context, fn);
    const bool failed = JS_IsException(returned);
    const bool stopping = !strcmp(which, "stop");
    if ((stopping || failed) && !i->interrupted && JS_IsFunction(i->context, i->cleanup)) {
        // A throwing stop must not retain subscriptions or hide its own error.
        JSValue original = failed ? JS_GetException(i->context) : JS_UNDEFINED;
        JS_FreeValue(i->context, returned);
        returned = JS_Call(i->context, i->cleanup, JS_UNDEFINED, 0, nullptr);
        if (failed) {
            if (JS_IsException(returned)) JS_FreeValue(i->context, JS_GetException(i->context));
            JS_FreeValue(i->context, returned);
            returned = JS_Throw(i->context, original);
        }
    }
    if (JS_IsException(returned)) {
        JSValue exception = JS_GetException(i->context);
        const char* message = JS_ToCString(i->context, exception);
        lastError_ = std::wstring(L"lifecycle ") + narrowToWide(which) + L" threw: " + narrowToWide(message ? message : "unknown");
        if (message) JS_FreeCString(i->context, message);
        JS_FreeValue(i->context, exception);
        JS_FreeValue(i->context, returned);
        return false;
    }
    JS_FreeValue(i->context, returned);
    return true;
}



void JsCompatRuntime::stop() {
    auto* i = impl_;
    i->media.reset();
    i->snapshot = {};
    if (!i->surfaceDir.empty() && !i->lastSurfaceEmpty) {
        std::error_code ec;
        for (const auto* suffix : { ".json", ".bgra", ".json.tmp", ".bgra.tmp" })
            std::filesystem::remove(i->surfaceDir / (i->surfaceName + suffix), ec);
        i->lastSurfaceEmpty = true;
        i->lastSurfaceBuf.clear();
    }
    if (i->tickHwnd) {
        i->setMotionTimer(false);
        KillTimer(i->tickHwnd,kTickTimer);
        KillTimer(i->tickHwnd,kInputTimer);
        i->inputPending = i->dragTimer = false;
        DestroyWindow(i->tickHwnd);
        i->tickHwnd = nullptr;
    }
    i->clearLayer();
    i->panelDirty = true;
    i->lastSurfaceBuf.clear();
    if (i->context) {
        {
            i->budget(100);
            if (!i->interrupted && JS_IsFunction(i->context,i->cleanup)) {
                panel::Value disposed(i->context,JS_Call(i->context,i->cleanup,JS_UNDEFINED,0,nullptr));
                if (JS_IsException(disposed.v)) {
                    panel::Value error(i->context,JS_GetException(i->context));
                    lastError_ = L"Plugin UI cleanup failed.";
                }
            }
            std::vector<JSValue> onUnload;
            for (const auto& listener : i->windowListeners)
                if (!i->interrupted && listener.first == "beforeunload") onUnload.push_back(JS_DupValue(i->context, listener.second));
            for (auto callback : onUnload) {
                JSValue ret = JS_Call(i->context, callback, JS_UNDEFINED, 0, nullptr);
                JS_FreeValue(i->context, ret);
                JS_FreeValue(i->context, callback);
            }
        }
        for (size_t li = 0; li < i->windowListeners.size(); ++li) JS_FreeValue(i->context, i->windowListeners[li].second);
        i->windowListeners.clear();
        for (size_t ti = 0; ti < i->timers.size(); ++ti) JS_FreeValue(i->context, i->timers[ti].callback);
        i->timers.clear();
        for (const auto& frame : i->frames) JS_FreeValue(i->context, frame.callback);
        i->frames.clear();
        JS_FreeValue(i->context, i->mouseCallback);
        JS_FreeValue(i->context, i->tree);
        JS_FreeValue(i->context, i->cleanup);
        i->cleanup = JS_UNDEFINED;
        JS_FreeValue(i->context, i->lifecycle);
        i->anchor.reset();
        i->hitRegions.clear();
        JS_FreeValue(i->context, i->userCss);
        i->userCss=JS_UNDEFINED;
        JS_FreeValue(i->context, i->panelLayout);
        i->panelLayout = JS_UNDEFINED;
        JS_FreeValue(i->context, i->global);
        i->mouseCallback = JS_UNDEFINED;
        i->tree = JS_UNDEFINED;
        i->lifecycle = JS_UNDEFINED;
        i->global = JS_UNDEFINED;
        if (!i->interrupted) flushStorage();
        i->accepted = false;
        i->hasLifecycle = false;
        JS_FreeContext(i->context);
    }
    if (i->runtime) JS_FreeRuntime(i->runtime);
    if (i->context) registry().byContext.erase(i->context);
    i->context = nullptr;
    i->runtime = nullptr;
    i->started = false;
}

} // namespace bp::compat