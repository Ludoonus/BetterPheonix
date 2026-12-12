// SPDX-License-Identifier: Apache-2.0
//
// D3D11 compositor surface for original BetterDiscord/Vencord plugins.
// The BetterPhoenix host runs each plugin's real JS through the QuickJS compat
// runtime and publishes the rendered DOM tree as raw BGRA plus JSON metadata
// into the shared data directory — one channel per plugin:
//   plugin-surface.bgra/.json            (default channel)
//   plugin-surface-<plugin-id>.bgra/.json (named channels, plug-and-play)
// This module uploads every published surface to a texture and composites them
// into the client's own frame at the metadata's destination rects, after the
// wallpaper draw and before Present — the same pass the wallpaper uses, so
// plugin UI is part of the client's rendering, not a separate window.
#pragma once
#ifndef PHOENIX_PLUGIN_SURFACE_HPP
#define PHOENIX_PLUGIN_SURFACE_HPP

#include "wallpaper_d3d.hpp"
#include <d3d11_1.h>
#include <d3dcompiler.h>
#include <windows.h>
#include <string>
#include <vector>
#include <atomic>

namespace phoenix_plugin_surface {

struct SurfaceMeta {
    unsigned width = 0;
    unsigned height = 0;
    int x = 20;
    int y = 20;
    unsigned long long seq = 0;
};

namespace detail {

struct SurfaceEntry {
    std::wstring stem; // File stem without extension, e.g. plugin-surface-foo
    SurfaceMeta meta;
    std::vector<unsigned char> bgra;
    ID3D11Texture2D* tex = nullptr;
    ID3D11ShaderResourceView* srv = nullptr;
    unsigned long long uploadedSeq = 0;
    unsigned texW = 0, texH = 0;
};

SRWLOCK g_lock;
std::vector<SurfaceEntry> g_surfaces;
ID3D11Device* g_pipelineDevice = nullptr; // The device the shared pipeline belongs to.
ID3D11VertexShader* g_vs = nullptr;
ID3D11PixelShader* g_ps = nullptr;
ID3D11BlendState* g_blend = nullptr;
ID3D11SamplerState* g_sampler = nullptr;
ID3D11DepthStencilState* g_depth = nullptr;
ID3D11RasterizerState* g_rast = nullptr;
bool g_pipelineReady = false;

inline void Init() { InitializeSRWLock(&g_lock); }

const char* kHlsl = R"(
Texture2D g_tex : register(t0);
SamplerState g_samp : register(s0);

struct VSOut {
    float4 pos : SV_Position;
    float2 uv  : TEXCOORD0;
};

VSOut VSMain(uint id : SV_VertexID) {
    VSOut o;
    float2 uv = float2(id & 1, (id >> 1) & 1);
    o.uv = uv;
    o.pos = float4(float2(uv.x * 2 - 1, 1 - uv.y * 2), 0.0, 1.0);
    return o;
}

float4 PSMain(VSOut inp) : SV_Target {
    return g_tex.Sample(g_samp, inp.uv);
}
)";

inline ID3DDeviceContextState* g_isolated = nullptr;

template<class T> inline void Drop(T*& object) {
    if (object) object->Release();
    object = nullptr;
}

// Called only while holding the exclusive lock. The device identity is borrowed
// from the pipeline resources, which keep that device alive.
inline void ReleasePipeline() {
    Drop(g_vs); Drop(g_ps); Drop(g_blend); Drop(g_sampler);
    Drop(g_depth); Drop(g_rast); Drop(g_isolated);
    g_pipelineDevice = nullptr;
    g_pipelineReady = false;
    for (auto& e : g_surfaces) {
        Drop(e.srv); Drop(e.tex);
        e.uploadedSeq = 0;
    }
}

inline bool EnsurePipeline(ID3D11Device* dev) {
    if (g_pipelineReady && g_pipelineDevice == dev) return true;
    ReleasePipeline();
    auto compile = phoenix_wallpaper::detail::ResolveD3DCompile();
    if (!compile) return false;

    ID3DBlob* vsBlob = nullptr;
    ID3DBlob* psBlob = nullptr;
    ID3DBlob* errors = nullptr;
    HRESULT hr = compile(kHlsl, strlen(kHlsl), "surface.hlsl", nullptr, nullptr,
                         "VSMain", "vs_4_0", 0, 0, &vsBlob, &errors);
    Drop(errors);
    if (SUCCEEDED(hr)) {
        hr = compile(kHlsl, strlen(kHlsl), "surface.hlsl", nullptr, nullptr,
                     "PSMain", "ps_4_0", 0, 0, &psBlob, &errors);
    }
    if (errors) errors->Release();
    if (FAILED(hr) || !vsBlob || !psBlob) {
        if (vsBlob) vsBlob->Release();
        if (psBlob) psBlob->Release();
        return false;
    }
    bool ok = true;
    ok = SUCCEEDED(dev->CreateVertexShader(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), nullptr, &g_vs)) && ok;
    ok = SUCCEEDED(dev->CreatePixelShader(psBlob->GetBufferPointer(), psBlob->GetBufferSize(), nullptr, &g_ps)) && ok;
    vsBlob->Release();
    psBlob->Release();

