#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d11.h>
#include <d3d11_1.h>
#include <d3d11shader.h>
#include <dxgi1_6.h>
#include <atomic>
#include <array>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "../third_party/minhook/include/MinHook.h"
#include "theme_css.hpp"
#include "wallpaper_d3d.hpp"
#include "plugin_surface.hpp"
#include "lease.hpp"

namespace phoenix_d3d {

// Verified against Windows SDK 10.0.26100.0 (um/d3d11.h, um/d3d11_1.h, um/d3d10.h, shared/dxgi.h, shared/dxgi1_2.h):
// ID3D11Device:         [3] CreateBuffer, [12] CreateVertexShader, [40] GetImmediateContext
// ID3D11DeviceContext:  [11] VSSetShader, [14] Map, [15] Unmap,
//                       [25] VSSetShaderResources, [50] ClearRenderTargetView
// ID3D11DeviceContext1: [132] ClearView
// ID3D10Multithread:    [5] SetMultithreadProtected
// IDXGIFactory:         [10] CreateSwapChain
// IDXGIFactory2..7:     [15] ForHwnd, [16] ForCoreWindow, [24] ForComposition
// IDXGISwapChain:       [8] Present
constexpr size_t kIdxDevCreateBuffer = 3;
constexpr size_t kIdxDevCreateVertexShader = 12;
constexpr size_t kIdxDevGetImmediateContext = 40;
constexpr size_t kIdxCtxVSSetShader = 11;
constexpr size_t kIdxCtxDraw = 13;
constexpr size_t kIdxCtxDrawInstanced = 21;
constexpr size_t kIdxCtxMap = 14;
constexpr size_t kIdxCtxUnmap = 15;
constexpr size_t kIdxCtxVSSetShaderResources = 25;
constexpr size_t kIdxCtxClearRenderTargetView = 50;
constexpr size_t kIdxCtxOMSetRenderTargets = 33;
constexpr size_t kIdxCtx1ClearView = 132;
constexpr size_t kIdxMtSetMultithreadProtected = 5;
constexpr size_t kIdxFactoryCreateSwapChain = 10;
constexpr size_t kIdxFactoryCreateSwapChainForHwnd = 15;
constexpr size_t kIdxFactoryCreateSwapChainForCoreWindow = 16;
constexpr size_t kIdxFactoryCreateSwapChainForComposition = 24;
constexpr size_t kIdxSwapChainPresent = 8;
constexpr size_t kIdxSwapChainPresent1 = 22;

constexpr size_t kMaxDetourSlots = 16;

using LogFn = void (*)(const std::string&);

struct QuadLayout {
    UINT stride = 160;
    UINT offBounds = 8;
    UINT offContentMask = 24;
    UINT offBgTag = 40;
    UINT offBgSolid = 48;
    UINT offBgColor0 = 68;
    UINT offBgColor1 = 88;
    UINT offBorderColor = 112;
    UINT offCornerRadii = 128;
    bool reflected = false;
};

struct MonoLayout {
    UINT stride = 112;
    UINT offColor = 72;
    bool reflected = false;
};

enum class BufferKind : uint8_t {
    Unknown = 0,
    Quads = 1,
    MonoSprites = 2,
};

struct ActiveMapKey {
    ID3D11DeviceContext* ctx = nullptr;
    ID3D11Resource* res = nullptr;
    UINT subresource = 0;

    bool operator==(const ActiveMapKey& o) const {
        return ctx == o.ctx && res == o.res && subresource == o.subresource;
    }
};

struct ActiveMapKeyHash {
    size_t operator()(const ActiveMapKey& k) const {
        size_t h1 = std::hash<void*>{}(k.ctx);
        size_t h2 = std::hash<void*>{}(k.res);
        size_t h3 = std::hash<UINT>{}(k.subresource);
        return h1 ^ (h2 * 2654435761ULL) ^ (h3 * 40503ULL);
    }
};

struct ActiveMap {
    D3D11_MAPPED_SUBRESOURCE realMapped{};
    std::vector<uint8_t> staging;
    BufferKind kind = BufferKind::Unknown;
    UINT byteWidth = 0;
};

using PFN_D3D11CreateDevice = HRESULT(WINAPI*)(
    IDXGIAdapter*, D3D_DRIVER_TYPE, HMODULE, UINT, const D3D_FEATURE_LEVEL*, UINT, UINT,
    ID3D11Device**, D3D_FEATURE_LEVEL*, ID3D11DeviceContext**);

using PFN_CreateBuffer = HRESULT(STDMETHODCALLTYPE*)(
    ID3D11Device*, const D3D11_BUFFER_DESC*, const D3D11_SUBRESOURCE_DATA*, ID3D11Buffer**);
using PFN_CreateVertexShader = HRESULT(STDMETHODCALLTYPE*)(
    ID3D11Device*, const void*, SIZE_T, ID3D11ClassLinkage*, ID3D11VertexShader**);
using PFN_GetImmediateContext = void(STDMETHODCALLTYPE*)(
    ID3D11Device*, ID3D11DeviceContext**);

using PFN_VSSetShader = void(STDMETHODCALLTYPE*)(
    ID3D11DeviceContext*, ID3D11VertexShader*, ID3D11ClassInstance* const*, UINT);
using PFN_Map = HRESULT(STDMETHODCALLTYPE*)(
    ID3D11DeviceContext*, ID3D11Resource*, UINT, D3D11_MAP, UINT, D3D11_MAPPED_SUBRESOURCE*);
using PFN_Unmap = void(STDMETHODCALLTYPE*)(
    ID3D11DeviceContext*, ID3D11Resource*, UINT);
using PFN_VSSetShaderResources = void(STDMETHODCALLTYPE*)(
    ID3D11DeviceContext*, UINT, UINT, ID3D11ShaderResourceView* const*);
using PFN_ClearRenderTargetView = void(STDMETHODCALLTYPE*)(
    ID3D11DeviceContext*, ID3D11RenderTargetView*, const FLOAT[4]);
using PFN_ClearView = void(STDMETHODCALLTYPE*)(
    ID3D11DeviceContext1*, ID3D11View*, const FLOAT[4], const D3D11_RECT*, UINT);
using PFN_SetMultithreadProtected = BOOL(STDMETHODCALLTYPE*)(
    IUnknown*, BOOL);
using PFN_CreateDXGIFactory1 = HRESULT(WINAPI*)(REFIID, void**);
using PFN_CreateDXGIFactory2 = HRESULT(WINAPI*)(UINT, REFIID, void**);
using PFN_CreateSwapChain = HRESULT(STDMETHODCALLTYPE*)(IDXGIFactory*, IUnknown*, DXGI_SWAP_CHAIN_DESC*, IDXGISwapChain**);
using PFN_CreateSwapChainForHwnd = HRESULT(STDMETHODCALLTYPE*)(
    IDXGIFactory2*, IUnknown*, HWND, const DXGI_SWAP_CHAIN_DESC1*,
    const DXGI_SWAP_CHAIN_FULLSCREEN_DESC*, IDXGIOutput*, IDXGISwapChain1**);
using PFN_CreateSwapChainForCoreWindow = HRESULT(STDMETHODCALLTYPE*)(
    IDXGIFactory2*, IUnknown*, IUnknown*, const DXGI_SWAP_CHAIN_DESC1*, IDXGIOutput*, IDXGISwapChain1**);
using PFN_CreateSwapChainForComposition = HRESULT(STDMETHODCALLTYPE*)(
    IDXGIFactory2*, IUnknown*, const DXGI_SWAP_CHAIN_DESC1*, IDXGIOutput*, IDXGISwapChain1**);
using PFN_CreateSwapChainForCompositionSurfaceHandle = HRESULT(STDMETHODCALLTYPE*)(
    IDXGIFactoryMedia*, IUnknown*, HANDLE, const DXGI_SWAP_CHAIN_DESC1*, IDXGIOutput*, IDXGISwapChain1**);
using PFN_SwapChainPresent = HRESULT(STDMETHODCALLTYPE*)(
    IDXGISwapChain*, UINT, UINT);

using PFN_SwapChainPresent1 = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain1*, UINT, UINT, const DXGI_PRESENT_PARAMETERS*);

using PFN_Draw = void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, UINT, UINT);
using PFN_DrawInstanced = void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, UINT, UINT, UINT, UINT);

using PFN_D3DReflect = HRESULT(WINAPI*)(LPCVOID, SIZE_T, REFIID, void**);

struct DevOrigVtbl {
    PFN_CreateBuffer createBuffer = nullptr;
    PFN_CreateVertexShader createVertexShader = nullptr;
    PFN_GetImmediateContext getImmediateContext = nullptr;
};

struct FactoryOrigVtbl {
    PFN_CreateSwapChain createLegacy = nullptr;
    PFN_CreateSwapChainForHwnd createForHwnd = nullptr;
    PFN_CreateSwapChainForCoreWindow createForCoreWindow = nullptr;
    PFN_CreateSwapChainForComposition createForComp = nullptr;
    bool legacyAttempted = false;
    bool modernAttempted = false;
};

