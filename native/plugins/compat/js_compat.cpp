// SPDX-License-Identifier: Apache-2.0
#include "js_compat.hpp"
#include "../../../vendor/quickjs-ng/quickjs.h"
#include <cstring>
#include <fstream>
#include <iterator>
#include <vector>
#include <wincodec.h>

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "windowscodecs.lib")

namespace bp::compat {

namespace {

// The shared adapter currently hosts one JS runtime per process (one
// compatibility layer instance); callbacks resolve through this slot.
JsCompatRuntime* g_active = nullptr;

constexpr UINT_PTR kTickTimer = 101;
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
    IWICImagingFactory* factory = nullptr;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)))) return false;
    IWICBitmapDecoder* decoder = nullptr;
    bool ok = SUCCEEDED(factory->CreateDecoderFromFilename(file.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnLoad, &decoder)) && decoder;
    if (ok) {
        IWICBitmapFrameDecode* frame = nullptr;
        ok = SUCCEEDED(decoder->GetFrame(0, &frame)) && frame;
        if (ok) {
            frame->GetSize(&width, &height);
            pixels.assign(width * height, 0);
            WICRect rect{ 0, 0, static_cast<INT>(width), static_cast<INT>(height) };
            ok = SUCCEEDED(frame->CopyPixels(&rect, width * 4, width * height * 4, reinterpret_cast<BYTE*>(pixels.data())));
            frame->Release();
        }
        decoder->Release();
    }
    factory->Release();
    return ok;
}

std::wstring readStyleString(JSContext* ctx, JSValue style, const char* key) {
    if (JS_IsUndefined(style)) return {};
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
    JSContext* context = nullptr;
    JSValue global{};
    JSValue rafCallback{};
    JSValue mouseCallback{};
    JSValue element{};
    JSValue style{};
    bool connected = false;
    std::vector<uint32_t> sheet;
    uint32_t sheetWidth = 0, sheetHeight = 0;
    HWND overlay = nullptr;
    HWND tickHwnd = nullptr;
    unsigned long long tick = 0;
    int left = 0, top = 0, cellX = 0, cellY = 0;
    bool visible = false;
    bool started = false;
};

static JSValue bpRequestAnimationFrame(JSContext* ctx, JSValueConst, int, JSValueConst* argv) {
    auto* self = g_active;
    JS_DupValue(ctx, (JSValue)argv[0]);
    JS_FreeValue(ctx, self->impl()->rafCallback);
    self->impl()->rafCallback = argv[0];
    return JS_UNDEFINED;
}

static JSValue bpMatchMedia(JSContext* ctx, JSValueConst, int, JSValueConst*) {
    JSValue result = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, result, "matches", JS_NewBool(ctx, false));
    return result;
}

static JSValue bpCreateElement(JSContext* ctx, JSValueConst, int, JSValueConst*) {
    auto* self = g_active;
    JSValue element = JS_NewObject(ctx);
    JSValue style = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, element, "style", style);
    JS_SetPropertyStr(ctx, element, "isConnected", JS_NewBool(ctx, true));
    JS_SetPropertyStr(ctx, element, "tagName", JS_NewString(ctx, "DIV"));
    self->impl()->element = element;
    self->impl()->style = style;
    self->impl()->connected = true;
    return element;
}

static JSValue bpAddEventListener(JSContext* ctx, JSValueConst, int, JSValueConst* argv) {
    auto* self = g_active;
    const char* name = JS_ToCString(ctx, argv[0]);
    if (name && strcmp(name, "mousemove") == 0) {
        JS_DupValue(ctx, (JSValue)argv[1]);
        JS_FreeValue(ctx, self->impl()->mouseCallback);
        self->impl()->mouseCallback = argv[1];
    }
    if (name) JS_FreeCString(ctx, name);
    return JS_UNDEFINED;
}

static JSValue bpAppendChild(JSContext*, JSValueConst, int, JSValueConst*) { return JS_UNDEFINED; }

