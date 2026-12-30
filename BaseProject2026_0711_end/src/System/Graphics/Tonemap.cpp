//-----------------------------------------------------------------------------
//! @file   Tonemap.cpp
//! @brief  HDR -> backbuffer. Linear frames: bloom, exposure, ACES, sRGB
//!         encode, FXAA. Other frames: plain copy. ASCII-only.
//!         Device borrowed from DxLib (same pattern as DebugDraw3D).
//!         Flags: --no-native-tonemap (old DxLib blit), --exposure=,
//!         --bloom= (0 = off), --no-fxaa.
//-----------------------------------------------------------------------------
#include "System/Graphics/Tonemap.h"
#include "System/Graphics/Render.h"
#include "System/Graphics/PbrShading.h"

#include <d3dcompiler.h>
#include <algorithm>
#include <cstring>

using Microsoft::WRL::ComPtr;

namespace {

// Stage4 promotion: native DX11 HDR->backbuffer blit is now the DEFAULT seam.
// Opt out with --no-native-tonemap to restore the DxLib copy blit.
bool g_flag = [] {
    const wchar_t* cl = GetCommandLineW();
    return cl == nullptr || wcsstr(cl, L"--no-native-tonemap") == nullptr;
}();

ID3D11Device*                g_device = nullptr;
ID3D11DeviceContext*         g_ctx    = nullptr;
ComPtr<ID3D11VertexShader>   g_vs;
ComPtr<ID3D11PixelShader>    g_ps, g_psDownFirst, g_psDown, g_psUp, g_psCompose, g_psFxaa;
ComPtr<ID3D11Buffer>         g_cb;
ComPtr<ID3D11BlendState>     g_bsAdd;    // bloom: half of each coarser level on top
ComPtr<ID3D11InputLayout>    g_layout;
ComPtr<ID3D11Buffer>         g_vb;    // static fullscreen triangle
ComPtr<ID3D11SamplerState>   g_smpl;
ComPtr<ID3D11RasterizerState> g_rs;
ComPtr<ID3D11BlendState>     g_bs;

struct Target {
    ComPtr<ID3D11RenderTargetView>   rtv;
    ComPtr<ID3D11ShaderResourceView> srv;
    UINT                             w = 0, h = 0;
};
constexpr int kBloomLevels = 6;
Target g_bloom[kBloomLevels];    // half size and down
Target g_ldr;                    // encoded image, input of FXAA

const float g_exposure   = PbrShading::FlagFloat(L"--exposure=", 0.85f);
const float g_bloomScale = PbrShading::FlagFloat(L"--bloom=", 0.8f);
const bool  g_fxaa       = !PbrShading::FlagPresent(L"--no-fxaa");

bool g_ready    = false;
bool g_disabled = false;    // init failed once -> never try again

// Fullscreen triangle (GDC'14): uv.y = 0.5 - pos.y*0.5 so the top of clip
// space (+1) maps to texture row 0, matching DxLib's 2D vertex layout used
// by FillRenderTarget (v=0 at top, v=1 at bottom).
const char* kVs =
    "struct VS_OUT { float4 pos : SV_Position; float2 uv : TEXCOORD0; };\n"
    "VS_OUT main(float2 p : POSITION) { VS_OUT o; o.pos = float4(p, 0.0, 1.0); o.uv = float2(p.x * 0.5 + 0.5, 0.5 - p.y * 0.5); return o; }\n";
const char* kPsCommon =
    "Texture2D<float4> t0 : register(t0);\n"
    "Texture2D<float4> t1 : register(t1);\n"
    "SamplerState ss : register(s0);\n"
    "cbuffer CB : register(b0) { float2 texel; float exposure; float bloom; };\n"    // texel = 1/size of t0
    "float Luma(float3 c){ return dot(c, float3(0.299,0.587,0.114)); }\n"
    "float4 Copy(float4 p:SV_Position, float2 uv:TEXCOORD0):SV_Target { return t0.Sample(ss, uv); }\n"
    // Bloom: 4 bilinear taps down, 3x3 tent up. The first level weights by luma
    // so single very bright pixels do not flicker.
    "float3 Tap(float2 uv, inout float w, bool k){ float3 c = min(t0.Sample(ss, uv).rgb, 64.0); float q = k ? 1.0/(1.0+Luma(c)) : 1.0; w += q; return c*q; }\n"
    "float4 DownN(float2 uv, bool k){ float w = 0.0; float3 c = Tap(uv+texel*float2(-1,-1),w,k)+Tap(uv+texel*float2(1,-1),w,k)+Tap(uv+texel*float2(-1,1),w,k)+Tap(uv+texel*float2(1,1),w,k); return float4(c/w,1.0); }\n"
    // Only light brighter than BLOOM_FROM spreads, so lit ground and props stay sharp.
    "static const float BLOOM_FROM = 0.7; static const float BLOOM_FULL = 1.6;\n"
    "float4 DownFirst(float4 p:SV_Position, float2 uv:TEXCOORD0):SV_Target { float4 c = DownN(uv, true); float peak = max(c.r, max(c.g, c.b)); c.rgb *= smoothstep(BLOOM_FROM, BLOOM_FULL, peak); return c; }\n"
    "float4 Down(float4 p:SV_Position, float2 uv:TEXCOORD0):SV_Target { return DownN(uv, false); }\n"
    "float4 Up(float4 p:SV_Position, float2 uv:TEXCOORD0):SV_Target {\n"
    "  float3 c = 0.0; for(int y=-1;y<=1;++y) for(int x=-1;x<=1;++x) c += t0.Sample(ss, uv+texel*float2(x,y)).rgb*(2-abs(x))*(2-abs(y));\n"
    "  return float4(c/16.0, 1.0); }\n"
    "float3 Aces(float3 x){ return saturate((x*(2.51*x+0.03))/(x*(2.43*x+0.59)+0.14)); }\n"
    "float3 Encode(float3 c){ return lerp(1.055*pow(max(c,1e-5),1.0/2.4)-0.055, c*12.92, step(c, 0.0031308)); }\n"
    "float4 Compose(float4 p:SV_Position, float2 uv:TEXCOORD0):SV_Target {\n"
    "  float3 c = max(t0.Sample(ss, uv).rgb, 0.0);\n"
    "  if(bloom > 0.0) c += t1.Sample(ss, uv).rgb * bloom;\n"
    "  return float4(Encode(Aces(c*exposure)), 1.0); }\n"
    "float4 Fxaa(float4 p:SV_Position, float2 uv:TEXCOORD0):SV_Target {\n"
    "  float3 m = t0.SampleLevel(ss, uv, 0).rgb;\n"
    "  float lm = Luma(m);\n"
    "  float a = Luma(t0.SampleLevel(ss, uv+texel*float2(-1,-1),0).rgb), b = Luma(t0.SampleLevel(ss, uv+texel*float2(1,-1),0).rgb);\n"
    "  float c = Luma(t0.SampleLevel(ss, uv+texel*float2(-1,1),0).rgb), d = Luma(t0.SampleLevel(ss, uv+texel*float2(1,1),0).rgb);\n"
    "  float lo = min(lm, min(min(a,b),min(c,d))), hi = max(lm, max(max(a,b),max(c,d)));\n"
    "  if(hi - lo < max(0.04, hi*0.125)) return float4(m, 1.0);\n"
    "  float2 dir = float2(-((a+b)-(c+d)), (a+c)-(b+d));\n"
    "  float inv = 1.0/(min(abs(dir.x),abs(dir.y)) + max((a+b+c+d)*0.03125, 0.0078125));\n"
    "  dir = clamp(dir*inv, -8.0, 8.0)*texel;\n"
    "  float3 r0 = 0.5*(t0.SampleLevel(ss, uv-dir/6.0,0).rgb + t0.SampleLevel(ss, uv+dir/6.0,0).rgb);\n"
    "  float3 r1 = 0.5*r0 + 0.25*(t0.SampleLevel(ss, uv-dir*0.5,0).rgb + t0.SampleLevel(ss, uv+dir*0.5,0).rgb);\n"
    "  float l1 = Luma(r1);\n"
    "  return float4((l1 < lo || l1 > hi) ? r0 : r1, 1.0); }\n";

struct PosVert { float x, y; };

bool Init()
{
    g_device = reinterpret_cast<ID3D11Device*>(const_cast<void*>(DxLib::GetUseDirect3D11Device()));
    g_ctx    = reinterpret_cast<ID3D11DeviceContext*>(const_cast<void*>(DxLib::GetUseDirect3D11DeviceContext()));
    if(g_device == nullptr || g_ctx == nullptr) return false;

    ComPtr<ID3DBlob> vsBlob, psBlob, err;
    if(FAILED(D3DCompile(kVs, strlen(kVs), nullptr, nullptr, nullptr, "main", "vs_5_0", 0, 0, &vsBlob, &err))) return false;
    if(FAILED(g_device->CreateVertexShader(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), nullptr, &g_vs))) return false;
    const struct { const char* entry; ComPtr<ID3D11PixelShader>* out; } kPasses[] = {
        { "Copy", &g_ps }, { "DownFirst", &g_psDownFirst }, { "Down", &g_psDown },
        { "Up", &g_psUp }, { "Compose", &g_psCompose }, { "Fxaa", &g_psFxaa },
    };
    for(const auto& pass : kPasses) {
        if(FAILED(D3DCompile(kPsCommon, strlen(kPsCommon), nullptr, nullptr, nullptr, pass.entry, "ps_5_0", 0, 0,
                             psBlob.ReleaseAndGetAddressOf(), err.ReleaseAndGetAddressOf()))) return false;
        if(FAILED(g_device->CreatePixelShader(psBlob->GetBufferPointer(), psBlob->GetBufferSize(), nullptr,
                                              pass.out->ReleaseAndGetAddressOf()))) return false;
    }