namespace detail {

// Unified RAII re-entrancy guard across ALL D3D11 hooks (prevents ClearView->ClearRTV double draw
// and ensures RenderWallpaperToRtv internal D3D calls never re-enter our detours).
inline thread_local int g_hookDepth = 0;

struct HookDepthGuard {
    HookDepthGuard() { ++g_hookDepth; }
    ~HookDepthGuard() { --g_hookDepth; }
};

inline SRWLOCK g_d3dLock = SRWLOCK_INIT;
inline SRWLOCK g_themeLock = SRWLOCK_INIT;
inline LogFn g_log = nullptr;
inline bool g_mhInitialized = false;

inline PFN_D3D11CreateDevice g_origD3D11CreateDevice = nullptr;
inline PFN_CreateDXGIFactory1 g_origCreateDXGIFactory1 = nullptr;
inline PFN_CreateDXGIFactory2 g_origCreateDXGIFactory2 = nullptr;

inline std::unordered_map<void**, DevOrigVtbl> g_devOrigs;
inline std::unordered_map<void**, PFN_SetMultithreadProtected> g_mtOrigs;
inline std::unordered_map<void**, FactoryOrigVtbl> g_factoryOrigs;
inline std::unordered_map<void**, PFN_CreateSwapChainForCompositionSurfaceHandle> g_factoryMediaOrigs;
inline std::unordered_map<void**, PFN_SwapChainPresent> g_presentOrigs;
inline std::unordered_map<void**, PFN_SwapChainPresent1> g_present1Origs;

// MinHook detour slot tables for d3d11.dll CContext methods (immune to CContext vtable rewrites!)
inline std::unordered_set<void*> g_hookedDrawFns, g_hookedDrawInstancedFns;
inline std::unordered_set<void*> g_hookedMapFns;
inline std::unordered_set<void*> g_hookedUnmapFns;
inline std::unordered_set<void*> g_hookedVsFns;
inline std::unordered_set<void*> g_hookedSrvFns;
inline std::unordered_set<void*> g_hookedClearFns;
inline std::unordered_set<void*> g_hookedClearViewFns;
inline std::unordered_set<void*> g_failedHookFns;

inline std::atomic<PFN_Map> g_mapOrigs[kMaxDetourSlots] = {};
inline std::atomic<PFN_Unmap> g_unmapOrigs[kMaxDetourSlots] = {};
inline std::atomic<PFN_VSSetShader> g_vsOrigs[kMaxDetourSlots] = {};
inline std::atomic<PFN_VSSetShaderResources> g_srvOrigs[kMaxDetourSlots] = {};
inline std::atomic<PFN_ClearRenderTargetView> g_clearOrigs[kMaxDetourSlots] = {};
inline std::atomic<PFN_ClearView> g_clearViewOrigs[kMaxDetourSlots] = {};
inline std::atomic<PFN_Draw> g_drawOrigs[kMaxDetourSlots] = {};
inline std::atomic<PFN_DrawInstanced> g_drawInstancedOrigs[kMaxDetourSlots] = {};
inline size_t g_drawCount = 0, g_drawInstancedCount = 0;
inline size_t g_mapCount = 0;
inline size_t g_unmapCount = 0;
inline size_t g_vsCount = 0;
inline size_t g_srvCount = 0;
inline size_t g_clearCount = 0;
inline size_t g_clearViewCount = 0;
inline volatile LONG g_loggedClearView = 0;

// Protected by g_d3dLock
inline QuadLayout g_quadLayout;
inline MonoLayout g_monoLayout;

inline std::unordered_map<ID3D11VertexShader*, BufferKind> g_vsKinds;
inline std::unordered_map<ID3D11VertexShader*, UINT> g_quadShaderSlots;
inline std::unordered_map<ID3D11DeviceContext*, UINT> g_boundQuadSlots;
inline std::unordered_map<ID3D11DeviceContext*, BufferKind> g_boundVsKind;
inline std::unordered_map<ID3D11Resource*, UINT> g_monoBufferByteWidths;
inline std::unordered_map<ActiveMapKey, ActiveMap, ActiveMapKeyHash> g_activeMaps;

inline phoenix_theme::Theme g_theme;
inline float g_effectiveWallpaperOpacity = 0.35f;
inline std::atomic<uint64_t> g_generation{0}, g_presentedGeneration{0};
inline std::atomic<uint64_t> g_requiredImageGeneration{0}, g_presentErrorGeneration{0};
inline std::atomic<HRESULT> g_presentErrorHr{S_OK};
inline std::atomic<bool> g_requiresQuads{false}, g_requiresWallpaper{false};
inline std::atomic<HWND> g_statusWindow{nullptr};
inline std::atomic<uint64_t> g_presentCalls{0}, g_present1Calls{0}, g_hwndChains{0}, g_compositionChains{0};
inline std::atomic<uint64_t> g_legacyChains{0};
inline std::atomic<uint64_t> g_factoryHookAttempts{0}, g_factoryHooks{0}, g_factoryHookFailures{0};
inline std::atomic<uint64_t> g_createFactory1Calls{0}, g_createFactory2Calls{0}, g_factoryFromDevice{0};
inline std::atomic<HRESULT> g_createFactory1LastHr{S_FALSE}, g_createFactory2LastHr{S_FALSE};
struct FactoryIatDiagnostics {
    std::atomic<int> state{0}; // 0=unattempted, 1=patched, -1=failed
    std::atomic<DWORD> error{ERROR_SUCCESS};
    std::atomic<bool> originalPresent{false}, targetInstalled{false};
};
inline FactoryIatDiagnostics g_factory1Iat, g_factory2Iat;
inline std::atomic<int> g_factoryRequestedLevel{-1};
inline std::atomic<uint32_t> g_factoryRequestedLevels{0};
inline std::atomic<uint64_t> g_factoryUnknownRequests{0};
inline std::atomic<bool> g_originalFactoryKnownBefore{false}, g_originalFactoryRecorded{false}, g_originalFactoryFullyHooked{false};
inline std::atomic<uint64_t> g_mediaQueries{0}, g_mediaSupported{0}, g_mediaHooks{0}, g_mediaFailures{0}, g_mediaCalls{0}, g_mediaChains{0}, g_mediaHandles{0};
inline std::atomic<HRESULT> g_mediaLastHr{S_FALSE};
inline std::unordered_map<IDXGISwapChain*, HANDLE> g_swapChainSurfaceHandles; // Opaque only; never treated as an HWND.
struct RenderTargetDiagnostic {
    ID3D11Resource* identity = nullptr; // Diagnostic key only; never dereferenced after sampling.
    UINT width = 0, height = 0, format = 0;
    DXGI_USAGE usage = 0;
    HRESULT usageHr = E_NOINTERFACE, parentHr = E_NOINTERFACE;
    bool parentSwapchain = false;
};
inline std::array<RenderTargetDiagnostic, 8> g_renderTargetDiagnostics{};
inline size_t g_renderTargetDiagnosticCount = 0; // Protected by g_d3dLock.
inline std::atomic<uint64_t> g_quadDrawChecks{0}, g_quadDrawCurrent{0}, g_coreWindowCalls{0}, g_coreWindowChains{0};
inline std::atomic<const char*> g_frameWaitReason{"no-native-present"};
struct FrameEvidence { uint64_t quad = 0, wallpaper = 0, image = 0, imageRevision = 0; int imageError = 0; HRESULT imageHr = S_OK; };
inline std::unordered_map<ID3D11Resource*, FrameEvidence> g_frameEvidence;
inline std::unordered_map<IDXGISwapChain*, HWND> g_swapChainWindows;
inline std::unordered_map<ID3D11Resource*, uint64_t> g_quadBufferGeneration;
inline std::unordered_map<ID3D11DeviceContext*, std::unordered_map<UINT, ID3D11Resource*>> g_boundResources;
inline std::atomic<uint64_t> g_primaryImageErrorGeneration{0};
inline std::atomic<int> g_primaryImageErrorCode{0};
inline std::atomic<HRESULT> g_primaryImageErrorHr{S_OK};
inline volatile LONG g_diagQuadLogs = 0;

// Per-swapchain backbuffer tracking: evicts stale backbuffer pointers on ResizeBuffers so
// recycled addresses can never be misclassified as a swapchain backbuffer.
inline std::unordered_map<IDXGISwapChain*, ID3D11Resource*> g_swapChainCurrentBB;
inline std::unordered_set<ID3D11Resource*> g_swapChainBackBuffers;
inline UINT g_viewportW = 0;
inline UINT g_viewportH = 0;

inline void Log(const std::string& msg) {
    if (g_log) g_log(msg);
}

inline void HookContextMethods(ID3D11DeviceContext* ctx);
inline void HookSwapChainVtable(IDXGISwapChain* sc);

inline void EnsureMinHookLocked() {
    if (!g_mhInitialized) {
        MH_STATUS st = MH_Initialize();
        if (st == MH_OK || st == MH_ERROR_ALREADY_INITIALIZED) {
            g_mhInitialized = true;
        }
    }
}

inline DevOrigVtbl GetDevOrig(ID3D11Device* self) {
    void** vtbl = *reinterpret_cast<void***>(self);
    AcquireSRWLockShared(&g_d3dLock);
    auto it = g_devOrigs.find(vtbl);
    DevOrigVtbl out = (it != g_devOrigs.end()) ? it->second : DevOrigVtbl{};
    ReleaseSRWLockShared(&g_d3dLock);
    return out;
}

inline QuadLayout GetQuadLayoutSnapshot() {
    AcquireSRWLockShared(&g_d3dLock);
    QuadLayout ql = g_quadLayout;
    ReleaseSRWLockShared(&g_d3dLock);
    return ql;
}

inline MonoLayout GetMonoLayoutSnapshot() {
    AcquireSRWLockShared(&g_d3dLock);
    MonoLayout ml = g_monoLayout;
    ReleaseSRWLockShared(&g_d3dLock);
    return ml;
}

inline PFN_D3DReflect ResolveD3DReflect() {
    static const PFN_D3DReflect fn = []() -> PFN_D3DReflect {
        HMODULE mod = GetModuleHandleW(L"d3dcompiler_47.dll");
        if (!mod) mod = LoadLibraryW(L"d3dcompiler_47.dll");
        if (!mod) return nullptr;
        return reinterpret_cast<PFN_D3DReflect>(GetProcAddress(mod, "D3DReflect"));
    }();
    return fn;
}

inline bool FindMemberOffset(ID3D11ShaderReflectionType* type, const char* name, UINT& outOffset, ID3D11ShaderReflectionType** outSub = nullptr) {
    if (!type || !name) return false;
    D3D11_SHADER_TYPE_DESC td{};
    if (FAILED(type->GetDesc(&td))) return false;
    for (UINT i = 0; i < td.Members; ++i) {
        const char* mname = type->GetMemberTypeName(i);
        if (mname && strcmp(mname, name) == 0) {
            auto* sub = type->GetMemberTypeByIndex(i);
            D3D11_SHADER_TYPE_DESC mtd{};
            if (sub && SUCCEEDED(sub->GetDesc(&mtd))) {
                outOffset = mtd.Offset;
                if (outSub) *outSub = sub;
                return true;
            }
        }
    }
    return false;
}

inline bool InBounds(UINT stride, UINT off, UINT sz) {
    return off <= stride && (stride - off) >= sz;
}

inline BufferKind InspectVertexShader(const void* bytecode, SIZE_T bytecodeLen, UINT* quadSlot = nullptr) {
    if (quadSlot) *quadSlot = D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT;
    auto reflectFn = ResolveD3DReflect();
    if (!reflectFn || !bytecode || bytecodeLen < 32) return BufferKind::Unknown;

    ID3D11ShaderReflection* refl = nullptr;
    static const GUID kIidShaderReflection = {
        0x8d536ca1, 0x0cca, 0x4956, {0xa8, 0x37, 0x78, 0x69, 0x63, 0x75, 0x55, 0x84}};
    if (FAILED(reflectFn(bytecode, bytecodeLen, kIidShaderReflection, reinterpret_cast<void**>(&refl))) || !refl) {
        return BufferKind::Unknown;
    }

    BufferKind detected = BufferKind::Unknown;
    D3D11_SHADER_DESC sdesc{};
    if (SUCCEEDED(refl->GetDesc(&sdesc))) {
        for (UINT i = 0; i < sdesc.BoundResources; ++i) {
            D3D11_SHADER_INPUT_BIND_DESC bdesc{};
            if (FAILED(refl->GetResourceBindingDesc(i, &bdesc)) || !bdesc.Name) continue;
            if (bdesc.Type != D3D_SIT_STRUCTURED) continue;

            if (strcmp(bdesc.Name, "quads") == 0) {
                detected = BufferKind::Quads;
                if (quadSlot) *quadSlot = bdesc.BindPoint;
                auto* cb = refl->GetConstantBufferByName("quads");
                if (cb) {
                    auto* var = cb->GetVariableByIndex(0);
                    D3D11_SHADER_VARIABLE_DESC vdesc{};
                    if (var && SUCCEEDED(var->GetDesc(&vdesc)) && vdesc.Size >= 128) {
                        QuadLayout ql = GetQuadLayoutSnapshot();
                        ql.stride = vdesc.Size;
                        auto* elemType = var->GetType();
                        UINT tmpOff = 0;
                        if (FindMemberOffset(elemType, "bounds", tmpOff)) ql.offBounds = tmpOff;
                        if (FindMemberOffset(elemType, "content_mask", tmpOff)) ql.offContentMask = tmpOff;
                        UINT bgOff = 0;
                        ID3D11ShaderReflectionType* bgType = nullptr;
                        if (FindMemberOffset(elemType, "background", bgOff, &bgType)) {
                            UINT subOff = 0;
                            if (FindMemberOffset(bgType, "tag", subOff)) ql.offBgTag = bgOff + subOff;
                            if (FindMemberOffset(bgType, "solid", subOff)) ql.offBgSolid = bgOff + subOff;
                            if (FindMemberOffset(bgType, "colors", subOff)) {
                                ql.offBgColor0 = bgOff + subOff;
                                ql.offBgColor1 = ql.offBgColor0 + 20;
                            }
                        }
                        if (FindMemberOffset(elemType, "border_color", tmpOff)) ql.offBorderColor = tmpOff;
                        if (FindMemberOffset(elemType, "corner_radii", tmpOff)) ql.offCornerRadii = tmpOff;

                        bool valid = InBounds(ql.stride, ql.offBounds, 16) &&
                                     InBounds(ql.stride, ql.offBgTag, 4) &&
                                     InBounds(ql.stride, ql.offBgSolid, 16) &&
                                     InBounds(ql.stride, ql.offBorderColor, 16) &&
                                     InBounds(ql.stride, ql.offCornerRadii, 16);
                        if (valid) {
                            bool firstReflect = false;
                            AcquireSRWLockExclusive(&g_d3dLock);
                            firstReflect = !g_quadLayout.reflected;
                            ql.reflected = true;
                            g_quadLayout = ql;
                            ReleaseSRWLockExclusive(&g_d3dLock);
                            if (firstReflect) {
                                Log("D3D11 reflected GPUI quads: stride=" + std::to_string(ql.stride) +
                                    " bounds=" + std::to_string(ql.offBounds) +
                                    " bgSolid=" + std::to_string(ql.offBgSolid));
                            }
                        }
                    }
                }
                break;
            } else if (strcmp(bdesc.Name, "mono_sprites") == 0) {
                detected = BufferKind::MonoSprites;
                auto* cb = refl->GetConstantBufferByName("mono_sprites");
                if (cb) {
                    auto* var = cb->GetVariableByIndex(0);
                    D3D11_SHADER_VARIABLE_DESC vdesc{};
                    if (var && SUCCEEDED(var->GetDesc(&vdesc)) && vdesc.Size >= 88) {
                        MonoLayout ml = GetMonoLayoutSnapshot();
                        ml.stride = vdesc.Size;
                        UINT tmpOff = 0;
                        if (FindMemberOffset(var->GetType(), "color", tmpOff)) ml.offColor = tmpOff;
                        if (InBounds(ml.stride, ml.offColor, 16)) {
                            AcquireSRWLockExclusive(&g_d3dLock);
                            ml.reflected = true;
                            g_monoLayout = ml;
                            ReleaseSRWLockExclusive(&g_d3dLock);
                        }
                    }
                }
                break;
            }
        }
    }

    refl->Release();
    return detected;
}

inline phoenix_theme::Theme GetActiveThemeSnapshot(float* outWallpaperOpacity = nullptr) {
    AcquireSRWLockShared(&g_themeLock);
    phoenix_theme::Theme copy = g_theme;
    if (outWallpaperOpacity) *outWallpaperOpacity = g_effectiveWallpaperOpacity;
    ReleaseSRWLockShared(&g_themeLock);
    return copy;
}

inline void TransformBufferData(BufferKind kind, uint8_t* data, UINT byteSize,
                                const phoenix_theme::Theme& theme, bool hasWallpaper) {
    if ((!theme.active && !hasWallpaper) || !data || byteSize == 0) return;

    if (kind == BufferKind::Quads) {
        const QuadLayout ql = GetQuadLayoutSnapshot();
        if (ql.stride < 128 ||
            !InBounds(ql.stride, ql.offBounds, 16) ||
            !InBounds(ql.stride, ql.offBgTag, 4) ||
            !InBounds(ql.stride, ql.offBgSolid, 16) ||
            !InBounds(ql.stride, ql.offBorderColor, 16) ||
            !InBounds(ql.stride, ql.offCornerRadii, 16)) {
            return;
        }
        const bool hasContentMask = InBounds(ql.stride, ql.offContentMask, 16);
        const bool hasGradientColors = InBounds(ql.stride, ql.offBgColor0, 16) &&
                                       InBounds(ql.stride, ql.offBgColor1, 16);
        const UINT count = byteSize / ql.stride;


        // Use exact swapchain viewport dimensions (immune to 10,000px tall scroll containers!)
        AcquireSRWLockShared(&g_d3dLock);
        float vpW = static_cast<float>(g_viewportW);
        float vpH = static_cast<float>(g_viewportH);
        ReleaseSRWLockShared(&g_d3dLock);
        if (vpW < 400.0f || vpH < 300.0f) {
            for (UINT i = 0; i < count; ++i) {
                float b[4] = {};
                memcpy(b, data + static_cast<size_t>(i) * ql.stride + ql.offBounds, sizeof(b));
                if (b[2] <= 4096.0f && b[3] <= 2560.0f) {
                    if (b[2] > vpW) vpW = b[2];
                    if (b[3] > vpH) vpH = b[3];
                }
            }
        }

        UINT touched = 0;
        UINT changedColors = 0;
        bool wantLog = (InterlockedCompareExchange(&g_diagQuadLogs, 0, 0) > 0);
        std::string sampleDiag;

        for (UINT i = 0; i < count; ++i) {
            uint8_t* q = data + static_cast<size_t>(i) * ql.stride;

            float bounds[4] = {}; // origin.x, origin.y, size.x, size.y
            memcpy(bounds, q + ql.offBounds, sizeof(bounds));
            const float x = bounds[0], y = bounds[1], w = bounds[2], h = bounds[3];

            const bool isLargePanel = (w >= 96.0f && h >= 48.0f) ||
                                      (w >= 44.0f && h >= 200.0f) ||
                                      (w >= 200.0f && h >= 28.0f);

            phoenix_theme::QuadRole role = phoenix_theme::QuadRole::Default;
            bool isLateFullWindow = false;
            if (vpW >= 400.0f && vpH >= 300.0f) {
                if (w >= vpW * 0.85f && h >= vpH * 0.85f) {
                    // Early window-sized quads (i < 8) are the window's own background. A later one
                    // is either the dark scrim behind a modal or an image viewer, which must keep its
                    // dimming, or a colored layer such as a Nitro client theme's gradient, which is
                    // recolored like any other quad. Only the color tells them apart (see below).
                    if (i < 8) {
                        role = phoenix_theme::QuadRole::FullWindowRoot;
                    } else {
                        isLateFullWindow = true;
                    }
                } else if (x <= 12.0f && w >= 44.0f && w <= 96.0f && h >= vpH * 0.50f) {
                    role = phoenix_theme::QuadRole::ServerRail;
                } else if (w >= 140.0f && w <= 380.0f && h >= vpH * 0.50f &&
                           (x <= 120.0f || (x + w) >= vpW - 40.0f)) {
                    role = phoenix_theme::QuadRole::Sidebar;
                } else if (y <= 56.0f && w >= vpW * 0.45f && h >= 24.0f && h <= 64.0f) {
                    role = phoenix_theme::QuadRole::HeaderBar;
                } else if (w >= vpW * 0.45f && h >= vpH * 0.45f) {
                    role = phoenix_theme::QuadRole::MainPane;
                }
            }
            uint32_t tag = 0;
            memcpy(&tag, q + ql.offBgTag, sizeof(tag));
            if (isLateFullWindow) {
                // Anything but a dark scrim is part of the window's background, so a wallpaper
                // shows through it the same way.
                bool darkScrim = false;
                if (tag == 0) {
                    phoenix_theme::Hsla solid{};
                    memcpy(&solid, q + ql.offBgSolid, sizeof(solid));
                    darkScrim = solid.a < 0.96f && solid.l <= 0.15f;
                }
                if (!darkScrim) {
                    role = phoenix_theme::QuadRole::FullWindowRoot;
                    isLateFullWindow = false;
                }
            }
            const bool isFullWindowRoot = (role == phoenix_theme::QuadRole::FullWindowRoot);

            // Seamless server rail: when Discord's vertical server rail ends above the floating
            // bottom-left user dock, extend its background rect to the bottom of the viewport
            // so no bright un-tinted gap pokes out around the rounded user dock corners.
            if (hasWallpaper && role == phoenix_theme::QuadRole::ServerRail &&
                vpH >= 300.0f && (y + h) < vpH - 4.0f && (y + h) >= vpH * 0.65f) {
                bounds[3] = vpH - y;
                memcpy(q + ql.offBounds, bounds, sizeof(bounds));
                if (hasContentMask) {
                    float mask[4] = {};
                    memcpy(mask, q + ql.offContentMask, sizeof(mask));
                    if (mask[2] > 0.0f && mask[3] > 0.0f && (mask[1] + mask[3]) < vpH - 4.0f &&
                        (mask[1] + mask[3]) >= (y + h) - 8.0f) {
                        mask[3] = vpH - mask[1];
                        memcpy(q + ql.offContentMask, mask, sizeof(mask));
                    }
                }
            }

            if (tag == 0) {
                phoenix_theme::Hsla solid{};
                memcpy(&solid, q + ql.offBgSolid, sizeof(solid));
                if (solid.a > 0.005f && solid.a <= 1.001f) {
                    // A scrim is a dark, translucent solid; Discord's are near-black.
                    const bool darkTranslucent = solid.a < 0.96f && solid.l <= 0.15f;
                    const bool effectiveModalScrim = (isLateFullWindow || isFullWindowRoot) && darkTranslucent;
                    const bool effectiveFullRoot = isFullWindowRoot && !effectiveModalScrim;
                    if (effectiveModalScrim) {
                        touched++;
                        continue;
                    }
                    phoenix_theme::Hsla before = solid;
                    if (theme.active) {
                        phoenix_theme::RemapQuadColor(theme, solid, isLargePanel, false, hasWallpaper, effectiveFullRoot, role);
                    } else if (hasWallpaper) {
                        if (effectiveFullRoot) {
                            solid.a = 0.0f;
                        } else if (role == phoenix_theme::QuadRole::MainPane) {
                            solid.a = (std::min)(solid.a, theme.panel_opacity);
                        } else if (role == phoenix_theme::QuadRole::ServerRail || role == phoenix_theme::QuadRole::Sidebar || role == phoenix_theme::QuadRole::HeaderBar) {
                            solid.a = (std::min)(solid.a, theme.panel_opacity);
                        } else if (isLargePanel && solid.a >= 0.35f) {
                            solid.a = (std::min)(solid.a, theme.panel_opacity);
                        }
                    }
                    if (before.h != solid.h || before.s != solid.s || before.l != solid.l || before.a != solid.a) {
                        changedColors++;
                    }
                    memcpy(q + ql.offBgSolid, &solid, sizeof(solid));
                    if (wantLog && touched < 4) {
                        char buf[160] = {};
                        snprintf(buf, sizeof(buf), " [q%u r%d %dx%d (%.2f,%.2f,%.2f,%.2f)->(%.2f,%.2f,%.2f,%.2f)]",
                                 i, static_cast<int>(role), static_cast<int>(w), static_cast<int>(h),
                                 before.h, before.s, before.l, before.a,
                                 solid.h, solid.s, solid.l, solid.a);
                        sampleDiag += buf;
                    }
                    touched++;
                }
            } else if (tag == 1 && hasGradientColors) {
                const bool isHugeGradient = (w >= 200.0f && h >= 100.0f) || (role != phoenix_theme::QuadRole::Default);
                phoenix_theme::Hsla c0{}, c1{};
                memcpy(&c0, q + ql.offBgColor0, sizeof(c0));
                memcpy(&c1, q + ql.offBgColor1, sizeof(c1));
                if (c0.a > 0.005f && c0.a <= 1.001f) {
                    phoenix_theme::Hsla before = c0;
                    if (theme.active) {
                        phoenix_theme::RemapQuadColor(theme, c0, isLargePanel, isHugeGradient, hasWallpaper, isFullWindowRoot, role);
                    } else if (hasWallpaper && isFullWindowRoot) {
                        c0.a = 0.0f;
                    }
                    if (before.h != c0.h || before.s != c0.s || before.l != c0.l || before.a != c0.a) changedColors++;
                    memcpy(q + ql.offBgColor0, &c0, sizeof(c0));
                    touched++;
                }
                if (c1.a > 0.005f && c1.a <= 1.001f) {
                    phoenix_theme::Hsla before = c1;
                    if (theme.active) {
                        phoenix_theme::RemapQuadColor(theme, c1, isLargePanel, isHugeGradient, hasWallpaper, isFullWindowRoot, role);
                    } else if (hasWallpaper && isFullWindowRoot) {
                        c1.a = 0.0f;
                    }
                    if (before.h != c1.h || before.s != c1.s || before.l != c1.l || before.a != c1.a) changedColors++;
                    memcpy(q + ql.offBgColor1, &c1, sizeof(c1));
                    touched++;
                }
            }

            if (theme.active) {
                phoenix_theme::Hsla border{};
                memcpy(&border, q + ql.offBorderColor, sizeof(border));
                if (border.a > 0.005f && border.a <= 1.001f) {
                    phoenix_theme::RemapBorderColor(theme, border);
                    memcpy(q + ql.offBorderColor, &border, sizeof(border));
                }

                if (theme.has_radius_scale) {
                    float radii[4] = {};
                    memcpy(radii, q + ql.offCornerRadii, sizeof(radii));
                    bool changed = false;
                    for (int r = 0; r < 4; ++r) {
                        if (radii[r] > 0.5f && radii[r] < 24.0f) {
                            radii[r] = phoenix_theme::ScaleEligibleCornerRadius(radii[r], theme.radius_scale);
                            changed = true;
                        }
                    }
                    if (changed) {
                        memcpy(q + ql.offCornerRadii, radii, sizeof(radii));
                    }
                }
            }
        }
        if (wantLog && touched > 0 && InterlockedDecrement(&g_diagQuadLogs) >= 0) {
            Log("D3D11 themed quads (slots=" + std::to_string(count) +
                ", touched=" + std::to_string(touched) +
                ", changed=" + std::to_string(changedColors) +
                ", wp=" + (hasWallpaper ? "1" : "0") + ")" + sampleDiag);
        }
    } else if (kind == BufferKind::MonoSprites && theme.active) {
        const MonoLayout ml = GetMonoLayoutSnapshot();
        if (ml.stride < 88 || !InBounds(ml.stride, ml.offColor, 16)) return;
        const UINT count = byteSize / ml.stride;
        for (UINT i = 0; i < count; ++i) {
            uint8_t* m = data + static_cast<size_t>(i) * ml.stride;
            phoenix_theme::Hsla col{};
            memcpy(&col, m + ml.offColor, sizeof(col));
            if (col.a > 0.005f && col.a <= 1.001f) {
                phoenix_theme::RemapMonoColor(theme, col);
                memcpy(m + ml.offColor, &col, sizeof(col));
            }
        }
    }
}

inline bool ClassifyBufferLive(ID3D11Resource* res, BufferKind& outKind, UINT& outByteWidth) {
    outKind = BufferKind::Unknown;
    outByteWidth = 0;
    if (!res) return false;

    D3D11_RESOURCE_DIMENSION dim = D3D11_RESOURCE_DIMENSION_UNKNOWN;
    res->GetType(&dim);
    if (dim != D3D11_RESOURCE_DIMENSION_BUFFER) return false;

    ID3D11Buffer* buf = nullptr;
    if (FAILED(res->QueryInterface(__uuidof(ID3D11Buffer), reinterpret_cast<void**>(&buf))) || !buf) {
        return false;
    }
    D3D11_BUFFER_DESC d{};
    buf->GetDesc(&d);
    buf->Release();

    if (!(d.MiscFlags & D3D11_RESOURCE_MISC_BUFFER_STRUCTURED)) return false;
    if (d.ByteWidth == 0 || d.ByteWidth > 64 * 1024 * 1024) return false;

    const QuadLayout ql = GetQuadLayoutSnapshot();
    const MonoLayout ml = GetMonoLayoutSnapshot();

    if (d.StructureByteStride == ql.stride) {
        outKind = BufferKind::Quads;
        outByteWidth = d.ByteWidth;
        return true;
    }

    if (d.StructureByteStride == ml.stride) {
        AcquireSRWLockShared(&g_d3dLock);
        auto it = g_monoBufferByteWidths.find(res);
        bool isMono = (it != g_monoBufferByteWidths.end() && it->second == d.ByteWidth);
        ReleaseSRWLockShared(&g_d3dLock);
        if (isMono) {
            outKind = BufferKind::MonoSprites;
            outByteWidth = d.ByteWidth;
            return true;
        }
    }

    return false;
}

// ============================================================================
// Re-entrancy-safe MinHook detours for d3d11.dll CContext methods
// ============================================================================

inline HRESULT HandleMapCommon(
    PFN_Map origFn,
    ID3D11DeviceContext* self,
    ID3D11Resource* pResource,
    UINT subresource,
    D3D11_MAP mapType,
    UINT mapFlags,
    D3D11_MAPPED_SUBRESOURCE* pMappedResource) {
    if (!origFn) return E_FAIL;
    if (g_hookDepth > 0) {
        return origFn(self, pResource, subresource, mapType, mapFlags, pMappedResource);
    }
    HookDepthGuard guard;
    HRESULT hr = origFn(self, pResource, subresource, mapType, mapFlags, pMappedResource);
    if (SUCCEEDED(hr) && pResource && pMappedResource && mapType == D3D11_MAP_WRITE_DISCARD) {
        phoenix_theme::Theme theme = GetActiveThemeSnapshot();
        bool hasWp = phoenix_wallpaper::HasLoadedWallpaper();
        if (theme.active || hasWp) {
            BufferKind kind = BufferKind::Unknown;
            UINT byteWidth = 0;
            if (ClassifyBufferLive(pResource, kind, byteWidth)) {
                try {
                    ActiveMap am{};
                    am.realMapped = *pMappedResource;
                    am.kind = kind;
                    am.byteWidth = byteWidth;
                    am.staging.assign(byteWidth, 0);

                    ActiveMapKey key{self, pResource, subresource};
                    AcquireSRWLockExclusive(&g_d3dLock);
                    auto& slot = g_activeMaps[key];
                    slot = std::move(am);
                    pMappedResource->pData = slot.staging.data();
                    ReleaseSRWLockExclusive(&g_d3dLock);
                } catch (...) {
                    // Never allow C++ exceptions to cross COM boundary; fall back to un-staged mapping.
                }
            }
        }
    }
    return hr;
}

inline void HandleUnmapCommon(
    PFN_Unmap origFn,
    ID3D11DeviceContext* self,
    ID3D11Resource* pResource,
    UINT subresource) {
    if (!origFn) return;
    if (g_hookDepth > 0) {
        origFn(self, pResource, subresource);
        return;
    }
    HookDepthGuard guard;
    if (pResource) {
        ActiveMap am{};
        bool found = false;
        ActiveMapKey key{self, pResource, subresource};
        AcquireSRWLockExclusive(&g_d3dLock);
        auto it = g_activeMaps.find(key);
        if (it != g_activeMaps.end()) {
            am = std::move(it->second);
            g_activeMaps.erase(it);
            found = true;
        }
        ReleaseSRWLockExclusive(&g_d3dLock);

        if (found && am.realMapped.pData && !am.staging.empty()) {
            phoenix_theme::Theme theme = GetActiveThemeSnapshot();
            bool hasWp = phoenix_wallpaper::HasLoadedWallpaper();
            TransformBufferData(am.kind, am.staging.data(), am.byteWidth, theme, hasWp);
            memcpy(am.realMapped.pData, am.staging.data(), am.byteWidth);
            if (am.kind == BufferKind::Quads && theme.runtime_generation && GetQuadLayoutSnapshot().reflected) {
                AcquireSRWLockExclusive(&g_d3dLock);
                g_quadBufferGeneration[pResource] = theme.runtime_generation;
                ReleaseSRWLockExclusive(&g_d3dLock);
            }
        }
    }
    origFn(self, pResource, subresource);
}

inline void HandleVSSetShaderCommon(
    PFN_VSSetShader origFn,
    ID3D11DeviceContext* self,
    ID3D11VertexShader* pVertexShader,
    ID3D11ClassInstance* const* ppClassInstances,
    UINT numClassInstances) {
    if (!origFn) return;
    if (g_hookDepth > 0) {
        origFn(self, pVertexShader, ppClassInstances, numClassInstances);
        return;
    }
    HookDepthGuard guard;
    origFn(self, pVertexShader, ppClassInstances, numClassInstances);
    BufferKind kind = BufferKind::Unknown;
    if (pVertexShader) {
        AcquireSRWLockShared(&g_d3dLock);
        auto it = g_vsKinds.find(pVertexShader);
        if (it != g_vsKinds.end()) kind = it->second;
        ReleaseSRWLockShared(&g_d3dLock);
    }
    AcquireSRWLockExclusive(&g_d3dLock);
    g_boundVsKind[self] = kind;
    const auto slot = g_quadShaderSlots.find(pVertexShader);
    g_boundQuadSlots[self] = slot != g_quadShaderSlots.end() ? slot->second : D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT;
    ReleaseSRWLockExclusive(&g_d3dLock);
}

inline void HandleVSSetSRVsCommon(
    PFN_VSSetShaderResources origFn,
    ID3D11DeviceContext* self,
    UINT startSlot,
    UINT numViews,
    ID3D11ShaderResourceView* const* ppShaderResourceViews) {
    if (!origFn) return;
    if (g_hookDepth > 0) {
        origFn(self, startSlot, numViews, ppShaderResourceViews);
        return;
    }
    HookDepthGuard guard;
    origFn(self, startSlot, numViews, ppShaderResourceViews);
    for (UINT index = 0; index < numViews && startSlot + index < D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT; ++index) {
        ID3D11Resource* resource = nullptr;
        if (ppShaderResourceViews && ppShaderResourceViews[index]) ppShaderResourceViews[index]->GetResource(&resource);
        AcquireSRWLockExclusive(&g_d3dLock);
        if (resource) g_boundResources[self][startSlot + index] = resource;
        else g_boundResources[self].erase(startSlot + index);
        ReleaseSRWLockExclusive(&g_d3dLock);
        if (resource) resource->Release(); // The context's bound SRV retains lifetime.
    }
    if (ppShaderResourceViews && numViews > 0 && startSlot <= 1 && (startSlot + numViews) > 1) {
        ID3D11ShaderResourceView* srv = ppShaderResourceViews[1 - startSlot];
        if (srv) {
            BufferKind bound = BufferKind::Unknown;
            AcquireSRWLockShared(&g_d3dLock);
            auto it = g_boundVsKind.find(self);
            if (it != g_boundVsKind.end()) bound = it->second;
            ReleaseSRWLockShared(&g_d3dLock);

            if (bound == BufferKind::MonoSprites) {
                const MonoLayout ml = GetMonoLayoutSnapshot();
                ID3D11Resource* res = nullptr;
                srv->GetResource(&res);
                if (res) {
                    D3D11_RESOURCE_DIMENSION dim = D3D11_RESOURCE_DIMENSION_UNKNOWN;
                    res->GetType(&dim);
                    if (dim == D3D11_RESOURCE_DIMENSION_BUFFER) {
                        ID3D11Buffer* buf = nullptr;
                        if (SUCCEEDED(res->QueryInterface(__uuidof(ID3D11Buffer), reinterpret_cast<void**>(&buf))) && buf) {
                            D3D11_BUFFER_DESC d{};
                            buf->GetDesc(&d);
                            buf->Release();
                            if ((d.MiscFlags & D3D11_RESOURCE_MISC_BUFFER_STRUCTURED) &&
                                d.StructureByteStride == ml.stride) {
                                AcquireSRWLockExclusive(&g_d3dLock);
                                g_monoBufferByteWidths[res] = d.ByteWidth;
                                ReleaseSRWLockExclusive(&g_d3dLock);
                            }
                        }
                    }
                    res->Release();
                }
            }
        }
    }
}

inline void SampleQuadRenderTarget(ID3D11Resource* resource) {
    if (!resource) return;
    AcquireSRWLockShared(&g_d3dLock);
    bool skip = g_renderTargetDiagnosticCount >= g_renderTargetDiagnostics.size();
    for (size_t i = 0; i < g_renderTargetDiagnosticCount; ++i) if (g_renderTargetDiagnostics[i].identity == resource) skip = true;
    ReleaseSRWLockShared(&g_d3dLock);
    if (skip) return;
    RenderTargetDiagnostic sample; sample.identity = resource;
    ID3D11Texture2D* texture = nullptr;
    if (SUCCEEDED(resource->QueryInterface(__uuidof(ID3D11Texture2D),reinterpret_cast<void**>(&texture))) && texture) {
        D3D11_TEXTURE2D_DESC description{}; texture->GetDesc(&description); texture->Release();
        sample.width = description.Width; sample.height = description.Height; sample.format = static_cast<UINT>(description.Format);
    }
    IDXGIResource* dxgi = nullptr;
    sample.usageHr = resource->QueryInterface(__uuidof(IDXGIResource),reinterpret_cast<void**>(&dxgi));
    if (SUCCEEDED(sample.usageHr) && dxgi) {
        sample.usageHr = dxgi->GetUsage(&sample.usage);
        IDXGISwapChain* parent = nullptr;
        sample.parentHr = dxgi->GetParent(__uuidof(IDXGISwapChain),reinterpret_cast<void**>(&parent));
        sample.parentSwapchain = SUCCEEDED(sample.parentHr) && parent;
        // Only an actual COM parent grants swapchain identity. Usage flags and
        // texture dimensions alone never authorize wallpaper/presentation.
        if (sample.parentSwapchain) HookSwapChainVtable(parent);
        if (parent) parent->Release();
        dxgi->Release();
    }
    AcquireSRWLockExclusive(&g_d3dLock);
    bool duplicate = false;
    for (size_t i = 0; i < g_renderTargetDiagnosticCount; ++i) if (g_renderTargetDiagnostics[i].identity == resource) duplicate = true;
    if (!duplicate && g_renderTargetDiagnosticCount < g_renderTargetDiagnostics.size()) g_renderTargetDiagnostics[g_renderTargetDiagnosticCount++] = sample;
    ReleaseSRWLockExclusive(&g_d3dLock);
}
inline void RecordQuadDraw(ID3D11DeviceContext* context) {
    g_quadDrawChecks.fetch_add(1);
    const uint64_t generation = g_generation.load(); bool current = false;
    AcquireSRWLockShared(&g_d3dLock);
    const auto shader = g_boundVsKind.find(context);
    const auto bindings = g_boundResources.find(context);
    const auto slot = g_boundQuadSlots.find(context);
    if (shader != g_boundVsKind.end() && shader->second == BufferKind::Quads && bindings != g_boundResources.end() && slot != g_boundQuadSlots.end()) {
        const auto binding = bindings->second.find(slot->second);
        if (binding != bindings->second.end()) {
            const auto transformed = g_quadBufferGeneration.find(binding->second);
            current = transformed != g_quadBufferGeneration.end() && transformed->second == generation;
        }
    }
    ReleaseSRWLockShared(&g_d3dLock);
    if (!current || !generation) return;
    g_quadDrawCurrent.fetch_add(1);
    ID3D11RenderTargetView* target = nullptr; context->OMGetRenderTargets(1, &target, nullptr);
    if (!target) return;
    ID3D11Resource* resource = nullptr; target->GetResource(&resource); target->Release();
    if (!resource) return;
    // Metadata only, before the known-backbuffer gate. Unknown targets cannot
    // contribute presentation evidence, but reveal which renderer path is used.
    SampleQuadRenderTarget(resource);
    AcquireSRWLockExclusive(&g_d3dLock);
    if (generation == g_generation.load() && g_swapChainBackBuffers.count(resource)) g_frameEvidence[resource].quad = generation;
    ReleaseSRWLockExclusive(&g_d3dLock); resource->Release();
}
inline void RecordWallpaperDraw(ID3D11RenderTargetView* target, const phoenix_theme::Theme& theme, bool drawn, uint64_t image, const phoenix_wallpaper::RenderResult& outcome) {
    if (!theme.runtime_generation || theme.runtime_generation != g_generation.load()) return;
    ID3D11Resource* resource = nullptr; target->GetResource(&resource); if (!resource) return;
    AcquireSRWLockExclusive(&g_d3dLock);
    if (theme.runtime_generation == g_generation.load() && g_swapChainBackBuffers.count(resource)) {
        auto& evidence = g_frameEvidence[resource]; evidence.image = outcome.resourceGeneration; evidence.imageRevision = theme.runtime_generation;
        evidence.wallpaper = drawn && image == g_requiredImageGeneration.load() ? theme.runtime_generation : 0;
        evidence.imageError = outcome.errorCode; evidence.imageHr = outcome.errorHr;
    }
    ReleaseSRWLockExclusive(&g_d3dLock); resource->Release();
}

inline void HandleClearRtvCommon(
    PFN_ClearRenderTargetView origFn,
    ID3D11DeviceContext* self,
    ID3D11RenderTargetView* pRtv,
    const FLOAT colorRGBA[4]) {
    if (!origFn) return;
    if (g_hookDepth > 0) {
        origFn(self, pRtv, colorRGBA);
        return;
    }
    HookDepthGuard guard;
    origFn(self, pRtv, colorRGBA);
    if (!pRtv) return;
    ID3D11Resource* res = nullptr;
    pRtv->GetResource(&res);
    bool isSwapChainBackBuf = false;
    if (res) {
        AcquireSRWLockShared(&g_d3dLock);
        isSwapChainBackBuf = (g_swapChainBackBuffers.count(res) != 0);
        ReleaseSRWLockShared(&g_d3dLock);
    }
    const bool wallpaperOn = phoenix_wallpaper::HasLoadedWallpaper();
    if (isSwapChainBackBuf && wallpaperOn) {
        // Draw the wallpaper onto a real IDXGISwapChain backbuffer.
        float wpOpacity = 0.35f;
        phoenix_theme::Theme theme = GetActiveThemeSnapshot(&wpOpacity);
        uint64_t drawnImage = 0; phoenix_wallpaper::RenderResult outcome;
        const bool drawn = phoenix_wallpaper::RenderWallpaperToRtv(self, pRtv, theme, wpOpacity, nullptr, 0, &drawnImage, &outcome);
        RecordWallpaperDraw(pRtv, theme, drawn, drawnImage, outcome);
    } else if (res && wallpaperOn) {
        // ...or onto the active DirectComposition BeginDraw lease texture — never
        // onto offscreen scroll/layer/blur/path render targets.
        const auto lease = phoenix_lease::Get();
        if (lease.active && lease.resource == res) {
            phoenix_wallpaper::SurfaceUpdate update{ lease.logicalWidth, lease.logicalHeight, lease.rect, lease.offset };
            float wpOpacity = 0.35f;
            phoenix_theme::Theme theme = GetActiveThemeSnapshot(&wpOpacity);
            uint64_t drawnImage = 0; phoenix_wallpaper::RenderResult outcome;
            const bool drawn = phoenix_wallpaper::RenderWallpaperToRtv(self, pRtv, theme, wpOpacity, nullptr, 0, &drawnImage, &outcome, &update);
            RecordWallpaperDraw(pRtv, theme, drawn, drawnImage, outcome);
            if (drawn) phoenix_lease::MarkWallpaperDrawn();
        }
    }
    if (res) res->Release();
}

inline void HandleClearViewCommon(
    PFN_ClearView origFn,
    ID3D11DeviceContext1* self,
    ID3D11View* pView,
    const FLOAT colorRGBA[4],
    const D3D11_RECT* pRects,
    UINT numRects) {
    if (!origFn) return;
    if (g_hookDepth > 0) {
        origFn(self, pView, colorRGBA, pRects, numRects);
        return;
    }
    HookDepthGuard guard;
    origFn(self, pView, colorRGBA, pRects, numRects);
    if (pView && phoenix_wallpaper::HasLoadedWallpaper()) {
        ID3D11RenderTargetView* rtv = nullptr;
        if (SUCCEEDED(pView->QueryInterface(__uuidof(ID3D11RenderTargetView), reinterpret_cast<void**>(&rtv))) && rtv) {
            ID3D11Resource* res = nullptr;
            rtv->GetResource(&res);
            bool isSwapChainBackBuf = false;
            if (res) {
                AcquireSRWLockShared(&g_d3dLock);
                isSwapChainBackBuf = (g_swapChainBackBuffers.count(res) != 0);
                ReleaseSRWLockShared(&g_d3dLock);
                res->Release();
            }
            if (isSwapChainBackBuf) {
                if (InterlockedCompareExchange(&g_loggedClearView, 1, 0) == 0) {
                    Log("ClearView dirty-rect wallpaper redraw active (numRects=" + std::to_string(numRects) + ")");
                }
                float wpOpacity = 0.35f;
                phoenix_theme::Theme theme = GetActiveThemeSnapshot(&wpOpacity);
                uint64_t drawnImage = 0; phoenix_wallpaper::RenderResult outcome;
                const bool drawn = phoenix_wallpaper::RenderWallpaperToRtv(self, rtv, theme, wpOpacity, pRects, numRects, &drawnImage, &outcome);
                RecordWallpaperDraw(rtv, theme, drawn, drawnImage, outcome);
            } else if (res) {
                const auto lease = phoenix_lease::Get();
                if (lease.active && lease.resource == res) {
                    phoenix_wallpaper::SurfaceUpdate update{ lease.logicalWidth, lease.logicalHeight, lease.rect, lease.offset };
                    float wpOpacity = 0.35f;
                    phoenix_theme::Theme theme = GetActiveThemeSnapshot(&wpOpacity);
                    uint64_t drawnImage = 0; phoenix_wallpaper::RenderResult outcome;
                    const bool drawn = phoenix_wallpaper::RenderWallpaperToRtv(self, rtv, theme, wpOpacity, pRects, numRects, &drawnImage, &outcome, &update);
                    RecordWallpaperDraw(rtv, theme, drawn, drawnImage, outcome);
                    if (drawn) phoenix_lease::MarkWallpaperDrawn();
                }
            }
            rtv->Release();
        }
    }
}

template <size_t Slot>
void STDMETHODCALLTYPE DrawDetour(ID3D11DeviceContext* self, UINT vertices, UINT start) {
    auto original = g_drawOrigs[Slot].load(std::memory_order_acquire); if (!original) return;
    if (g_hookDepth > 0) { original(self, vertices, start); return; }
    HookDepthGuard guard; original(self, vertices, start); if (vertices) RecordQuadDraw(self);
}
template <size_t Slot>
void STDMETHODCALLTYPE DrawInstancedDetour(ID3D11DeviceContext* self, UINT vertices, UINT instances, UINT startVertex, UINT startInstance) {
    auto original = g_drawInstancedOrigs[Slot].load(std::memory_order_acquire); if (!original) return;
    if (g_hookDepth > 0) { original(self, vertices, instances, startVertex, startInstance); return; }
    HookDepthGuard guard; original(self, vertices, instances, startVertex, startInstance); if (vertices && instances) RecordQuadDraw(self);
}
inline PFN_Draw GetDrawDetourFn(size_t index) {
    static constexpr PFN_Draw table[kMaxDetourSlots] = { &DrawDetour<0>, &DrawDetour<1>, &DrawDetour<2>, &DrawDetour<3>, &DrawDetour<4>, &DrawDetour<5>, &DrawDetour<6>, &DrawDetour<7>, &DrawDetour<8>, &DrawDetour<9>, &DrawDetour<10>, &DrawDetour<11>, &DrawDetour<12>, &DrawDetour<13>, &DrawDetour<14>, &DrawDetour<15> };
    return index < kMaxDetourSlots ? table[index] : nullptr;
}
inline PFN_DrawInstanced GetDrawInstancedDetourFn(size_t index) {
    static constexpr PFN_DrawInstanced table[kMaxDetourSlots] = { &DrawInstancedDetour<0>, &DrawInstancedDetour<1>, &DrawInstancedDetour<2>, &DrawInstancedDetour<3>, &DrawInstancedDetour<4>, &DrawInstancedDetour<5>, &DrawInstancedDetour<6>, &DrawInstancedDetour<7>, &DrawInstancedDetour<8>, &DrawInstancedDetour<9>, &DrawInstancedDetour<10>, &DrawInstancedDetour<11>, &DrawInstancedDetour<12>, &DrawInstancedDetour<13>, &DrawInstancedDetour<14>, &DrawInstancedDetour<15> };
    return index < kMaxDetourSlots ? table[index] : nullptr;
}

template <size_t Slot>
HRESULT STDMETHODCALLTYPE MapDetour(
    ID3D11DeviceContext* self, ID3D11Resource* res, UINT sub, D3D11_MAP mt, UINT flags, D3D11_MAPPED_SUBRESOURCE* mapped) {
    return HandleMapCommon(g_mapOrigs[Slot].load(std::memory_order_acquire), self, res, sub, mt, flags, mapped);
}
template <size_t Slot>
void STDMETHODCALLTYPE UnmapDetour(ID3D11DeviceContext* self, ID3D11Resource* res, UINT sub) {
    HandleUnmapCommon(g_unmapOrigs[Slot].load(std::memory_order_acquire), self, res, sub);
}
template <size_t Slot>
void STDMETHODCALLTYPE VsDetour(
    ID3D11DeviceContext* self, ID3D11VertexShader* vs, ID3D11ClassInstance* const* ci, UINT nci) {
    HandleVSSetShaderCommon(g_vsOrigs[Slot].load(std::memory_order_acquire), self, vs, ci, nci);
}
template <size_t Slot>
void STDMETHODCALLTYPE SrvDetour(
    ID3D11DeviceContext* self, UINT startSlot, UINT numViews, ID3D11ShaderResourceView* const* srvs) {
    HandleVSSetSRVsCommon(g_srvOrigs[Slot].load(std::memory_order_acquire), self, startSlot, numViews, srvs);
}
template <size_t Slot>
void STDMETHODCALLTYPE ClearRtvDetour(
    ID3D11DeviceContext* self, ID3D11RenderTargetView* rtv, const FLOAT colorRGBA[4]) {
    HandleClearRtvCommon(g_clearOrigs[Slot].load(std::memory_order_acquire), self, rtv, colorRGBA);
}
template <size_t Slot>
void STDMETHODCALLTYPE ClearViewDetour(
    ID3D11DeviceContext1* self, ID3D11View* view, const FLOAT colorRGBA[4], const D3D11_RECT* rects, UINT numRects) {
    HandleClearViewCommon(g_clearViewOrigs[Slot].load(std::memory_order_acquire), self, view, colorRGBA, rects, numRects);
}

inline PFN_Map GetMapDetourFn(size_t i) {
    static constexpr PFN_Map kTable[kMaxDetourSlots] = {
        &MapDetour<0>, &MapDetour<1>, &MapDetour<2>, &MapDetour<3>,
        &MapDetour<4>, &MapDetour<5>, &MapDetour<6>, &MapDetour<7>,
        &MapDetour<8>, &MapDetour<9>, &MapDetour<10>, &MapDetour<11>,
        &MapDetour<12>, &MapDetour<13>, &MapDetour<14>, &MapDetour<15>,
    };
    return (i < kMaxDetourSlots) ? kTable[i] : nullptr;
}
inline PFN_Unmap GetUnmapDetourFn(size_t i) {
    static constexpr PFN_Unmap kTable[kMaxDetourSlots] = {
        &UnmapDetour<0>, &UnmapDetour<1>, &UnmapDetour<2>, &UnmapDetour<3>,
        &UnmapDetour<4>, &UnmapDetour<5>, &UnmapDetour<6>, &UnmapDetour<7>,
        &UnmapDetour<8>, &UnmapDetour<9>, &UnmapDetour<10>, &UnmapDetour<11>,
        &UnmapDetour<12>, &UnmapDetour<13>, &UnmapDetour<14>, &UnmapDetour<15>,
    };
    return (i < kMaxDetourSlots) ? kTable[i] : nullptr;
}
inline PFN_VSSetShader GetVsDetourFn(size_t i) {
    static constexpr PFN_VSSetShader kTable[kMaxDetourSlots] = {
        &VsDetour<0>, &VsDetour<1>, &VsDetour<2>, &VsDetour<3>,
        &VsDetour<4>, &VsDetour<5>, &VsDetour<6>, &VsDetour<7>,
        &VsDetour<8>, &VsDetour<9>, &VsDetour<10>, &VsDetour<11>,
        &VsDetour<12>, &VsDetour<13>, &VsDetour<14>, &VsDetour<15>,
    };
    return (i < kMaxDetourSlots) ? kTable[i] : nullptr;
}
inline PFN_VSSetShaderResources GetSrvDetourFn(size_t i) {
    static constexpr PFN_VSSetShaderResources kTable[kMaxDetourSlots] = {
        &SrvDetour<0>, &SrvDetour<1>, &SrvDetour<2>, &SrvDetour<3>,
        &SrvDetour<4>, &SrvDetour<5>, &SrvDetour<6>, &SrvDetour<7>,
        &SrvDetour<8>, &SrvDetour<9>, &SrvDetour<10>, &SrvDetour<11>,
        &SrvDetour<12>, &SrvDetour<13>, &SrvDetour<14>, &SrvDetour<15>,
    };
    return (i < kMaxDetourSlots) ? kTable[i] : nullptr;
}
inline PFN_ClearRenderTargetView GetClearDetourFn(size_t i) {
    static constexpr PFN_ClearRenderTargetView kTable[kMaxDetourSlots] = {
        &ClearRtvDetour<0>, &ClearRtvDetour<1>, &ClearRtvDetour<2>, &ClearRtvDetour<3>,
        &ClearRtvDetour<4>, &ClearRtvDetour<5>, &ClearRtvDetour<6>, &ClearRtvDetour<7>,
        &ClearRtvDetour<8>, &ClearRtvDetour<9>, &ClearRtvDetour<10>, &ClearRtvDetour<11>,
        &ClearRtvDetour<12>, &ClearRtvDetour<13>, &ClearRtvDetour<14>, &ClearRtvDetour<15>,
    };
    return (i < kMaxDetourSlots) ? kTable[i] : nullptr;
}
inline PFN_ClearView GetClearViewDetourFn(size_t i) {
    static constexpr PFN_ClearView kTable[kMaxDetourSlots] = {
        &ClearViewDetour<0>, &ClearViewDetour<1>, &ClearViewDetour<2>, &ClearViewDetour<3>,
        &ClearViewDetour<4>, &ClearViewDetour<5>, &ClearViewDetour<6>, &ClearViewDetour<7>,
        &ClearViewDetour<8>, &ClearViewDetour<9>, &ClearViewDetour<10>, &ClearViewDetour<11>,
        &ClearViewDetour<12>, &ClearViewDetour<13>, &ClearViewDetour<14>, &ClearViewDetour<15>,
    };
    return (i < kMaxDetourSlots) ? kTable[i] : nullptr;
}

template <typename FnType>
inline bool InstallDetourSlotLocked(
    void* targetFn,
    std::unordered_set<void*>& hookedSet,
    std::atomic<FnType>* origSlots,
    size_t& count,
    FnType (*getDetour)(size_t),
    const char* logPrefix = nullptr) {
    if (!targetFn || hookedSet.count(targetFn) || g_failedHookFns.count(targetFn) || count >= kMaxDetourSlots) {
        return false;
    }
    size_t slot = count;
    void* orig = nullptr;
    if (MH_CreateHook(targetFn, reinterpret_cast<void*>(getDetour(slot)), &orig) != MH_OK) {
        g_failedHookFns.insert(targetFn);
        return false;
    }
    // Publish trampoline pointer with release semantics BEFORE enabling hook so no thread can see nullptr!
    origSlots[slot].store(reinterpret_cast<FnType>(orig), std::memory_order_release);
    if (MH_EnableHook(targetFn) != MH_OK) {
        MH_RemoveHook(targetFn);
        origSlots[slot].store(nullptr, std::memory_order_release);
        g_failedHookFns.insert(targetFn);
        return false;
    }
    count++;
    hookedSet.insert(targetFn);
    if (logPrefix) {
        char buf[96] = {};
        snprintf(buf, sizeof(buf), "%s #%zu @ %p", logPrefix, count, targetFn);
        Log(buf);
    }
    return true;
}

inline bool PatchSlot(void** vtable, size_t idx, void* hookFn, void*& prevOut) {
    prevOut = vtable[idx];
    if (prevOut == hookFn) return true;
    DWORD oldProt = 0;
    if (!VirtualProtect(&vtable[idx], sizeof(void*), PAGE_READWRITE, &oldProt)) {
        return false;
    }
    vtable[idx] = hookFn;
    DWORD tmp = 0;
    VirtualProtect(&vtable[idx], sizeof(void*), oldProt, &tmp);
    return true;
}

typedef void(STDMETHODCALLTYPE* PFN_OMSetRenderTargets)(
    ID3D11DeviceContext*, UINT, const ID3D11RenderTargetView* const*, ID3D11DepthStencilView*);
// Per-slot trampolines: several context vtables expose OMSetRenderTargets at
// different addresses; a single shared original pointer made detour #1 call
// trampoline #4 and recurse until the stack overflowed (0xc00000fd).
inline std::atomic<PFN_OMSetRenderTargets> g_omrtOrigs[kMaxDetourSlots] = {};
inline size_t g_omrtCount = 0;
inline std::unordered_set<void*> g_hookedOmrtFns;

template <size_t Slot>
void STDMETHODCALLTYPE OmrtDetour(
    ID3D11DeviceContext* self, UINT numViews, const ID3D11RenderTargetView* const* views,
    ID3D11DepthStencilView* depth) {
    auto original = g_omrtOrigs[Slot].load(std::memory_order_acquire);
    if (views) {
        for (UINT i = 0; i < numViews && i < 8; ++i) {
            ID3D11RenderTargetView* v = const_cast<ID3D11RenderTargetView*>(views[i]);
            if (!v) continue;
            ID3D11Resource* res = nullptr;
            v->GetResource(&res);
            if (!res) continue;
            IDXGIResource* dxgiRes = nullptr;
            const bool qi = SUCCEEDED(res->QueryInterface(__uuidof(IDXGIResource), reinterpret_cast<void**>(&dxgiRes))) && dxgiRes;
            HRESULT ph = E_FAIL;
            IDXGISwapChain* sc = nullptr;
            if (qi) {
                ph = dxgiRes->GetParent(__uuidof(IDXGISwapChain), reinterpret_cast<void**>(&sc));
                if (SUCCEEDED(ph) && sc) {
                    HookSwapChainVtable(sc);
                    sc->Release();
                }
                dxgiRes->Release();
            }
            {
                static int omDbg = 0;
                if (omDbg < 6) {
                    omDbg++;
                    D3D11_TEXTURE2D_DESC td{};
                    ID3D11Texture2D* t = nullptr;
                    res->QueryInterface(__uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&t));
                    if (t) { t->GetDesc(&td); t->Release(); }
                    Log("omset view#" + std::to_string(i) + " qi=" + std::to_string((long)qi) +
                        " parent=" + std::to_string((long)ph) + " tex=" + std::to_string(td.Width) + "x" + std::to_string(td.Height));
                }
            }
            res->Release();
        }
    }
    if (original) original(self, numViews, views, depth);
}