    D3D11_BLEND_DESC bd{};
    bd.AlphaToCoverageEnable = FALSE;
    bd.IndependentBlendEnable = FALSE;
    bd.RenderTarget[0].BlendEnable = TRUE;
    bd.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
    bd.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
    bd.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
    bd.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
    bd.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
    bd.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    bd.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    ok = SUCCEEDED(dev->CreateBlendState(&bd, &g_blend)) && ok;

    D3D11_SAMPLER_DESC sd{};
    sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.ComparisonFunc = D3D11_COMPARISON_NEVER;
    sd.MinLOD = 0; sd.MaxLOD = D3D11_FLOAT32_MAX;
    ok = SUCCEEDED(dev->CreateSamplerState(&sd, &g_sampler)) && ok;

    D3D11_DEPTH_STENCIL_DESC dd{};
    dd.DepthEnable = FALSE;
    dd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    dd.DepthFunc = D3D11_COMPARISON_ALWAYS;
    ok = SUCCEEDED(dev->CreateDepthStencilState(&dd, &g_depth)) && ok;

    D3D11_RASTERIZER_DESC rd{};
    rd.FillMode = D3D11_FILL_SOLID;
    rd.CullMode = D3D11_CULL_NONE;
    rd.ScissorEnable = TRUE;
    rd.DepthClipEnable = TRUE;
    ok = SUCCEEDED(dev->CreateRasterizerState(&rd, &g_rast)) && ok;

    ID3D11Device1* device1 = nullptr;
    if (SUCCEEDED(dev->QueryInterface(IID_PPV_ARGS(&device1)))) {
        const auto level = dev->GetFeatureLevel();
        D3D_FEATURE_LEVEL chosen{};
        const UINT flags = (dev->GetCreationFlags() & D3D11_CREATE_DEVICE_SINGLETHREADED)
            ? D3D11_1_CREATE_DEVICE_CONTEXT_STATE_SINGLETHREADED : 0;
        ok = SUCCEEDED(device1->CreateDeviceContextState(flags, &level, 1, D3D11_SDK_VERSION,
            __uuidof(ID3D11Device), &chosen, &g_isolated)) && chosen == level && g_isolated && ok;
        device1->Release();
    } else ok = false;
    if (!ok) { ReleasePipeline(); return false; }
    g_pipelineReady = true;
    g_pipelineDevice = dev;
    return true;
}

} // namespace detail

inline void Init() { detail::Init(); }

// Parses the minimal {"w":N,"h":N,"x":N,"y":N,"seq":N} metadata.
inline bool ParseMeta(const char* json, DWORD got, SurfaceMeta& meta) {
    auto findNum = [&](const char* key) -> long long {
        std::string s(json, got);
        size_t p = s.find(key);
        if (p == std::string::npos) return -1;
        p = s.find(':', p);
        if (p == std::string::npos) return -1;
        return strtoll(s.c_str() + p + 1, nullptr, 10);
    };
    long long w = findNum("\"w\""), h = findNum("\"h\""), x = findNum("\"x\""), y = findNum("\"y\""), seq = findNum("\"seq\"");
    if (w <= 0 || h <= 0 || w > 4096 || h > 4096 || seq <= 0) return false;
    meta.width = (unsigned)w; meta.height = (unsigned)h;
    meta.x = (int)x; meta.y = (int)y;
    meta.seq = (unsigned long long)(seq < 0 ? 0 : seq);
    return true;
}