    D3D11_BUFFER_DESC cbd{};
    cbd.ByteWidth      = 16;
    cbd.Usage          = D3D11_USAGE_DYNAMIC;
    cbd.BindFlags      = D3D11_BIND_CONSTANT_BUFFER;
    cbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if(FAILED(g_device->CreateBuffer(&cbd, nullptr, &g_cb))) return false;

    D3D11_INPUT_ELEMENT_DESC il[] = {
        { "POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 },
    };
    if(FAILED(g_device->CreateInputLayout(il, 1, vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), &g_layout))) return false;

    // Static fullscreen triangle.
    const PosVert kTri[3] = { {-1.0f, -1.0f}, {-1.0f, 3.0f}, {3.0f, -1.0f} };
    D3D11_BUFFER_DESC vbd{};
    vbd.ByteWidth = sizeof(kTri);
    vbd.Usage     = D3D11_USAGE_IMMUTABLE;
    vbd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    D3D11_SUBRESOURCE_DATA sd{ kTri, 0, 0 };
    if(FAILED(g_device->CreateBuffer(&vbd, &sd, &g_vb))) return false;

    D3D11_SAMPLER_DESC spd{};
    spd.Filter         = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    spd.AddressU       = D3D11_TEXTURE_ADDRESS_CLAMP;
    spd.AddressV       = D3D11_TEXTURE_ADDRESS_CLAMP;
    spd.AddressW       = D3D11_TEXTURE_ADDRESS_CLAMP;
    spd.MaxAnisotropy  = 1;
    spd.ComparisonFunc = D3D11_COMPARISON_NEVER;
    if(FAILED(g_device->CreateSamplerState(&spd, &g_smpl))) return false;