inline PFN_OMSetRenderTargets GetOmrtDetourFn(size_t index) {
    static constexpr PFN_OMSetRenderTargets kTable[kMaxDetourSlots] = {
        &OmrtDetour<0>, &OmrtDetour<1>, &OmrtDetour<2>, &OmrtDetour<3>, &OmrtDetour<4>, &OmrtDetour<5>,
        &OmrtDetour<6>, &OmrtDetour<7>, &OmrtDetour<8>, &OmrtDetour<9>, &OmrtDetour<10>, &OmrtDetour<11>,
        &OmrtDetour<12>, &OmrtDetour<13>, &OmrtDetour<14>, &OmrtDetour<15> };
    return (index < kMaxDetourSlots) ? kTable[index] : nullptr;
}

inline void HookOmrtLocked(void* fn) {
    AcquireSRWLockExclusive(&g_d3dLock);
    EnsureMinHookLocked();
    if (g_mhInitialized) {
        InstallDetourSlotLocked(fn, g_hookedOmrtFns, g_omrtOrigs, g_omrtCount, &GetOmrtDetourFn,
                                "MinHook detoured OMSetRenderTargets");
    }
    ReleaseSRWLockExclusive(&g_d3dLock);
}

inline void HookContextMethods(ID3D11DeviceContext* ctx) {
    if (!ctx) return;
    void** vtbl = *reinterpret_cast<void***>(ctx);
    HookOmrtLocked(vtbl[kIdxCtxOMSetRenderTargets]);
    void* fnDraw = vtbl[kIdxCtxDraw];
    void* fnDrawInstanced = vtbl[kIdxCtxDrawInstanced];
    void* fnMap = vtbl[kIdxCtxMap];
    void* fnUnmap = vtbl[kIdxCtxUnmap];
    void* fnVs = vtbl[kIdxCtxVSSetShader];
    void* fnSrv = vtbl[kIdxCtxVSSetShaderResources];
    void* fnClear = vtbl[kIdxCtxClearRenderTargetView];
    void* fnClearView = nullptr;
    ID3D11DeviceContext1* ctx1 = nullptr;
    if (SUCCEEDED(ctx->QueryInterface(__uuidof(ID3D11DeviceContext1), reinterpret_cast<void**>(&ctx1))) && ctx1) {
        void** vtbl1 = *reinterpret_cast<void***>(ctx1);
        fnClearView = vtbl1[kIdxCtx1ClearView];
        ctx1->Release();
    }

    auto isDone = [](void* fn, const std::unordered_set<void*>& set) {
        return !fn || set.count(fn) != 0 || g_failedHookFns.count(fn) != 0;
    };

    AcquireSRWLockShared(&g_d3dLock);
    bool allHandled = isDone(fnDraw, g_hookedDrawFns) && isDone(fnDrawInstanced, g_hookedDrawInstancedFns) &&
                      isDone(fnMap, g_hookedMapFns) &&
                      isDone(fnUnmap, g_hookedUnmapFns) &&
                      isDone(fnVs, g_hookedVsFns) &&
                      isDone(fnSrv, g_hookedSrvFns) &&
                      isDone(fnClear, g_hookedClearFns) &&
                      isDone(fnClearView, g_hookedClearViewFns);
    ReleaseSRWLockShared(&g_d3dLock);
    if (allHandled) return;

    AcquireSRWLockExclusive(&g_d3dLock);
    EnsureMinHookLocked();
    if (g_mhInitialized) {
        InstallDetourSlotLocked(fnDraw, g_hookedDrawFns, g_drawOrigs, g_drawCount, &GetDrawDetourFn);
        InstallDetourSlotLocked(fnDrawInstanced, g_hookedDrawInstancedFns, g_drawInstancedOrigs, g_drawInstancedCount, &GetDrawInstancedDetourFn);
        InstallDetourSlotLocked(fnMap, g_hookedMapFns, g_mapOrigs, g_mapCount, &GetMapDetourFn, "MinHook detoured d3d11 Map");
        InstallDetourSlotLocked(fnUnmap, g_hookedUnmapFns, g_unmapOrigs, g_unmapCount, &GetUnmapDetourFn);
        InstallDetourSlotLocked(fnVs, g_hookedVsFns, g_vsOrigs, g_vsCount, &GetVsDetourFn);
        InstallDetourSlotLocked(fnSrv, g_hookedSrvFns, g_srvOrigs, g_srvCount, &GetSrvDetourFn);
        InstallDetourSlotLocked(fnClear, g_hookedClearFns, g_clearOrigs, g_clearCount, &GetClearDetourFn);
        InstallDetourSlotLocked(fnClearView, g_hookedClearViewFns, g_clearViewOrigs, g_clearViewCount, &GetClearViewDetourFn);
    }
    ReleaseSRWLockExclusive(&g_d3dLock);
}