LRESULT CALLBACK tickWindowProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
    if (message == WM_TIMER && wparam == kTickTimer) {
        auto* self = reinterpret_cast<JsCompatRuntime*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (self) self->tick();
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

bool JsCompatRuntime::start() {
    auto* i = impl_;
    if (i->started) return true;
    if (!decodeSheet(i->spriteFile, i->sheet, i->sheetWidth, i->sheetHeight)) {
        error_ = L"Original sprite sheet could not be decoded";
        return false;
    }
    i->runtime = JS_NewRuntime();
    i->context = JS_NewContext(i->runtime);
    if (!i->runtime || !i->context) { error_ = L"Could not create the JavaScript runtime"; return false; }
    i->global = JS_GetGlobalObject(i->context);
    JS_SetRuntimeOpaque(i->runtime, this);
    g_active = this;

    JSValue win = JS_NewObject(i->context);
    JSValue doc = JS_NewObject(i->context);
    JSValue body = JS_NewObject(i->context);
    JS_SetPropertyStr(i->context, win, "requestAnimationFrame",
        JS_NewCFunction(i->context, bpRequestAnimationFrame, "requestAnimationFrame", 0));
    JS_SetPropertyStr(i->context, win, "matchMedia",
        JS_NewCFunction(i->context, bpMatchMedia, "matchMedia", 0));
    JS_SetPropertyStr(i->context, doc, "createElement",
        JS_NewCFunction(i->context, bpCreateElement, "createElement", 0));
    JS_SetPropertyStr(i->context, doc, "addEventListener",
        JS_NewCFunction(i->context, bpAddEventListener, "addEventListener", 0));
    JS_SetPropertyStr(i->context, body, "appendChild",
        JS_NewCFunction(i->context, bpAppendChild, "appendChild", 0));
    JS_SetPropertyStr(i->context, doc, "body", body);
    JS_SetPropertyStr(i->context, doc, "currentScript", JS_UNDEFINED);
    JS_SetPropertyStr(i->context, win, "innerWidth", JS_NewInt32(i->context, 800));
    JS_SetPropertyStr(i->context, win, "innerHeight", JS_NewInt32(i->context, 600));
    JS_SetPropertyStr(i->context, i->global, "window", win);
    JS_SetPropertyStr(i->context, i->global, "document", doc);

    // Evaluate the ORIGINAL plugin source, unmodified.
    std::ifstream source(i->sourceFile);
    if (!source) { error_ = L"Original plugin source is missing"; return false; }
    const std::string text((std::istreambuf_iterator<char>(source)), std::istreambuf_iterator<char>());
    JSValue result = JS_Eval(i->context, text.c_str(), text.size(), "oneko-original.js", JS_EVAL_TYPE_GLOBAL);
    if (JS_IsException(result)) {
        JSValue exception = JS_GetException(i->context);
        const char* message = JS_ToCString(i->context, exception);
        error_ = L"Original source failed to evaluate: " + narrowToWide(message ? message : "unknown");
        if (message) JS_FreeCString(i->context, message);
        JS_FreeValue(i->context, exception);
        JS_FreeValue(i->context, result);
        return false;
    }
    JS_FreeValue(i->context, result);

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
    SetTimer(i->tickHwnd, kTickTimer, 100, nullptr);

    i->overlay = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"Static", L"", WS_POPUP,
        0, 0, kCell, kCell, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    i->started = true;
    return true;
}

void JsCompatRuntime::tick() {
    auto* i = impl_;
    if (!i->started || !i->context) return;
    i->tick += 1;

    HWND client = i->clientWindow;
    if (resolver_) {
        const HWND resolved = resolver_();
        if (resolved) client = resolved;
    }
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

    // Sampled cursor, mapped into the client coordinate space.
    if (!JS_IsUndefined(i->mouseCallback)) {
        POINT cursor{};
        GetCursorPos(&cursor);
        POINT local = cursor;
        if (client && IsWindow(client)) ScreenToClient(client, &local);
        JSValue event = JS_NewObject(i->context);
        JS_SetPropertyStr(i->context, event, "clientX", JS_NewInt32(i->context, local.x));
        JS_SetPropertyStr(i->context, event, "clientY", JS_NewInt32(i->context, local.y));
        JSValue argv[1] = { event };
        JS_Call(i->context, i->mouseCallback, i->mouseCallback, 1, argv);
        JS_FreeValue(i->context, event);
    }
    if (!JS_IsUndefined(i->rafCallback)) {
        JSValue argv[1] = { JS_NewInt64(i->context, static_cast<int64_t>(i->tick * 100)) };
        JS_Call(i->context, i->rafCallback, i->rafCallback, 1, argv);
        JS_FreeValue(i->context, argv[0]);
    }

    // Render whatever style the original engine last set.
    if (!i->connected) return;
    const std::wstring leftText = readStyleString(i->context, i->style, "left");
    const std::wstring topText = readStyleString(i->context, i->style, "top");
    const std::wstring bgText = readStyleString(i->context, i->style, "backgroundPosition");
    if (bgText.empty()) return;
    int posX = 0, posY = 0;
    if (swscanf_s(bgText.c_str(), L"%dpx %dpx", &posX, &posY) != 2) return;
    // Cell origin in sheet pixels (background-position is negative offsets).
    const int sheetX = ((-posX) % static_cast<int>(i->sheetWidth) + static_cast<int>(i->sheetWidth)) % static_cast<int>(i->sheetWidth);
    const int sheetY = ((-posY) % static_cast<int>(i->sheetHeight) + static_cast<int>(i->sheetHeight)) % static_cast<int>(i->sheetHeight);
    swscanf_s(leftText.c_str(), L"%dpx", &i->left);
    swscanf_s(topText.c_str(), L"%dpx", &i->top);

    // Copy the 32x32 cell into a top-down 32-bit DIB and present it.
    BITMAPINFOHEADER header{};
    header.biSize = sizeof(header);
    header.biWidth = kCell;
    header.biHeight = -kCell; // top-down
    header.biPlanes = 1;
    header.biBitCount = 32;
    BITMAPINFO info;
    ZeroMemory(&info, sizeof(info));
    info.bmiHeader = header;
    std::vector<uint32_t> cell(kCell * kCell, 0);
    for (int row = 0; row < kCell; ++row) {
        const uint32_t* src = i->sheet.data() + (sheetY + row) * i->sheetWidth + sheetX;
        for (int column = 0; column < kCell; ++column) cell[row * kCell + column] = src[column];
    }
    void* bits = nullptr;
    HDC screen = GetDC(nullptr);
    HDC memory = CreateCompatibleDC(screen);
    HBITMAP bitmap = CreateDIBSection(screen, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (bitmap && bits) {
        std::memcpy(bits, cell.data(), cell.size() * sizeof(uint32_t));
        HBITMAP old = static_cast<HBITMAP>(SelectObject(memory, bitmap));
        POINT source{ 0, 0 };
        POINT target{ origin.x + i->left, origin.y + i->top };
        SIZE size{ kCell, kCell };
        BLENDFUNCTION blend{ AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
        UpdateLayeredWindow(i->overlay, screen, &target, &size, memory, &source, 0, &blend, ULW_ALPHA);
        SelectObject(memory, old);
    }
    DeleteObject(bitmap);
    DeleteDC(memory);
    ReleaseDC(nullptr, screen);
}

void JsCompatRuntime::stop() {
    auto* i = impl_;
    if (i->tickHwnd) { KillTimer(i->tickHwnd, kTickTimer); DestroyWindow(i->tickHwnd); i->tickHwnd = nullptr; }
    if (i->overlay) { DestroyWindow(i->overlay); i->overlay = nullptr; }
    if (i->context) {
        JS_FreeValue(i->context, i->rafCallback);
        JS_FreeValue(i->context, i->mouseCallback);
        JS_FreeValue(i->context, i->global);
        JS_FreeContext(i->context);
    }
    if (i->runtime) JS_FreeRuntime(i->runtime);
    if (g_active == this) g_active = nullptr;
    i->context = nullptr;
    i->runtime = nullptr;
    i->started = false;
}

} // namespace bp::compat