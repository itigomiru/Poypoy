//-----------------------------------------------------------------------------
//! @file   Tonemap.cpp
//! @brief  Stage4 E3: native tonemapping blit seam (DEFAULT since Stage4
//!         promotion; `--no-native-tonemap` restores the old DxLib blit).
//!         ASCII-only. Device borrowed from DxLib (same pattern as DebugDraw3D).
//!
//! CAVEAT (2026-12-09 night9, unchanged): with the native debug layer
//! (`--native-dbgdraw`, itself default OFF) in the same frame, the presented
//! scene is BLACK (imgui UI still visible). Standalone native tonemap renders
//! correct frames (verification PASS). Do not co-enable native-dbgdraw with
//! native tonemap until E3_PRESENT_INVESTIGATION.md is resolved.
//! Sampler state = linear + clamp to match DxLib SetDrawMode(BILINEAR)
//! + SetTextureAddressMode(CLAMP) used by CopyToRenderTarget.
//-----------------------------------------------------------------------------
#include "System/Graphics/Tonemap.h"
#include "System/Graphics/Render.h"

#include <d3dcompiler.h>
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
ComPtr<ID3D11PixelShader>    g_ps;
ComPtr<ID3D11InputLayout>    g_layout;
ComPtr<ID3D11Buffer>         g_vb;    // static fullscreen triangle
ComPtr<ID3D11SamplerState>   g_smpl;
ComPtr<ID3D11RasterizerState> g_rs;
ComPtr<ID3D11BlendState>     g_bs;
bool g_ready    = false;
bool g_disabled = false;    // init failed once -> never try again

// Fullscreen triangle (GDC'14): uv.y = 0.5 - pos.y*0.5 so the top of clip
// space (+1) maps to texture row 0, matching DxLib's 2D vertex layout used
// by FillRenderTarget (v=0 at top, v=1 at bottom).
const char* kVs =
    "struct VS_OUT { float4 pos : SV_Position; float2 uv : TEXCOORD0; };\n"
    "VS_OUT main(float2 p : POSITION) { VS_OUT o; o.pos = float4(p, 0.0, 1.0); o.uv = float2(p.x * 0.5 + 0.5, 0.5 - p.y * 0.5); return o; }\n";
const char* kPs =
    "Texture2D<float4> DiffuseTexture : register(t0);\n"
    "SamplerState DiffuseSampler : register(s0);\n"
    "float4 main(float4 pos : SV_Position, float2 uv : TEXCOORD0) : SV_Target { return DiffuseTexture.Sample(DiffuseSampler, uv); }\n";

struct PosVert { float x, y; };

bool Init()
{
    g_device = reinterpret_cast<ID3D11Device*>(const_cast<void*>(DxLib::GetUseDirect3D11Device()));
    g_ctx    = reinterpret_cast<ID3D11DeviceContext*>(const_cast<void*>(DxLib::GetUseDirect3D11DeviceContext()));
    if(g_device == nullptr || g_ctx == nullptr) return false;

    ComPtr<ID3DBlob> vsBlob, psBlob, err;
    if(FAILED(D3DCompile(kVs, strlen(kVs), nullptr, nullptr, nullptr, "main", "vs_5_0", 0, 0, &vsBlob, &err))) return false;
    if(FAILED(D3DCompile(kPs, strlen(kPs), nullptr, nullptr, nullptr, "main", "ps_5_0", 0, 0, &psBlob, &err))) return false;
    if(FAILED(g_device->CreateVertexShader(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), nullptr, &g_vs))) return false;
    if(FAILED(g_device->CreatePixelShader(psBlob->GetBufferPointer(), psBlob->GetBufferSize(), nullptr, &g_ps))) return false;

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

    g_ready = true;
    return true;
}

}    // namespace

bool Tonemap::Blit(Texture* dest_render_target, Texture* source_texture)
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

    g_ctx->OMSetRenderTargets(1, &dstRtv, nullptr);
    D3D11_VIEWPORT vp{ 0.0f, 0.0f, (FLOAT)dest_render_target->width(), (FLOAT)dest_render_target->height(), 0.0f, 1.0f };
    g_ctx->RSSetViewports(1, &vp);
    D3D11_RECT rc{ 0, 0, (LONG)dest_render_target->width(), (LONG)dest_render_target->height() };
    g_ctx->RSSetScissorRects(1, &rc);

    g_ctx->OMSetBlendState(g_bs.Get(), nullptr, 0xFFFFFFFF);
    g_ctx->RSSetState(g_rs.Get());
    g_ctx->IASetInputLayout(g_layout.Get());
    g_ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    const UINT stride = sizeof(PosVert), offset = 0;
    ID3D11Buffer* vb = g_vb.Get();
    g_ctx->IASetVertexBuffers(0, 1, &vb, &stride, &offset);
    g_ctx->VSSetShader(g_vs.Get(), nullptr, 0);
    g_ctx->PSSetShader(g_ps.Get(), nullptr, 0);
    g_ctx->PSSetShaderResources(0, 1, &srcSrv);
    g_ctx->PSSetSamplers(0, 1, g_smpl.GetAddressOf());
    g_ctx->Draw(3, 0);

    // Unbind t0/s0 so later DxLib/MV1 texture slots see the same state as the
    // old path's SetUseTextureToShader(0,-1).
    ID3D11ShaderResourceView* noneSrv = nullptr;
    g_ctx->PSSetShaderResources(0, 1, &noneSrv);
    ID3D11SamplerState*       noneSmpl = nullptr;
    g_ctx->PSSetSamplers(0, 1, &noneSmpl);

    DxLib::RefreshDxLibDirect3DSetting();    // E0 rule: restore DxLib state after native draw
    g_ctx->OMSetDepthStencilState(savedDs, savedRef);
    if(savedDs) savedDs->Release();
    SetRenderTarget(prev);    // engine restore (binds RTV+DSV, RenderVertex, viewport)
    return true;
}