    D3D11_RASTERIZER_DESC rsd{};
    rsd.FillMode = D3D11_FILL_SOLID;
    rsd.CullMode = D3D11_CULL_NONE;
    if(FAILED(g_device->CreateRasterizerState(&rsd, &g_rs))) return false;

    D3D11_BLEND_DESC bld{};
    bld.RenderTarget[0].RenderTargetWriteMask = 0xF;
    if(FAILED(g_device->CreateBlendState(&bld, &g_bs))) return false;

    bld.RenderTarget[0].BlendEnable    = TRUE;
    bld.RenderTarget[0].SrcBlend       = D3D11_BLEND_BLEND_FACTOR;
    bld.RenderTarget[0].DestBlend      = D3D11_BLEND_INV_BLEND_FACTOR;
    bld.RenderTarget[0].BlendOp        = D3D11_BLEND_OP_ADD;
    bld.RenderTarget[0].SrcBlendAlpha  = D3D11_BLEND_ONE;
    bld.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ZERO;
    bld.RenderTarget[0].BlendOpAlpha   = D3D11_BLEND_OP_ADD;
    if(FAILED(g_device->CreateBlendState(&bld, &g_bsAdd))) return false;

    g_ready = true;
    return true;
}

//! @brief (re)create a color target when the size changed.
bool Ensure(Target& t, UINT w, UINT h, DXGI_FORMAT fmt)
{
    if(t.rtv != nullptr && t.w == w && t.h == h) return true;
    t = Target{};
    D3D11_TEXTURE2D_DESC td{};
    td.Width            = w;
    td.Height           = h;
    td.MipLevels        = 1;
    td.ArraySize        = 1;
    td.Format           = fmt;
    td.SampleDesc.Count = 1;
    td.Usage            = D3D11_USAGE_DEFAULT;
    td.BindFlags        = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    ComPtr<ID3D11Texture2D> tex;
    if(FAILED(g_device->CreateTexture2D(&td, nullptr, &tex)) ||
       FAILED(g_device->CreateRenderTargetView(tex.Get(), nullptr, &t.rtv)) ||
       FAILED(g_device->CreateShaderResourceView(tex.Get(), nullptr, &t.srv))) {
        t = Target{};
        return false;
    }
    t.w = w;
    t.h = h;
    return true;
}