inline HRESULT STDMETHODCALLTYPE Hooked_CreateBuffer(
    ID3D11Device* self, const D3D11_BUFFER_DESC* desc, const D3D11_SUBRESOURCE_DATA* initData, ID3D11Buffer** ppBuffer) {
    DevOrigVtbl orig = GetDevOrig(self);
    if (!orig.createBuffer) return E_FAIL;
    HRESULT hr = orig.createBuffer(self, desc, initData, ppBuffer);
    if (g_hookDepth > 0) return hr;
    if (SUCCEEDED(hr) && desc && ppBuffer && *ppBuffer) {
        AcquireSRWLockExclusive(&g_d3dLock);
        g_monoBufferByteWidths.erase(*ppBuffer);
        g_quadBufferGeneration.erase(*ppBuffer);
        ReleaseSRWLockExclusive(&g_d3dLock);
        if ((desc->MiscFlags & D3D11_RESOURCE_MISC_BUFFER_STRUCTURED) && orig.getImmediateContext) {
            ID3D11DeviceContext* ctx = nullptr;
            orig.getImmediateContext(self, &ctx);
            if (ctx) { HookContextMethods(ctx); ctx->Release(); }
        }
    }
    return hr;
}

inline HRESULT STDMETHODCALLTYPE Hooked_CreateVertexShader(
    ID3D11Device* self, const void* pShaderBytecode, SIZE_T bytecodeLength,
    ID3D11ClassLinkage* pClassLinkage, ID3D11VertexShader** ppVertexShader) {
    DevOrigVtbl orig = GetDevOrig(self);
    if (!orig.createVertexShader) return E_FAIL;
    HRESULT hr = orig.createVertexShader(self, pShaderBytecode, bytecodeLength, pClassLinkage, ppVertexShader);
    if (g_hookDepth > 0) return hr;
    if (SUCCEEDED(hr) && ppVertexShader && *ppVertexShader) {
        UINT quadSlot = D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT;
        BufferKind kind = InspectVertexShader(pShaderBytecode, bytecodeLength, &quadSlot);
        AcquireSRWLockExclusive(&g_d3dLock);
        if (kind != BufferKind::Unknown) {
            g_vsKinds[*ppVertexShader] = kind;
            if (kind == BufferKind::Quads) g_quadShaderSlots[*ppVertexShader] = quadSlot;
        } else {
            g_vsKinds.erase(*ppVertexShader);
        }
        ReleaseSRWLockExclusive(&g_d3dLock);
        if (kind != BufferKind::Unknown && orig.getImmediateContext) {
            ID3D11DeviceContext* ctx = nullptr;
            orig.getImmediateContext(self, &ctx);
            if (ctx) { HookContextMethods(ctx); ctx->Release(); }
        }
    }
    return hr;
}

