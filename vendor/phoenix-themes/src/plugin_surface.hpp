// SPDX-License-Identifier: Apache-2.0
//
// D3D11 compositor surface for original BetterDiscord/Vencord plugins.
// The BetterPhoenix host runs the plugin's real JS through its QuickJS compat
// runtime and publishes the rendered DOM tree as raw BGRA (plugin-surface.bgra)
// plus JSON metadata (plugin-surface.json) into the shared data directory.
// This module uploads that surface to a texture and composites it into the
// client's own frame at the metadata's destination rect, after the wallpaper
// draw and before Present — the same pass the wallpaper uses, so plugin UI is
// part of the client's rendering, not a separate window.
#pragma once
#ifndef PHOENIX_PLUGIN_SURFACE_HPP
#define PHOENIX_PLUGIN_SURFACE_HPP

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

struct State {
    std::vector<unsigned char> bgra;
    unsigned width = 0, height = 0;
    unsigned long long seq = 0;
    int destX = 20, destY = 20;
};

SRWLOCK g_lock;
State g_state;
ID3D11Texture2D* g_tex = nullptr;
ID3D11ShaderResourceView* g_srv = nullptr;
unsigned long long g_uploadedSeq = 0;
unsigned g_texW = 0, g_texH = 0;
ID3D11VertexShader* g_vs = nullptr;
ID3D11PixelShader* g_ps = nullptr;
ID3D11BlendState* g_blend = nullptr;
ID3D11SamplerState* g_sampler = nullptr;
ID3D11DepthStencilState* g_depth = nullptr;
ID3D11RasterizerState* g_rast = nullptr;
bool g_pipelineReady = false;

inline void Init() { InitializeSRWLock(&g_lock); }

const char* kHlsl = R"(
cbuffer RectCB : register(b0) {
    float4 rectNdc; // xy = min NDC, zw = max NDC
};
Texture2D g_tex : register(t0);
SamplerState g_samp : register(s0);

struct VSOut {
    float4 pos : SV_Position;
    float2 uv  : TEXCOORD0;
};

VSOut VSMain(uint id : SV_VertexID) {
    VSOut o;
    float2 uv = float2((id << 1) & 2, id & 2);
    o.uv = uv;
    o.pos = float4(lerp(rectNdc.xy, rectNdc.zw, uv), 0.0, 1.0);
    return o;
}

float4 PSMain(VSOut inp) : SV_Target {
    return g_tex.Sample(g_samp, inp.uv);
}
)";

struct RectCB { float ndc[4]; };

inline bool EnsurePipeline(ID3D11Device* dev) {
    if (g_pipelineReady) return true;
    using PFN_D3DCompileFn = HRESULT(WINAPI*)(
        LPCVOID, SIZE_T, LPCSTR, const D3D_SHADER_MACRO*, ID3DInclude*,
        LPCSTR, LPCSTR, UINT, UINT, ID3DBlob**, ID3DBlob**);
    PFN_D3DCompileFn compile = nullptr;
    HMODULE d3dcompiler = LoadLibraryW(L"d3dcompiler_47.dll");
    if (!d3dcompiler) d3dcompiler = LoadLibraryW(L"d3dcompiler_46.dll");
    if (!d3dcompiler) return false;
    compile = reinterpret_cast<PFN_D3DCompileFn>(GetProcAddress(d3dcompiler, "D3DCompile"));
    if (!compile) { FreeLibrary(d3dcompiler); return false; }

    ID3DBlob* vsBlob = nullptr;
    ID3DBlob* psBlob = nullptr;
    ID3DBlob* errors = nullptr;
    HRESULT hr = compile(kHlsl, strlen(kHlsl), "surface.hlsl", nullptr, nullptr,
                         "VSMain", "vs_4_0", 0, 0, &vsBlob, &errors);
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
    ok = SUCCEEDED(dev->CreateRasterizerState(&rd, &g_rast)) && ok;

    if (!ok) return false;
    g_pipelineReady = true;
    return true;
}

} // namespace detail