//! @brief one fullscreen pass. srcW/srcH = size of src0.
void Pass(ID3D11PixelShader* ps, ID3D11RenderTargetView* dst, UINT w, UINT h,
          ID3D11ShaderResourceView* src0, UINT srcW, UINT srcH, ID3D11ShaderResourceView* src1 = nullptr)
{
    D3D11_MAPPED_SUBRESOURCE ms{};
    if(SUCCEEDED(g_ctx->Map(g_cb.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &ms))) {
        const float v[4] = { 1.0f / (float)srcW, 1.0f / (float)srcH, g_exposure, src1 != nullptr ? g_bloomScale : 0.0f };
        memcpy(ms.pData, v, sizeof(v));
        g_ctx->Unmap(g_cb.Get(), 0);
    }
    // Unbind first: a texture must never be source and target at once.
    ID3D11ShaderResourceView* none[2] = { nullptr, nullptr };
    g_ctx->PSSetShaderResources(0, 2, none);
    g_ctx->OMSetRenderTargets(1, &dst, nullptr);
    D3D11_VIEWPORT vp{ 0.0f, 0.0f, (FLOAT)w, (FLOAT)h, 0.0f, 1.0f };
    g_ctx->RSSetViewports(1, &vp);
    D3D11_RECT rc{ 0, 0, (LONG)w, (LONG)h };
    g_ctx->RSSetScissorRects(1, &rc);
    ID3D11ShaderResourceView* srvs[2] = { src0, src1 };
    g_ctx->PSSetShaderResources(0, 2, srvs);
    g_ctx->PSSetShader(ps, nullptr, 0);
    g_ctx->Draw(3, 0);
}

//! @brief blur chain of the HDR image. Returns null when unavailable.
ID3D11ShaderResourceView* Bloom(ID3D11ShaderResourceView* hdr, UINT w, UINT h)
{
    if(g_bloomScale <= 0.0f) return nullptr;
    for(int i = 0; i < kBloomLevels; ++i)
        if(!Ensure(g_bloom[i], (std::max)(w >> (i + 1), 1u), (std::max)(h >> (i + 1), 1u), DXGI_FORMAT_R16G16B16A16_FLOAT)) return nullptr;
    Pass(g_psDownFirst.Get(), g_bloom[0].rtv.Get(), g_bloom[0].w, g_bloom[0].h, hdr, w, h);
    for(int i = 1; i < kBloomLevels; ++i)
        Pass(g_psDown.Get(), g_bloom[i].rtv.Get(), g_bloom[i].w, g_bloom[i].h, g_bloom[i - 1].srv.Get(), g_bloom[i - 1].w, g_bloom[i - 1].h);
    const float half[4] = { 0.5f, 0.5f, 0.5f, 0.5f };
    g_ctx->OMSetBlendState(g_bsAdd.Get(), half, 0xFFFFFFFF);
    for(int i = kBloomLevels - 1; i > 0; --i)
        Pass(g_psUp.Get(), g_bloom[i - 1].rtv.Get(), g_bloom[i - 1].w, g_bloom[i - 1].h, g_bloom[i].srv.Get(), g_bloom[i].w, g_bloom[i].h);
    g_ctx->OMSetBlendState(g_bs.Get(), nullptr, 0xFFFFFFFF);
    return g_bloom[0].srv.Get();
}

}    // namespace