inline void STDMETHODCALLTYPE Hooked_GetImmediateContext(ID3D11Device* self, ID3D11DeviceContext** ppImmediateContext) {
    DevOrigVtbl orig = GetDevOrig(self);
    if (!orig.getImmediateContext) return;
    orig.getImmediateContext(self, ppImmediateContext);
    if (g_hookDepth == 0 && ppImmediateContext && *ppImmediateContext) HookContextMethods(*ppImmediateContext);
}

inline BOOL STDMETHODCALLTYPE Hooked_SetMultithreadProtected(IUnknown* self, BOOL bMTProtect) {
    void** vtbl = *reinterpret_cast<void***>(self);
    PFN_SetMultithreadProtected orig = nullptr;
    AcquireSRWLockShared(&g_d3dLock);
    auto it = g_mtOrigs.find(vtbl);
    if (it != g_mtOrigs.end()) orig = it->second;
    ReleaseSRWLockShared(&g_d3dLock);
    BOOL prev = orig ? orig(self, bMTProtect) : FALSE;

    if (g_hookDepth > 0) return prev;
    ID3D11DeviceContext* ctx = nullptr;
    if (SUCCEEDED(self->QueryInterface(__uuidof(ID3D11DeviceContext), reinterpret_cast<void**>(&ctx))) && ctx) {
        HookContextMethods(ctx);
        ctx->Release();
    } else {
        ID3D11Device* dev = nullptr;
        if (SUCCEEDED(self->QueryInterface(__uuidof(ID3D11Device), reinterpret_cast<void**>(&dev))) && dev) {
            DevOrigVtbl devOrig = GetDevOrig(dev);
            if (devOrig.getImmediateContext) {
                devOrig.getImmediateContext(dev, &ctx);
                if (ctx) { HookContextMethods(ctx); ctx->Release(); }
            }
            dev->Release();
        }
    }
    return prev;
}