// Reads plugin-surface.json + plugin-surface.bgra from the data dir.
// Transactional: a partially written surface keeps the last good one.
inline void Init() { detail::Init(); }

inline bool LoadFromFile(const std::wstring& dir) {
    if (dir.empty()) return false;
    const std::wstring jsonPath = dir + L"\\plugin-surface.json";
    const std::wstring bgraPath = dir + L"\\plugin-surface.bgra";
    HANDLE jsonFile = CreateFileW(jsonPath.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                                  OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (jsonFile == INVALID_HANDLE_VALUE) return false;
    char json[512] = {};
    DWORD got = 0;
    ReadFile(jsonFile, json, sizeof(json) - 1, &got, nullptr);
    CloseHandle(jsonFile);
    if (got == 0) return false;

    SurfaceMeta meta;
    // Minimal parser: {"w":N,"h":N,"x":N,"y":N,"seq":N}
    auto findNum = [&](const char* key) -> long long {
        std::string s(json, got);
        size_t p = s.find(key);
        if (p == std::string::npos) return -1;
        p = s.find(':', p);
        if (p == std::string::npos) return -1;
        return strtoll(s.c_str() + p + 1, nullptr, 10);
    };
    long long w = findNum("\"w\""), h = findNum("\"h\""), x = findNum("\"x\""), y = findNum("\"y\""), seq = findNum("\"seq\"");
    if (w <= 0 || h <= 0 || w > 4096 || h > 4096) return false;

    HANDLE bgraFile = CreateFileW(bgraPath.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                                  OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (bgraFile == INVALID_HANDLE_VALUE) return false;
    std::vector<unsigned char> pixels((size_t)w * (size_t)h * 4);
    DWORD read = 0;
    const bool ok = ReadFile(bgraFile, pixels.data(), (DWORD)pixels.size(), &read, nullptr) &&
                     read == pixels.size();
    CloseHandle(bgraFile);
    if (!ok) return false;

    AcquireSRWLockExclusive(&detail::g_lock);
    detail::g_state.bgra = std::move(pixels);
    detail::g_state.width = (unsigned)w;
    detail::g_state.height = (unsigned)h;
    detail::g_state.destX = (int)x;
    detail::g_state.destY = (int)y;
    detail::g_state.seq = (unsigned long long)(seq < 0 ? 0 : seq);
    ReleaseSRWLockExclusive(&detail::g_lock);
    return true;
}

inline bool IsLoaded() {
    AcquireSRWLockShared(&detail::g_lock);
    const bool has = !detail::g_state.bgra.empty();
    ReleaseSRWLockShared(&detail::g_lock);
    return has;
}

// Composites the plugin surface into the bound RT at the metadata rect.
// Returns true when something was drawn. Caller owns RT binding.
inline bool RenderToRtv(ID3D11DeviceContext* ctx, ID3D11RenderTargetView* rtv) {
    if (!ctx || !rtv) return false;
    ID3D11Resource* res = nullptr;
    rtv->GetResource(&res);
    if (!res) return false;
    D3D11_RESOURCE_DIMENSION dim = D3D11_RESOURCE_DIMENSION_UNKNOWN;
    res->GetType(&dim);
    ID3D11Texture2D* rtTex = nullptr;
    bool isTex = (dim == D3D11_RESOURCE_DIMENSION_TEXTURE2D) &&
                 SUCCEEDED(res->QueryInterface(__uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&rtTex)));
    D3D11_TEXTURE2D_DESC td{};
    if (isTex && rtTex) rtTex->GetDesc(&td);
    if (res) res->Release();
    if (isTex && rtTex) rtTex->Release();
    if (!isTex || td.Width == 0 || td.Height == 0 || td.SampleDesc.Count != 1) return false;

    ID3D11Device* dev = nullptr;
    ctx->GetDevice(&dev);
    if (!dev) return false;

    AcquireSRWLockShared(&detail::g_lock);
    if (detail::g_state.bgra.empty()) { ReleaseSRWLockShared(&detail::g_lock); dev->Release(); return false; }
    // Snapshot what we need while holding the lock.
    std::vector<unsigned char> pixels;
    unsigned w = 0, h = 0;
    int dx = 0, dy = 0;
    unsigned long long seq = 0;
    if (detail::g_uploadedSeq != detail::g_state.seq) {
        pixels = detail::g_state.bgra;
        w = detail::g_state.width; h = detail::g_state.height;
        dx = detail::g_state.destX; dy = detail::g_state.destY;
        seq = detail::g_state.seq;
    }
    ReleaseSRWLockShared(&detail::g_lock);

    if (!detail::EnsurePipeline(dev)) { dev->Release(); return false; }

    bool drew = false;
    if (!pixels.empty()) {
        // Upload new texture.
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = w; desc.Height = h;
        desc.MipLevels = desc.ArraySize = 1;
        desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_IMMUTABLE;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        D3D11_SUBRESOURCE_DATA init{};
        init.pSysMem = pixels.data();
        init.SysMemPitch = w * 4;
        ID3D11Texture2D* tex = nullptr;
        ID3D11ShaderResourceView* srv = nullptr;
        if (SUCCEEDED(dev->CreateTexture2D(&desc, &init, &tex)) &&
            SUCCEEDED(dev->CreateShaderResourceView(tex, nullptr, &srv))) {
            if (detail::g_srv) detail::g_srv->Release();
            if (detail::g_tex) detail::g_tex->Release();
            detail::g_srv = srv;
            detail::g_tex = tex;
            detail::g_texW = w; detail::g_texH = h;
            detail::g_uploadedSeq = seq;
        } else {
            if (tex) tex->Release();
            if (srv) srv->Release();
        }
    }
    if (detail::g_srv) {
        // Destination rect in pixels -> NDC.
        detail::RectCB cb{};
        const float x0 = (2.0f * dx) / td.Width - 1.0f;
        const float y0 = 1.0f - (2.0f * dy) / td.Height;
        const float x1 = (2.0f * (dx + (int)detail::g_texW)) / td.Width - 1.0f;
        const float y1 = 1.0f - (2.0f * (dy + (int)detail::g_texH)) / td.Height;
        cb.ndc[0] = x0; cb.ndc[1] = y0; cb.ndc[2] = x1; cb.ndc[3] = y1;
        ID3D11Buffer* cbuf = nullptr;
        D3D11_BUFFER_DESC cbd{};
        cbd.ByteWidth = sizeof(detail::RectCB);
        cbd.Usage = D3D11_USAGE_DYNAMIC;
        cbd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        cbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        if (SUCCEEDED(dev->CreateBuffer(&cbd, nullptr, &cbuf))) {
            D3D11_MAPPED_SUBRESOURCE mapped{};
            if (SUCCEEDED(ctx->Map(cbuf, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
                memcpy(mapped.pData, &cb, sizeof cb);
                ctx->Unmap(cbuf, 0);
            }
            ctx->VSSetShader(detail::g_vs, nullptr, 0);
            ctx->PSSetShader(detail::g_ps, nullptr, 0);
            ctx->VSSetConstantBuffers(0, 1, &cbuf);
            ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
            ctx->IASetInputLayout(nullptr);
            ID3D11ShaderResourceView* srvs[1] = { detail::g_srv };
            ctx->PSSetShaderResources(0, 1, srvs);
            ctx->PSSetSamplers(0, 1, &detail::g_sampler);
            const float blendFactor[4] = { 0, 0, 0, 0 };
            ctx->OMSetBlendState(detail::g_blend, blendFactor, 0xffffffff);
            ctx->OMSetDepthStencilState(detail::g_depth, 0);
            ctx->RSSetState(detail::g_rast);
            ctx->Draw(4, 0);
            ctx->PSSetShaderResources(0, 1, nullptr);
            ctx->VSSetConstantBuffers(0, 1, nullptr);
            drew = true;
            cbuf->Release();
        }
    }
    dev->Release();
    return drew;
}

} // namespace phoenix_plugin_surface
#endif // PHOENIX_PLUGIN_SURFACE_HPP