// Reads every plugin-surface*.json channel in the data dir (transactional per
// surface: a partially written channel keeps the last good one).
inline bool LoadFromFile(const std::wstring& dir) {
    if (dir.empty()) return false;
    bool any = false;
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileW((dir + L"\\plugin-surface*.json").c_str(), &fd);
    std::vector<std::wstring> seen;
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            std::wstring name = fd.cFileName;
            size_t dot = name.rfind(L'.');
            std::wstring stem = dot == std::wstring::npos ? name : name.substr(0, dot);
            seen.push_back(stem);
            std::wstring jsonPath = dir + L"\\" + name;
            HANDLE jf = CreateFileW(jsonPath.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                    nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (jf == INVALID_HANDLE_VALUE) continue;
            char json[512] = {};
            DWORD got = 0;
            ReadFile(jf, json, sizeof(json) - 1, &got, nullptr);
            CloseHandle(jf);
            if (got == 0) continue;
            SurfaceMeta meta;
            if (!ParseMeta(json, got, meta)) continue;
            std::wstring bgraPath = dir + L"\\" + stem + L".bgra";
            HANDLE bf = CreateFileW(bgraPath.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                    nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (bf == INVALID_HANDLE_VALUE) continue;
            std::vector<unsigned char> pixels((size_t)meta.width * (size_t)meta.height * 4);
            DWORD read = 0;
            const bool ok = ReadFile(bf, pixels.data(), (DWORD)pixels.size(), &read, nullptr) &&
                            read == pixels.size();
            CloseHandle(bf);
            if (!ok) continue;
            AcquireSRWLockExclusive(&detail::g_lock);
            detail::SurfaceEntry* entry = nullptr;
            for (auto& e : detail::g_surfaces) if (e.stem == stem) entry = &e;
            if (!entry) {
                detail::g_surfaces.push_back(detail::SurfaceEntry{});
                entry = &detail::g_surfaces.back();
                entry->stem = stem;
            }
            // A restarted producer can reuse a sequence number.
            if (entry->bgra != pixels) entry->uploadedSeq = 0;
            else if (entry->srv && entry->uploadedSeq == entry->meta.seq) entry->uploadedSeq = meta.seq;
            entry->meta = meta;
            entry->bgra = std::move(pixels);
            any = true;
            ReleaseSRWLockExclusive(&detail::g_lock);
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    // Drop channels whose files disappeared.
    AcquireSRWLockExclusive(&detail::g_lock);
    for (size_t i = 0; i < detail::g_surfaces.size();) {
        bool keep = false;
        for (const auto& s : seen) if (s == detail::g_surfaces[i].stem) keep = true;
        if (!keep) {
            if (detail::g_surfaces[i].tex) detail::g_surfaces[i].tex->Release();
            if (detail::g_surfaces[i].srv) detail::g_surfaces[i].srv->Release();
            detail::g_surfaces.erase(detail::g_surfaces.begin() + static_cast<ptrdiff_t>(i));
        } else ++i;
    }
    if (detail::g_surfaces.empty()) detail::ReleasePipeline();
    ReleaseSRWLockExclusive(&detail::g_lock);
    return any;
}

inline bool IsLoaded() {
    AcquireSRWLockShared(&detail::g_lock);
    bool has = false;
    for (const auto& e : detail::g_surfaces) if (!e.bgra.empty()) has = true;
    ReleaseSRWLockShared(&detail::g_lock);
    return has;
}

inline size_t Count() {
    AcquireSRWLockShared(&detail::g_lock);
    const size_t n = detail::g_surfaces.size();
    ReleaseSRWLockShared(&detail::g_lock);
    return n;
}

// Keep textures across pixel changes and skip uploads for position-only updates.
inline bool Prepare(detail::SurfaceEntry& e, ID3D11Device* dev, ID3D11DeviceContext* ctx) {
    if (e.bgra.empty()) return false;
    if (e.srv && e.texW == e.meta.width && e.texH == e.meta.height) {
        if (e.uploadedSeq != e.meta.seq) {
            ctx->UpdateSubresource(e.tex, 0, nullptr, e.bgra.data(), e.texW * 4, 0);
            e.uploadedSeq = e.meta.seq;
        }
        return true;
    }
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = e.meta.width;
    desc.Height = e.meta.height;
    desc.MipLevels = desc.ArraySize = desc.SampleDesc.Count = 1;
    desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA init{e.bgra.data(), e.meta.width * 4, 0};
    ID3D11Texture2D* tex = nullptr;
    if (FAILED(dev->CreateTexture2D(&desc, &init, &tex))) return false;
    ID3D11ShaderResourceView* srv = nullptr;
    if (FAILED(dev->CreateShaderResourceView(tex, nullptr, &srv))) {
        tex->Release();
        return false;
    }
    detail::Drop(e.srv); detail::Drop(e.tex);
    e.srv = srv;
    e.tex = tex;
    e.texW = desc.Width;
    e.texH = desc.Height;
    e.uploadedSeq = e.meta.seq;
    return true;
}

inline bool RenderToTexture(ID3D11Device* dev, ID3D11DeviceContext* ctx, ID3D11Texture2D* tex,
                            const phoenix_wallpaper::SurfaceUpdate* update = nullptr) {
    if (!dev || !ctx || !tex || !TryAcquireSRWLockExclusive(&detail::g_lock)) return false;
    struct Unlock { ~Unlock() { ReleaseSRWLockExclusive(&detail::g_lock); } } unlock;
    if (detail::g_surfaces.empty()) return false;
    D3D11_TEXTURE2D_DESC td{};
    tex->GetDesc(&td);
    if (!td.Width || !td.Height || td.SampleDesc.Count != 1 || !(td.BindFlags & D3D11_BIND_RENDER_TARGET)) return false;
    D3D11_RECT clip{0, 0, static_cast<LONG>(td.Width), static_cast<LONG>(td.Height)};
    LONG dx = 0, dy = 0;
    if (update) {
        phoenix_wallpaper::SurfaceMapping map{};
        if (!phoenix_wallpaper::MapSurfaceUpdate(*update, td.Width, td.Height, map)) return false;
        clip = map.clip;
        dx = update->offset.x - update->rect.left;
        dy = update->offset.y - update->rect.top;
    }
    if (!detail::EnsurePipeline(dev)) return false;
    phoenix_wallpaper::detail::ContextStateScope state;
    if (!state.Begin(ctx, detail::g_isolated)) return false;
    ID3D11RenderTargetView* rtv = nullptr;
    if (FAILED(dev->CreateRenderTargetView(tex, nullptr, &rtv))) return false;
    ctx->OMSetRenderTargets(1, &rtv, nullptr);
    rtv->Release();
    ctx->VSSetShader(detail::g_vs, nullptr, 0);
    ctx->PSSetShader(detail::g_ps, nullptr, 0);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    ctx->PSSetSamplers(0, 1, &detail::g_sampler);
    ctx->OMSetBlendState(detail::g_blend, nullptr, 0xffffffff);
    ctx->OMSetDepthStencilState(detail::g_depth, 0);
    ctx->RSSetState(detail::g_rast);
    ctx->RSSetScissorRects(1, &clip);
    bool drew = false;
    for (auto& e : detail::g_surfaces) {
        const auto x = static_cast<int64_t>(e.meta.x) + dx;
        const auto y = static_cast<int64_t>(e.meta.y) + dy;
        if (x >= clip.right || y >= clip.bottom || x + e.meta.width <= clip.left || y + e.meta.height <= clip.top) continue;
        if (!Prepare(e, dev, ctx)) continue;
        // A viewport expresses the rectangle without a per-draw constant buffer.
        const D3D11_VIEWPORT viewport{static_cast<float>(x), static_cast<float>(y),
            static_cast<float>(e.texW), static_cast<float>(e.texH), 0.0f, 1.0f};
        ctx->RSSetViewports(1, &viewport);
        ctx->PSSetShaderResources(0, 1, &e.srv);
        ctx->Draw(4, 0);
        drew = true;
    }
    return drew;
}

} // namespace phoenix_plugin_surface
#endif // PHOENIX_PLUGIN_SURFACE_HPP