inline void HookMultithreadInterface(IUnknown* obj) {
    if (!obj) return;
    static const GUID kIidD3D10Multithread = {
        0x9B7E4E00, 0x342C, 0x4106, {0xA1, 0x9F, 0x4F, 0x27, 0x04, 0xF6, 0x89, 0xF0}};
    IUnknown* mt = nullptr;
    if (SUCCEEDED(obj->QueryInterface(kIidD3D10Multithread, reinterpret_cast<void**>(&mt))) && mt) {
        void** vtbl = *reinterpret_cast<void***>(mt);
        AcquireSRWLockExclusive(&g_d3dLock);
        if (g_mtOrigs.find(vtbl) == g_mtOrigs.end()) {
            void* prev = nullptr;
            if (PatchSlot(vtbl, kIdxMtSetMultithreadProtected, reinterpret_cast<void*>(&Hooked_SetMultithreadProtected), prev)) {
                g_mtOrigs[vtbl] = reinterpret_cast<PFN_SetMultithreadProtected>(prev);
            }
        }
        ReleaseSRWLockExclusive(&g_d3dLock);
        mt->Release();
    }
}

// Every vtable hook here is installed once per vtable. Another tool (Sunbird's
// desktop themes) may patch the same slot after us; re-hooking would save its
// hook as our "original" while it holds ours, and the two would recurse forever.
inline void HookDeviceVtable(ID3D11Device* dev) {
    if (!dev) return;
    void** vtbl = *reinterpret_cast<void***>(dev);
    AcquireSRWLockExclusive(&g_d3dLock);
    if (g_devOrigs.find(vtbl) == g_devOrigs.end()) {
        DevOrigVtbl orig{};
        void* p1 = nullptr;
        void* p2 = nullptr;
        void* p3 = nullptr;
        if (PatchSlot(vtbl, kIdxDevCreateBuffer, reinterpret_cast<void*>(&Hooked_CreateBuffer), p1) &&
            PatchSlot(vtbl, kIdxDevCreateVertexShader, reinterpret_cast<void*>(&Hooked_CreateVertexShader), p2) &&
            PatchSlot(vtbl, kIdxDevGetImmediateContext, reinterpret_cast<void*>(&Hooked_GetImmediateContext), p3)) {
            orig.createBuffer = reinterpret_cast<PFN_CreateBuffer>(p1);
            orig.createVertexShader = reinterpret_cast<PFN_CreateVertexShader>(p2);
            orig.getImmediateContext = reinterpret_cast<PFN_GetImmediateContext>(p3);
            g_devOrigs[vtbl] = orig;
            Log("Hooked ID3D11Device vtable");
        }
    }
    ReleaseSRWLockExclusive(&g_d3dLock);
    HookMultithreadInterface(dev);
}

inline void TrackSwapChainBackBuffer(IDXGISwapChain* sc) {
    if (!sc) return;
    DXGI_SWAP_CHAIN_DESC description{};
    if (SUCCEEDED(sc->GetDesc(&description)) && description.OutputWindow) {
        AcquireSRWLockExclusive(&g_d3dLock); g_swapChainWindows[sc] = description.OutputWindow; ReleaseSRWLockExclusive(&g_d3dLock);
    }
    ID3D11Texture2D* bb = nullptr;
    if (SUCCEEDED(sc->GetBuffer(0, __uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&bb))) && bb) {
        D3D11_TEXTURE2D_DESC td{};
        bb->GetDesc(&td);
        if (td.Width >= 400 && td.Height >= 300) {
            AcquireSRWLockExclusive(&g_d3dLock);
            auto prevIt = g_swapChainCurrentBB.find(sc);
            if (prevIt != g_swapChainCurrentBB.end() && prevIt->second != bb) {
                g_swapChainBackBuffers.erase(prevIt->second);
                g_frameEvidence.erase(prevIt->second);
                g_frameEvidence.erase(bb);
            }
            g_swapChainCurrentBB[sc] = bb;
            g_swapChainBackBuffers.insert(bb);
            // Update active viewport directly from the presenting main swapchain so shrink/un-maximize stays accurate
            if (td.Width >= 600 && td.Height >= 400) {
                g_viewportW = td.Width;
                g_viewportH = td.Height;
            }
            ReleaseSRWLockExclusive(&g_d3dLock);
        }
        bb->Release();
    }
}

inline void AcknowledgeFrame(IDXGISwapChain* swapchain, ID3D11Resource* buffer, HRESULT result, UINT flags, uint64_t generation) {
    if (!generation || generation != g_generation.load() || (flags & DXGI_PRESENT_TEST)) return;
    DXGI_SWAP_CHAIN_DESC description{};
    HWND window = SUCCEEDED(swapchain->GetDesc(&description)) ? description.OutputWindow : nullptr;
    if (!window) {
        AcquireSRWLockShared(&g_d3dLock); const auto known = g_swapChainWindows.find(swapchain);
        if (known != g_swapChainWindows.end()) window = known->second; ReleaseSRWLockShared(&g_d3dLock);
    }
    const HWND selected = g_statusWindow.load();
    // An unassociated composition swapchain must not inherit a guessed main HWND.
    if (!selected) { g_frameWaitReason.store("no-selected-window"); return; }
    if (!window) { g_frameWaitReason.store("unassociated-composition"); return; }
    if (window != selected) { g_frameWaitReason.store("different-window"); return; }
    DWORD owner = 0; GetWindowThreadProcessId(window, &owner); RECT bounds{};
    if (owner != GetCurrentProcessId() || !IsWindowVisible(window) || IsIconic(window) ||
        !GetClientRect(window, &bounds) || bounds.right <= 0 || bounds.bottom <= 0) return;
    FrameEvidence evidence;
    AcquireSRWLockExclusive(&g_d3dLock);
    const auto found = g_frameEvidence.find(buffer);
    if (found != g_frameEvidence.end()) { evidence = found->second; g_frameEvidence.erase(found); }
    ReleaseSRWLockExclusive(&g_d3dLock);
    if (FAILED(result)) {
        g_presentedGeneration.store(0); g_presentErrorHr.store(result); g_presentErrorGeneration.store(generation); return;
    }
    if (result != S_OK) return;
    if (g_requiresWallpaper.load() && evidence.imageRevision == generation && evidence.image == g_requiredImageGeneration.load() && evidence.imageError) {
        g_presentedGeneration.store(0); g_primaryImageErrorCode.store(evidence.imageError); g_primaryImageErrorHr.store(evidence.imageHr);
        g_primaryImageErrorGeneration.store(generation); return;
    }
    if (g_requiresQuads.load() && evidence.quad != generation) { g_frameWaitReason.store("no-current-quad-draw"); return; }
    if (g_requiresWallpaper.load() && (evidence.wallpaper != generation || evidence.image != g_requiredImageGeneration.load())) { g_frameWaitReason.store("no-current-wallpaper-draw"); return; }
    if (generation == g_generation.load()) {
        g_presentErrorGeneration.store(0); g_primaryImageErrorGeneration.store(0); g_frameWaitReason.store("presented"); g_presentedGeneration.store(generation);
    }
}
// EndDraw completes a surface update, but does not establish the target HWND,
// active revision, image generation or a subsequent device commit. Preserve
// this observation as diagnostics only. It must never promote a revision.
inline void AcknowledgeCompositionFrame(bool wallpaperDrawn) {
    const auto generation = g_generation.load();
    if (!generation || g_presentedGeneration.load() == generation) return;
    g_frameWaitReason.store(wallpaperDrawn ? "composition-wallpaper-unverified" : "composition-surface-unverified");
}
inline ID3D11Resource* CaptureBackbuffer(IDXGISwapChain* swapchain) {
    ID3D11Texture2D* texture = nullptr;
    swapchain->GetBuffer(0, __uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&texture));
    return texture;
}

inline HRESULT STDMETHODCALLTYPE Hooked_SwapChainPresent(IDXGISwapChain* self, UINT syncInterval, UINT flags) {
    g_presentCalls.fetch_add(1, std::memory_order_relaxed);
    void** vtbl = *reinterpret_cast<void***>(self);
    PFN_SwapChainPresent orig = nullptr;
    AcquireSRWLockShared(&g_d3dLock);
    auto it = g_presentOrigs.find(vtbl);
    if (it != g_presentOrigs.end()) orig = it->second;
    ReleaseSRWLockShared(&g_d3dLock);

    TrackSwapChainBackBuffer(self);

    ID3D11Device* dev = nullptr;
    if (SUCCEEDED(self->GetDevice(__uuidof(ID3D11Device), reinterpret_cast<void**>(&dev))) && dev) {
        ID3D11DeviceContext* ctx = nullptr;
        DevOrigVtbl devOrig = GetDevOrig(dev);
        if (devOrig.getImmediateContext) devOrig.getImmediateContext(dev, &ctx);
        else dev->GetImmediateContext(&ctx);
        if (ctx) { HookContextMethods(ctx); ctx->Release(); }
        dev->Release();
    }
    const uint64_t generation = g_generation.load();
    ID3D11Resource* buffer = CaptureBackbuffer(self);
    {
        static unsigned nPresent = 0;
        if ((++nPresent) % 60 == 1) {
            Log("present hook #" + std::to_string(nPresent) + " loaded=" +
                std::to_string(phoenix_plugin_surface::IsLoaded() ? 1 : 0) +
                " buffer=" + std::to_string(buffer ? 1 : 0));
        }
    }
    // Plugin UI composites on top of the finished gpui frame, right before the
    // swapchain presents — part of the client's rendered output, no overlay window.
    if (phoenix_plugin_surface::IsLoaded() && buffer) {
        static std::atomic_flag presentDrawAnnounced = ATOMIC_FLAG_INIT;
        if (!presentDrawAnnounced.test_and_set()) Log("plugin surface present-draw active");
        ID3D11Device* ovDev = nullptr;
        if (SUCCEEDED(self->GetDevice(__uuidof(ID3D11Device), reinterpret_cast<void**>(&ovDev))) && ovDev) {
            ID3D11DeviceContext* ovCtx = nullptr;
            ovDev->GetImmediateContext(&ovCtx);
            if (ovCtx) {
                ID3D11Texture2D* ovTex = nullptr;
                if (SUCCEEDED(buffer->QueryInterface(__uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&ovTex))) && ovTex) {
                    phoenix_plugin_surface::RenderToTexture(ovDev, ovCtx, ovTex);
                    ovTex->Release();
                }
                ovCtx->Release();
            }
            ovDev->Release();
        }
    }
    const HRESULT result = orig ? orig(self, syncInterval, flags) : E_FAIL;
    AcknowledgeFrame(self, buffer, result, flags, generation);
    if (buffer) buffer->Release();
    return result;
}

inline HRESULT STDMETHODCALLTYPE Hooked_SwapChainPresent1(IDXGISwapChain1* self, UINT syncInterval, UINT flags, const DXGI_PRESENT_PARAMETERS* parameters) {
    g_present1Calls.fetch_add(1, std::memory_order_relaxed);
    void** table = *reinterpret_cast<void***>(self);
    PFN_SwapChainPresent1 original = nullptr;
    AcquireSRWLockShared(&g_d3dLock);
    auto entry = g_present1Origs.find(table);
    if (entry != g_present1Origs.end()) original = entry->second;
    ReleaseSRWLockShared(&g_d3dLock);
    TrackSwapChainBackBuffer(self);
    const uint64_t generation = g_generation.load();
    ID3D11Resource* buffer = CaptureBackbuffer(self);
    // Plugin UI composites on top of the finished gpui frame (Present1 path).
    if (phoenix_plugin_surface::IsLoaded() && buffer) {
        static std::atomic_flag presentDrawAnnounced = ATOMIC_FLAG_INIT;
        if (!presentDrawAnnounced.test_and_set()) Log("plugin surface present-draw active");
        ID3D11Device* ovDev = nullptr;
        if (SUCCEEDED(self->GetDevice(__uuidof(ID3D11Device), reinterpret_cast<void**>(&ovDev))) && ovDev) {
            ID3D11DeviceContext* ovCtx = nullptr;
            ovDev->GetImmediateContext(&ovCtx);
            if (ovCtx) {
                ID3D11Texture2D* ovTex = nullptr;
                if (SUCCEEDED(buffer->QueryInterface(__uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&ovTex))) && ovTex) {
                    phoenix_plugin_surface::RenderToTexture(ovDev, ovCtx, ovTex);
                    ovTex->Release();
                }
                ovCtx->Release();
            }
            ovDev->Release();
        }
    }
    const HRESULT result = original ? original(self, syncInterval, flags, parameters) : E_FAIL;
    AcknowledgeFrame(self, buffer, result, flags, generation);
    if (buffer) buffer->Release();
    return result;
}

inline void HookSwapChainVtable(IDXGISwapChain* sc) {
    { static bool a = false; if (!a) { a = true; Log("HookSwapChainVtable called"); } }
    if (!sc) return;
    AcquireSRWLockExclusive(&g_d3dLock); g_swapChainWindows.erase(sc); ReleaseSRWLockExclusive(&g_d3dLock);
    TrackSwapChainBackBuffer(sc);
    void** vtbl = *reinterpret_cast<void***>(sc);
    AcquireSRWLockExclusive(&g_d3dLock);
    if (g_presentOrigs.find(vtbl) == g_presentOrigs.end()) {
        void* prev = nullptr;
        if (PatchSlot(vtbl, kIdxSwapChainPresent, reinterpret_cast<void*>(&Hooked_SwapChainPresent), prev)) {
            g_presentOrigs[vtbl] = reinterpret_cast<PFN_SwapChainPresent>(prev);
        }
    }
    ReleaseSRWLockExclusive(&g_d3dLock);
    IDXGISwapChain1* version1 = nullptr;
    if (SUCCEEDED(sc->QueryInterface(__uuidof(IDXGISwapChain1), reinterpret_cast<void**>(&version1))) && version1) {
        void** table1 = *reinterpret_cast<void***>(version1);
        AcquireSRWLockExclusive(&g_d3dLock);
        if (g_present1Origs.find(table1) == g_present1Origs.end()) {
            void* previous = nullptr;
            if (PatchSlot(table1, kIdxSwapChainPresent1, reinterpret_cast<void*>(&Hooked_SwapChainPresent1), previous)) g_present1Origs[table1] = reinterpret_cast<PFN_SwapChainPresent1>(previous);
        }
        ReleaseSRWLockExclusive(&g_d3dLock);
        version1->Release();
    }
}