bool Tonemap::Blit(Texture* dest_render_target, Texture* source_texture, bool linear)
{
    if(!g_flag || g_disabled) return false;
    if(dest_render_target == nullptr || source_texture == nullptr) return false;

    if(!g_ready) {
        if(!Init()) {
            g_disabled = true;
            return false;
        }
    }

    ID3D11ShaderResourceView* srcSrv = source_texture->srv();
    ID3D11RenderTargetView*   dstRtv = dest_render_target->rtv();
    if(srcSrv == nullptr || dstRtv == nullptr) {
        g_disabled = true;
        return false;
    }

    // Mirror the old path: remember the active target and restore it at the
    // end (the old code restored via SetRenderTarget(current_target_desc)).
    const TargetDesc prev = GetRenderTarget();

    DxLib::RenderVertex();    // E0 rule: flush the DxLib queue before native draws

    // Save/restore the depth-stencil state around the native pass (E0 state
    // discipline; the present-time leak theory this replaced was disproven
    // by flip-time state probes on 2026-12-09 - restore kept regardless).
    ID3D11DepthStencilState* savedDs = nullptr;
    UINT                     savedRef = 0;
    g_ctx->OMGetDepthStencilState(&savedDs, &savedRef);
    g_ctx->OMSetDepthStencilState(nullptr, 0);

    g_ctx->OMSetBlendState(g_bs.Get(), nullptr, 0xFFFFFFFF);
    g_ctx->RSSetState(g_rs.Get());
    g_ctx->IASetInputLayout(g_layout.Get());
    g_ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    const UINT stride = sizeof(PosVert), offset = 0;
    ID3D11Buffer* vb = g_vb.Get();
    g_ctx->IASetVertexBuffers(0, 1, &vb, &stride, &offset);
    g_ctx->VSSetShader(g_vs.Get(), nullptr, 0);
    g_ctx->PSSetConstantBuffers(0, 1, g_cb.GetAddressOf());
    g_ctx->PSSetSamplers(0, 1, g_smpl.GetAddressOf());

    const UINT srcW = source_texture->width(), srcH = source_texture->height();
    const UINT dstW = dest_render_target->width(), dstH = dest_render_target->height();
    if(!linear) {
        Pass(g_ps.Get(), dstRtv, dstW, dstH, srcSrv, srcW, srcH);
    }
    else {
        ID3D11ShaderResourceView* bloom = Bloom(srcSrv, srcW, srcH);
        if(g_fxaa && Ensure(g_ldr, dstW, dstH, DXGI_FORMAT_R8G8B8A8_UNORM)) {
            Pass(g_psCompose.Get(), g_ldr.rtv.Get(), dstW, dstH, srcSrv, srcW, srcH, bloom);
            Pass(g_psFxaa.Get(), dstRtv, dstW, dstH, g_ldr.srv.Get(), dstW, dstH);
        }
        else {
            Pass(g_psCompose.Get(), dstRtv, dstW, dstH, srcSrv, srcW, srcH, bloom);
        }
    }

    // Unbind t0/s0 so later DxLib/MV1 texture slots see the same state as the
    // old path's SetUseTextureToShader(0,-1).
    ID3D11ShaderResourceView* noneSrv[2] = { nullptr, nullptr };
    g_ctx->PSSetShaderResources(0, 2, noneSrv);
    ID3D11SamplerState*       noneSmpl = nullptr;
    g_ctx->PSSetSamplers(0, 1, &noneSmpl);

    DxLib::RefreshDxLibDirect3DSetting();    // E0 rule: restore DxLib state after native draw
    g_ctx->OMSetDepthStencilState(savedDs, savedRef);
    if(savedDs) savedDs->Release();
    SetRenderTarget(prev);    // engine restore (binds RTV+DSV, RenderVertex, viewport)
    return true;
}