inline HRESULT STDMETHODCALLTYPE Hooked_CreateSwapChain(
    IDXGIFactory* self, IUnknown* device, DXGI_SWAP_CHAIN_DESC* description, IDXGISwapChain** output) {

    static bool aCreateSwapChain = false; if (!aCreateSwapChain) { aCreateSwapChain = true; Log("CreateSwapChain called"); }    const auto table = *reinterpret_cast<void***>(self);
    PFN_CreateSwapChain original = nullptr;
    AcquireSRWLockShared(&g_d3dLock);
    const auto found = g_factoryOrigs.find(table);
    if (found != g_factoryOrigs.end()) original = found->second.createLegacy;
    ReleaseSRWLockShared(&g_d3dLock);
    if (!original) return E_FAIL;
    const HRESULT result = original(self,device,description,output);
    if (SUCCEEDED(result) && output && *output) {
        g_legacyChains.fetch_add(1); HookSwapChainVtable(*output);
        if (description && description->OutputWindow) {
            AcquireSRWLockExclusive(&g_d3dLock);
            g_swapChainWindows[*output] = description->OutputWindow;
            ReleaseSRWLockExclusive(&g_d3dLock);
        }
    }
    return result;
}

inline HRESULT STDMETHODCALLTYPE Hooked_CreateSwapChainForHwnd(
    IDXGIFactory2* self, IUnknown* pDevice, HWND hWnd, const DXGI_SWAP_CHAIN_DESC1* pDesc,
    const DXGI_SWAP_CHAIN_FULLSCREEN_DESC* pFullscreenDesc, IDXGIOutput* pRestrictToOutput,
    IDXGISwapChain1** ppSwapChain) {

    static bool aCreateSwapChainForHwnd = false; if (!aCreateSwapChainForHwnd) { aCreateSwapChainForHwnd = true; Log("CreateSwapChainForHwnd called"); }    void** vtbl = *reinterpret_cast<void***>(self);
    FactoryOrigVtbl orig{};
    AcquireSRWLockShared(&g_d3dLock);
    auto it = g_factoryOrigs.find(vtbl);
    if (it != g_factoryOrigs.end()) orig = it->second;
    ReleaseSRWLockShared(&g_d3dLock);
    if (!orig.createForHwnd) return E_FAIL;

    HRESULT hr = orig.createForHwnd(self, pDevice, hWnd, pDesc, pFullscreenDesc, pRestrictToOutput, ppSwapChain);
    if (SUCCEEDED(hr) && ppSwapChain && *ppSwapChain) { g_hwndChains.fetch_add(1); HookSwapChainVtable(*ppSwapChain); }
    return hr;
}

inline HRESULT STDMETHODCALLTYPE Hooked_CreateSwapChainForCoreWindow(
    IDXGIFactory2* self, IUnknown* device, IUnknown* window, const DXGI_SWAP_CHAIN_DESC1* description,
    IDXGIOutput* output, IDXGISwapChain1** swapchain) {

    static bool aCreateSwapChainForCoreWindow = false; if (!aCreateSwapChainForCoreWindow) { aCreateSwapChainForCoreWindow = true; Log("CreateSwapChainForCoreWindow called"); }    g_coreWindowCalls.fetch_add(1);
    const auto table = *reinterpret_cast<void***>(self); PFN_CreateSwapChainForCoreWindow original = nullptr;
    AcquireSRWLockShared(&g_d3dLock);
    const auto found = g_factoryOrigs.find(table);
    if (found != g_factoryOrigs.end()) original = found->second.createForCoreWindow;
    ReleaseSRWLockShared(&g_d3dLock);
    if (!original) return E_FAIL;
    const HRESULT result = original(self,device,window,description,output,swapchain);
    if (SUCCEEDED(result) && swapchain && *swapchain) { g_coreWindowChains.fetch_add(1); HookSwapChainVtable(*swapchain); }
    // CoreWindow is an IUnknown, never an HWND. Existing presentation checks
    // still require a verified selected-window association.
    return result;
}

inline HRESULT STDMETHODCALLTYPE Hooked_CreateSwapChainForComposition(
    IDXGIFactory2* self, IUnknown* pDevice, const DXGI_SWAP_CHAIN_DESC1* pDesc,
    IDXGIOutput* pRestrictToOutput, IDXGISwapChain1** ppSwapChain) {

    static bool aCreateSwapChainForComposition = false; if (!aCreateSwapChainForComposition) { aCreateSwapChainForComposition = true; Log("CreateSwapChainForComposition called"); }    void** vtbl = *reinterpret_cast<void***>(self);
    FactoryOrigVtbl orig{};
    AcquireSRWLockShared(&g_d3dLock);
    auto it = g_factoryOrigs.find(vtbl);
    if (it != g_factoryOrigs.end()) orig = it->second;
    ReleaseSRWLockShared(&g_d3dLock);
    if (!orig.createForComp) return E_FAIL;

    HRESULT hr = orig.createForComp(self, pDevice, pDesc, pRestrictToOutput, ppSwapChain);
    if (SUCCEEDED(hr) && ppSwapChain && *ppSwapChain) { g_compositionChains.fetch_add(1); HookSwapChainVtable(*ppSwapChain); }
    return hr;
}

inline void HookDxgiFactoryTable(IUnknown* factory, bool modern = true) {
    if (!factory) return;
    void** vtbl = *reinterpret_cast<void***>(factory);
    AcquireSRWLockExclusive(&g_d3dLock);
    const auto existing = g_factoryOrigs.find(vtbl);
    FactoryOrigVtbl orig = existing != g_factoryOrigs.end() ? existing->second : FactoryOrigVtbl{};
    bool attempted = false, succeeded = true;
    if (!orig.legacyAttempted) {
        attempted = true; orig.legacyAttempted = true;
        orig.createLegacy = reinterpret_cast<PFN_CreateSwapChain>(vtbl[kIdxFactoryCreateSwapChain]);
        if (!orig.createLegacy || orig.createLegacy == &Hooked_CreateSwapChain) { orig.createLegacy = nullptr; succeeded = false; }
        else { void* previous = nullptr; const bool patched = PatchSlot(vtbl,kIdxFactoryCreateSwapChain,reinterpret_cast<void*>(&Hooked_CreateSwapChain),previous);
            if (patched) orig.createLegacy = reinterpret_cast<PFN_CreateSwapChain>(previous); else succeeded = false; }
    }
    // Base Factory/Factory1 tables are shorter. Read slots15/16/24 only after a
    // successful QueryInterface for a Factory2-or-newer interface.
    if (modern && !orig.modernAttempted) {
        attempted = true; orig.modernAttempted = true;
        orig.createForHwnd = reinterpret_cast<PFN_CreateSwapChainForHwnd>(vtbl[kIdxFactoryCreateSwapChainForHwnd]);
        orig.createForCoreWindow = reinterpret_cast<PFN_CreateSwapChainForCoreWindow>(vtbl[kIdxFactoryCreateSwapChainForCoreWindow]);
        orig.createForComp = reinterpret_cast<PFN_CreateSwapChainForComposition>(vtbl[kIdxFactoryCreateSwapChainForComposition]);
        if (!orig.createForHwnd || orig.createForHwnd == &Hooked_CreateSwapChainForHwnd) { orig.createForHwnd = nullptr; succeeded = false; }
        else { void* previous = nullptr; const bool patched = PatchSlot(vtbl,kIdxFactoryCreateSwapChainForHwnd,reinterpret_cast<void*>(&Hooked_CreateSwapChainForHwnd),previous);
            if (patched) orig.createForHwnd = reinterpret_cast<PFN_CreateSwapChainForHwnd>(previous); else succeeded = false; }
        if (!orig.createForCoreWindow || orig.createForCoreWindow == &Hooked_CreateSwapChainForCoreWindow) { orig.createForCoreWindow = nullptr; succeeded = false; }
        else { void* previous = nullptr; const bool patched = PatchSlot(vtbl,kIdxFactoryCreateSwapChainForCoreWindow,reinterpret_cast<void*>(&Hooked_CreateSwapChainForCoreWindow),previous);
            if (patched) orig.createForCoreWindow = reinterpret_cast<PFN_CreateSwapChainForCoreWindow>(previous); else succeeded = false; }
        if (!orig.createForComp || orig.createForComp == &Hooked_CreateSwapChainForComposition) { orig.createForComp = nullptr; succeeded = false; }
        else { void* previous = nullptr; const bool patched = PatchSlot(vtbl,kIdxFactoryCreateSwapChainForComposition,reinterpret_cast<void*>(&Hooked_CreateSwapChainForComposition),previous);
            if (patched) orig.createForComp = reinterpret_cast<PFN_CreateSwapChainForComposition>(previous); else succeeded = false; }
    }
    if (attempted) {
        // Publish per-table originals even after a partial patch, while callers
        // are still blocked on this lock. Never re-hook an attempted slot.
        g_factoryOrigs[vtbl] = orig;
        if (succeeded) { g_factoryHooks.fetch_add(1); Log("Hooked DXGI factory swapchain methods on an observed interface table"); }
        else { g_factoryHookFailures.fetch_add(1); Log("DXGI factory table patch incomplete; original forwarding retained"); }
    }
    ReleaseSRWLockExclusive(&g_d3dLock);
}
inline HRESULT STDMETHODCALLTYPE Hooked_CreateSwapChainForCompositionSurfaceHandle(
    IDXGIFactoryMedia* self, IUnknown* device, HANDLE surface, const DXGI_SWAP_CHAIN_DESC1* description,
    IDXGIOutput* restrictToOutput, IDXGISwapChain1** output) {

    static bool aCreateSwapChainForCompositionSurfaceHandle = false; if (!aCreateSwapChainForCompositionSurfaceHandle) { aCreateSwapChainForCompositionSurfaceHandle = true; Log("CreateSwapChainForCompositionSurfaceHandle called"); }    g_mediaCalls.fetch_add(1);
    const auto table = *reinterpret_cast<void***>(self);
    PFN_CreateSwapChainForCompositionSurfaceHandle original = nullptr;
    AcquireSRWLockShared(&g_d3dLock); const auto found = g_factoryMediaOrigs.find(table);
    if (found != g_factoryMediaOrigs.end()) original = found->second; ReleaseSRWLockShared(&g_d3dLock);
    if (!original) { g_mediaLastHr.store(E_FAIL); return E_FAIL; }
    const HRESULT result = original(self,device,surface,description,restrictToOutput,output); g_mediaLastHr.store(result);
    if (SUCCEEDED(result) && output && *output) {
        g_mediaChains.fetch_add(1); HookSwapChainVtable(*output);
        if (surface) { AcquireSRWLockExclusive(&g_d3dLock); g_swapChainSurfaceHandles[*output] = surface; ReleaseSRWLockExclusive(&g_d3dLock); g_mediaHandles.fetch_add(1); }
    }
    return result;
}
inline void HookDxgiFactoryMediaTable(IUnknown* factory) {
    if (!factory) return;
    const auto table = *reinterpret_cast<void***>(factory);
    AcquireSRWLockExclusive(&g_d3dLock);
    if (g_factoryMediaOrigs.find(table) == g_factoryMediaOrigs.end()) {
        auto original = reinterpret_cast<PFN_CreateSwapChainForCompositionSurfaceHandle>(table[3]);
        if (!original || original == &Hooked_CreateSwapChainForCompositionSurfaceHandle) g_mediaFailures.fetch_add(1);
        else {
            void* previous = nullptr;
            const bool patched = PatchSlot(table,3,reinterpret_cast<void*>(&Hooked_CreateSwapChainForCompositionSurfaceHandle),previous);
            if (patched) original = reinterpret_cast<PFN_CreateSwapChainForCompositionSurfaceHandle>(previous);
            g_factoryMediaOrigs[table] = original;
            if (patched) g_mediaHooks.fetch_add(1); else g_mediaFailures.fetch_add(1);
        }
    }
    ReleaseSRWLockExclusive(&g_d3dLock);
}
inline void RecordOriginalFactoryInterface(REFIID requested, IUnknown* returned) {
    if (!returned) return;
    const IID interfaces[] = { __uuidof(IDXGIFactory),__uuidof(IDXGIFactory1),__uuidof(IDXGIFactory2),__uuidof(IDXGIFactory3),__uuidof(IDXGIFactory4),__uuidof(IDXGIFactory5),__uuidof(IDXGIFactory6),__uuidof(IDXGIFactory7) };
    int level = -1, index = 0;
    for (const auto& iid : interfaces) { if (IsEqualIID(requested,iid)) level = index; ++index; }
    g_factoryRequestedLevel.store(level);
    g_originalFactoryKnownBefore.store(false); g_originalFactoryRecorded.store(false); g_originalFactoryFullyHooked.store(false);
    if (level < 0) { g_factoryUnknownRequests.fetch_add(1); return; }
    g_factoryRequestedLevels.fetch_or(static_cast<uint32_t>(1u << level));
    const auto table = *reinterpret_cast<void***>(returned);
    AcquireSRWLockShared(&g_d3dLock); g_originalFactoryKnownBefore.store(g_factoryOrigs.find(table) != g_factoryOrigs.end()); ReleaseSRWLockShared(&g_d3dLock);
    // The requested IID is the ABI authority for this exact returned pointer.
    // QI can expose a proxy table different from the one the caller will use.
    HookDxgiFactoryTable(returned,level >= 2);
    AcquireSRWLockShared(&g_d3dLock);
    const auto found = g_factoryOrigs.find(table); const bool recorded = found != g_factoryOrigs.end();
    bool complete = recorded && found->second.createLegacy && table[kIdxFactoryCreateSwapChain] == reinterpret_cast<void*>(&Hooked_CreateSwapChain);
    if (complete && level >= 2) complete = found->second.createForHwnd && found->second.createForCoreWindow && found->second.createForComp &&
        table[kIdxFactoryCreateSwapChainForHwnd] == reinterpret_cast<void*>(&Hooked_CreateSwapChainForHwnd) &&
        table[kIdxFactoryCreateSwapChainForCoreWindow] == reinterpret_cast<void*>(&Hooked_CreateSwapChainForCoreWindow) &&
        table[kIdxFactoryCreateSwapChainForComposition] == reinterpret_cast<void*>(&Hooked_CreateSwapChainForComposition);
    g_originalFactoryRecorded.store(recorded); g_originalFactoryFullyHooked.store(complete);
    ReleaseSRWLockShared(&g_d3dLock);
}
inline void HookDxgiFactory(IUnknown* unk) {
    if (!unk) return;
    g_factoryHookAttempts.fetch_add(1);
    const IID interfaces[] = {
        __uuidof(IDXGIFactory2), __uuidof(IDXGIFactory3), __uuidof(IDXGIFactory4),
        __uuidof(IDXGIFactory5), __uuidof(IDXGIFactory6), __uuidof(IDXGIFactory7)
    };
    bool supported = false;
    for (const auto& iid : interfaces) {
        IUnknown* view = nullptr;
        if (SUCCEEDED(unk->QueryInterface(iid, reinterpret_cast<void**>(&view))) && view) {
            supported = true; HookDxgiFactoryTable(view,true); view->Release();
        }
    }
    const IID legacyInterfaces[] = { __uuidof(IDXGIFactory), __uuidof(IDXGIFactory1) };
    for (const auto& iid : legacyInterfaces) {
        IUnknown* view = nullptr;
        if (SUCCEEDED(unk->QueryInterface(iid,reinterpret_cast<void**>(&view))) && view) {
            supported = true; HookDxgiFactoryTable(view,false); view->Release();
        }
    }
    g_mediaQueries.fetch_add(1);
    IDXGIFactoryMedia* media = nullptr;
    if (SUCCEEDED(unk->QueryInterface(__uuidof(IDXGIFactoryMedia),reinterpret_cast<void**>(&media))) && media) {
        g_mediaSupported.fetch_add(1); HookDxgiFactoryMediaTable(media); media->Release();
    }
    if (!supported) { g_factoryHookFailures.fetch_add(1); Log("The observed DXGI object exposes no supported factory interface"); }
}

inline HRESULT WINAPI Hooked_CreateDXGIFactory1(REFIID riid, void** ppFactory) {
    g_createFactory1Calls.fetch_add(1);
    if (!g_origCreateDXGIFactory1) { g_createFactory1LastHr.store(E_FAIL); return E_FAIL; }
    HRESULT hr = g_origCreateDXGIFactory1(riid, ppFactory);
    g_createFactory1LastHr.store(hr);
    if (SUCCEEDED(hr) && ppFactory && *ppFactory) { HookDxgiFactory(reinterpret_cast<IUnknown*>(*ppFactory)); RecordOriginalFactoryInterface(riid,reinterpret_cast<IUnknown*>(*ppFactory)); }
    return hr;
}
inline HRESULT WINAPI Hooked_CreateDXGIFactory2(UINT flags, REFIID riid, void** ppFactory) {
    g_createFactory2Calls.fetch_add(1);
    if (!g_origCreateDXGIFactory2) { g_createFactory2LastHr.store(E_FAIL); return E_FAIL; }
    HRESULT hr = g_origCreateDXGIFactory2(flags, riid, ppFactory);
    g_createFactory2LastHr.store(hr);
    if (SUCCEEDED(hr) && ppFactory && *ppFactory) { HookDxgiFactory(reinterpret_cast<IUnknown*>(*ppFactory)); RecordOriginalFactoryInterface(riid,reinterpret_cast<IUnknown*>(*ppFactory)); }
    return hr;
}

inline HRESULT WINAPI Hooked_D3D11CreateDevice(
    IDXGIAdapter* pAdapter, D3D_DRIVER_TYPE driverType, HMODULE software, UINT flags,
    const D3D_FEATURE_LEVEL* pFeatureLevels, UINT featureLevels, UINT sdkVersion,
    ID3D11Device** ppDevice, D3D_FEATURE_LEVEL* pFeatureLevel, ID3D11DeviceContext** ppImmediateContext) {
    if (!g_origD3D11CreateDevice) return E_FAIL;
    HRESULT hr = g_origD3D11CreateDevice(
        pAdapter, driverType, software, flags, pFeatureLevels, featureLevels,
        sdkVersion, ppDevice, pFeatureLevel, ppImmediateContext);
    if (SUCCEEDED(hr) && ppDevice && *ppDevice) {
        // Phoenix can resolve its factory entry point dynamically. Bind the
        // actual device's parent factory before it creates any swapchains, too.
        IDXGIDevice* dxgiDevice = nullptr;
        if (SUCCEEDED((*ppDevice)->QueryInterface(__uuidof(IDXGIDevice), reinterpret_cast<void**>(&dxgiDevice))) && dxgiDevice) {
            IDXGIAdapter* adapter = nullptr;
            if (SUCCEEDED(dxgiDevice->GetAdapter(&adapter)) && adapter) {
                IDXGIFactory* factory = nullptr;
                if (SUCCEEDED(adapter->GetParent(__uuidof(IDXGIFactory), reinterpret_cast<void**>(&factory))) && factory) {
                    g_factoryFromDevice.fetch_add(1);
                    HookDxgiFactory(factory);
                    factory->Release();
                }
                adapter->Release();
            }
            dxgiDevice->Release();
        }
        HookDeviceVtable(*ppDevice);
        ID3D11DeviceContext* ctx = (ppImmediateContext && *ppImmediateContext) ? *ppImmediateContext : nullptr;
        ID3D11DeviceContext* ownedCtx = nullptr;
        if (!ctx) {
            DevOrigVtbl orig = GetDevOrig(*ppDevice);
            if (orig.getImmediateContext) orig.getImmediateContext(*ppDevice, &ownedCtx);
            ctx = ownedCtx;
        }
        if (ctx) {
            HookContextMethods(ctx);
            HookMultithreadInterface(ctx);
        }
        if (ownedCtx) ownedCtx->Release();
    }
    return hr;
}

} // namespace detail

inline void SetLogCallback(LogFn fn) { detail::g_log = fn; }

inline void SetActiveTheme(const phoenix_theme::Theme& theme, float wallpaperOpacity, uint64_t generation = 0) {
    AcquireSRWLockExclusive(&detail::g_themeLock);
    detail::g_theme = theme;
    detail::g_theme.runtime_generation = generation;
    detail::g_effectiveWallpaperOpacity = wallpaperOpacity;
    const auto resource = phoenix_wallpaper::GetResourceState();
    detail::g_requiredImageGeneration.store(resource.generation);
    detail::g_requiresWallpaper.store(resource.loaded);
    detail::g_requiresQuads.store(theme.active);
    AcquireSRWLockExclusive(&detail::g_d3dLock);
    detail::g_frameEvidence.clear();
    detail::g_quadBufferGeneration.clear();
    ReleaseSRWLockExclusive(&detail::g_d3dLock);
    detail::g_primaryImageErrorGeneration.store(0);
    detail::g_presentedGeneration.store(0);
    detail::g_presentErrorGeneration.store(0);
    detail::g_generation.store(generation);
    ReleaseSRWLockExclusive(&detail::g_themeLock);
    if (theme.active || phoenix_wallpaper::HasLoadedWallpaper()) {
        InterlockedExchange(&detail::g_diagQuadLogs, 2);
    }
}

inline void SetPresentationWindow(HWND window) { detail::g_statusWindow.store(window); }
inline void RecordFactoryIatPatch(unsigned version, bool patched, DWORD error, bool originalPresent, bool targetInstalled) {
    if (version != 1 && version != 2) return;
    auto& diagnostic = version == 1 ? detail::g_factory1Iat : detail::g_factory2Iat;
    diagnostic.error.store(error); diagnostic.originalPresent.store(originalPresent); diagnostic.targetInstalled.store(targetInstalled);
    diagnostic.state.store(patched ? 1 : -1);
}
inline std::string PresentationDiagnosticsJson() {
    std::array<detail::RenderTargetDiagnostic,8> samples{}; size_t count = 0;
    AcquireSRWLockShared(&detail::g_d3dLock); samples = detail::g_renderTargetDiagnostics; count = detail::g_renderTargetDiagnosticCount; ReleaseSRWLockShared(&detail::g_d3dLock);
    std::string targets = "[";
    for (size_t i = 0; i < count; ++i) {
        if (i) targets += ',';
        const auto& sample = samples[i];
        targets += "{\"id\":" + std::to_string(i + 1) + ",\"width\":" + std::to_string(sample.width) + ",\"height\":" + std::to_string(sample.height) + ",\"format\":" + std::to_string(sample.format) +
            ",\"usage\":" + std::to_string(sample.usage) + ",\"usageHRESULT\":" + std::to_string(static_cast<unsigned long>(sample.usageHr)) +
            ",\"parentHRESULT\":" + std::to_string(static_cast<unsigned long>(sample.parentHr)) + ",\"parentSwapchain\":" + (sample.parentSwapchain ? "true" : "false") +
            ",\"backBuffer\":" + (SUCCEEDED(sample.usageHr) && (sample.usage & DXGI_USAGE_BACK_BUFFER) ? "true" : "false") + "}";
    }
    targets += ']';
    return "{\"presentCalls\":" + std::to_string(detail::g_presentCalls.load()) + ",\"present1Calls\":" + std::to_string(detail::g_present1Calls.load()) +
        ",\"factoryRequest\":{\"lastLevel\":" + std::to_string(detail::g_factoryRequestedLevel.load()) + ",\"levelMask\":" + std::to_string(detail::g_factoryRequestedLevels.load()) + ",\"unknownRequests\":" + std::to_string(detail::g_factoryUnknownRequests.load()) +
        ",\"originalTableKnownBefore\":" + (detail::g_originalFactoryKnownBefore.load() ? "true" : "false") + ",\"originalTableRecorded\":" + (detail::g_originalFactoryRecorded.load() ? "true" : "false") + ",\"originalTableFullyHooked\":" + (detail::g_originalFactoryFullyHooked.load() ? "true" : "false") + "}" +
        ",\"factoryMedia\":{\"queries\":" + std::to_string(detail::g_mediaQueries.load()) + ",\"supported\":" + std::to_string(detail::g_mediaSupported.load()) + ",\"hooks\":" + std::to_string(detail::g_mediaHooks.load()) + ",\"failures\":" + std::to_string(detail::g_mediaFailures.load()) +
        ",\"calls\":" + std::to_string(detail::g_mediaCalls.load()) + ",\"lastHRESULT\":" + std::to_string(static_cast<unsigned long>(detail::g_mediaLastHr.load())) + ",\"created\":" + std::to_string(detail::g_mediaChains.load()) + ",\"withOpaqueHandle\":" + std::to_string(detail::g_mediaHandles.load()) + "}" +
        ",\"quadRenderTargets\":{\"drawChecks\":" + std::to_string(detail::g_quadDrawChecks.load()) + ",\"qualifiedDraws\":" + std::to_string(detail::g_quadDrawCurrent.load()) + ",\"resources\":" + targets + "}" +
        ",\"factoryHookAttempts\":" + std::to_string(detail::g_factoryHookAttempts.load()) + ",\"factoryHooks\":" + std::to_string(detail::g_factoryHooks.load()) + ",\"factoryHookFailures\":" + std::to_string(detail::g_factoryHookFailures.load()) +
        ",\"factoryFromDevice\":" + std::to_string(detail::g_factoryFromDevice.load()) +
        ",\"createFactory1Calls\":" + std::to_string(detail::g_createFactory1Calls.load()) + ",\"createFactory2Calls\":" + std::to_string(detail::g_createFactory2Calls.load()) +
        ",\"createFactory1LastHRESULT\":" + std::to_string(static_cast<unsigned long>(detail::g_createFactory1LastHr.load())) + ",\"createFactory2LastHRESULT\":" + std::to_string(static_cast<unsigned long>(detail::g_createFactory2LastHr.load())) +
        ",\"factory1IatState\":" + std::to_string(detail::g_factory1Iat.state.load()) + ",\"factory2IatState\":" + std::to_string(detail::g_factory2Iat.state.load()) +
        ",\"factory1IatError\":" + std::to_string(detail::g_factory1Iat.error.load()) + ",\"factory2IatError\":" + std::to_string(detail::g_factory2Iat.error.load()) +
        ",\"factory1IatOriginalPresent\":" + (detail::g_factory1Iat.originalPresent.load() ? "true" : "false") + ",\"factory2IatOriginalPresent\":" + (detail::g_factory2Iat.originalPresent.load() ? "true" : "false") +
        ",\"factory1IatTargetInstalled\":" + (detail::g_factory1Iat.targetInstalled.load() ? "true" : "false") + ",\"factory2IatTargetInstalled\":" + (detail::g_factory2Iat.targetInstalled.load() ? "true" : "false") +
        ",\"hwndSwapchains\":" + std::to_string(detail::g_hwndChains.load()) + ",\"compositionSwapchains\":" + std::to_string(detail::g_compositionChains.load()) +
        ",\"legacySwapchains\":" + std::to_string(detail::g_legacyChains.load()) +
        ",\"coreWindowCreateCalls\":" + std::to_string(detail::g_coreWindowCalls.load()) + ",\"coreWindowSwapchains\":" + std::to_string(detail::g_coreWindowChains.load()) +
        ",\"selectedWindow\":" + (detail::g_statusWindow.load() ? "true" : "false") + ",\"waitReason\":\"" + detail::g_frameWaitReason.load() + "\"}";
}
inline bool HasPresented(uint64_t generation) { return generation && detail::g_presentedGeneration.load() == generation; }
inline HRESULT PresentationError(uint64_t generation) { return detail::g_presentErrorGeneration.load() == generation ? detail::g_presentErrorHr.load() : S_OK; }
inline int WallpaperFrameError(uint64_t generation, HRESULT* hr) {
    if (detail::g_primaryImageErrorGeneration.load() != generation) return 0;
    if (hr) *hr = detail::g_primaryImageErrorHr.load();
    return detail::g_primaryImageErrorCode.load();
}

inline void* GetCreateDeviceHookPtr() { return reinterpret_cast<void*>(&detail::Hooked_D3D11CreateDevice); }
inline void** GetCreateDeviceOrigSlot() { return reinterpret_cast<void**>(&detail::g_origD3D11CreateDevice); }
inline void* GetCreateDxgiFactory1HookPtr() { return reinterpret_cast<void*>(&detail::Hooked_CreateDXGIFactory1); }
inline void** GetCreateDxgiFactory1OrigSlot() { return reinterpret_cast<void**>(&detail::g_origCreateDXGIFactory1); }
inline void* GetCreateDxgiFactory2HookPtr() { return reinterpret_cast<void*>(&detail::Hooked_CreateDXGIFactory2); }
inline void** GetCreateDxgiFactory2OrigSlot() { return reinterpret_cast<void**>(&detail::g_origCreateDXGIFactory2); }
// DirectComposition frame receipt (called from the EndDraw hook via the
// frame-end callback registered in the renderer bootstrap).
inline void AcknowledgeCompositionFrame(bool wallpaperDrawn) { detail::AcknowledgeCompositionFrame(wallpaperDrawn); }

// The texture can be an atlas. Only the logical surface dimensions describe
// the client, and the update rectangle limits which pixels this lease owns.
inline void FinishComposition(ID3D11Texture2D* texture) {
    const bool wallpaper = phoenix_wallpaper::HasLoadedWallpaper();
    const bool plugins = phoenix_plugin_surface::IsLoaded();
    if (!texture || (!wallpaper && !plugins)) return;
    const auto lease = phoenix_lease::Get();
    if (!lease.active || lease.resource != texture) return;
    const HWND window = detail::g_statusWindow.load();
    RECT rc{};
    if (!window || !GetClientRect(window, &rc) || rc.right <= 0 || rc.bottom <= 0 ||
        lease.logicalWidth != static_cast<UINT>(rc.right) ||
        lease.logicalHeight != static_cast<UINT>(rc.bottom)) return;
    ID3D11Device* device = nullptr;
    texture->GetDevice(&device);
    if (!device) return;
    ID3D11DeviceContext* context = nullptr;
    device->GetImmediateContext(&context);
    if (context) {
        const phoenix_wallpaper::SurfaceUpdate update{lease.logicalWidth, lease.logicalHeight, lease.rect, lease.offset};
        if (wallpaper) {
            detail::HookDepthGuard guard;
            float opacity = 0;
            const auto theme = detail::GetActiveThemeSnapshot(&opacity);
            ID3D11RenderTargetView* view = nullptr;
            if (SUCCEEDED(device->CreateRenderTargetView(texture, nullptr, &view)) && view) {
                uint64_t generation = 0;
                if (phoenix_wallpaper::RenderWallpaperToRtv(context, view, theme, opacity, nullptr, 0,
                        &generation, nullptr, &update, phoenix_wallpaper::Placement::BehindPanels) &&
                    generation == detail::g_requiredImageGeneration.load())
                    phoenix_lease::MarkWallpaperDrawn();
                view->Release();
            }
        }
        if (plugins) phoenix_plugin_surface::RenderToTexture(device, context, texture, &update);
        context->Release();
    }
    device->Release();
}

} // namespace phoenix_d3d
