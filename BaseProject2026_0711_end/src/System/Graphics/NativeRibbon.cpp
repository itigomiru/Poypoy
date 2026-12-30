// ASCII-only.
// Procedural ribbon renderer. See NativeRibbon.h.

#include "NativeRibbon.h"

#include <d3dcompiler.h>
#include <wrl/client.h>
#include <algorithm>
#include <cstring>

using Microsoft::WRL::ComPtr;
using namespace DirectX;

namespace NativeRibbon {

namespace {

struct RibbonCB
{
    XMFLOAT4X4 viewProj;
    XMFLOAT4   eye;      // xyz, last point index
    XMFLOAT4   color;    // rgb, gain
    XMFLOAT4   core;     // rgb, core width
    XMFLOAT4   shape;    // head width, tail width, head alpha, tail alpha
    XMFLOAT4   cover;    // cover, head fade
    XMFLOAT4   points[RibbonLook::POINT_MAX];
};
static_assert(RibbonLook::POINT_MAX == 64);    // the shader below uses the same number

// The strip is generated from SV_VertexID.
const char* kCode = "cbuffer CB : register(b0) { float4x4 viewProj; float4 eye; float4 color; float4 core; float4 shape; float4 cover; float4 points[64]; };\n"
                    "struct VO { float4 pos:SV_Position; float2 q:TEXCOORD0; };\n"
                    "VO vs(uint id:SV_VertexID) {\n"
                    "  VO o; int n = (int)(id >> 1); int last = (int)eye.w; float t = n / (float)last; float s = (id & 1) ? 1.0 : -1.0;\n"
                    "  float3 p = points[n].xyz;\n"
                    "  float3 along = points[max(n - 1, 0)].xyz - points[min(n + 1, last)].xyz;\n"
                    "  float3 side = cross(along, eye.xyz - p); side /= max(length(side), 1e-4);\n"
                    "  p += side * s * lerp(shape.x, shape.y, t);\n"
                    "  o.pos = mul(float4(p, 1.0), viewProj); o.q = float2(s, t); return o; }\n"
                    "float4 ps(VO i):SV_Target {\n"
                    "  float x = 1.0 - abs(i.q.x); float glow = x * x * (3.0 - 2.0 * x);\n"
                    "  float mid = smoothstep(1.0 - core.w - 0.15, 1.0 - core.w + 0.15, x) * step(1e-4, core.w);\n"
                    "  float a = glow * lerp(shape.z, shape.w, i.q.y) * smoothstep(0.0, max(cover.y, 1e-4), i.q.y + 1e-4 * step(cover.y, 0.0));\n"
                    "  float3 rgb = lerp(pow(color.rgb, 2.2), pow(core.rgb, 2.2), mid);\n"
                    "  return float4(rgb * a * color.w, saturate(a * cover.x)); }\n";    // premultiplied, linear light

ComPtr<ID3D11Buffer>            g_cb;
ComPtr<ID3D11VertexShader>      g_vs;
ComPtr<ID3D11PixelShader>       g_ps;
ComPtr<ID3D11RasterizerState>   g_rs;
ComPtr<ID3D11DepthStencilState> g_ds;
ComPtr<ID3D11BlendState>        g_bs;
bool                            g_ready  = false;
bool                            g_failed = false;    // do not retry every frame

bool Compile(const char* entry, const char* target, ComPtr<ID3DBlob>& blob)
{
    ComPtr<ID3DBlob> err;
    if(SUCCEEDED(D3DCompile(kCode, strlen(kCode), nullptr, nullptr, nullptr, entry, target, 0, 0, &blob, &err)))
        return true;
    if(err)
        OutputDebugStringA((const char*)err->GetBufferPointer());
    return false;
}

bool Create(ID3D11Device* dev)
{
    D3D11_BUFFER_DESC bd{};
    bd.Usage     = D3D11_USAGE_DEFAULT;
    bd.ByteWidth = (UINT)sizeof(RibbonCB);
    bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    if(FAILED(dev->CreateBuffer(&bd, nullptr, &g_cb)))
        return false;

    ComPtr<ID3DBlob> vs, ps;
    if(!Compile("vs", "vs_5_0", vs) || !Compile("ps", "ps_5_0", ps))
        return false;
    if(FAILED(dev->CreateVertexShader(vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, &g_vs)))
        return false;
    if(FAILED(dev->CreatePixelShader(ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, &g_ps)))
        return false;

    D3D11_RASTERIZER_DESC rd{};
    rd.FillMode        = D3D11_FILL_SOLID;
    rd.CullMode        = D3D11_CULL_NONE;
    rd.DepthClipEnable = TRUE;
    if(FAILED(dev->CreateRasterizerState(&rd, &g_rs)))
        return false;

    D3D11_DEPTH_STENCIL_DESC dd{};
    dd.DepthEnable    = TRUE;
    dd.DepthFunc      = D3D11_COMPARISON_LESS_EQUAL;
    dd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    if(FAILED(dev->CreateDepthStencilState(&dd, &g_ds)))
        return false;

    D3D11_BLEND_DESC bl{};
    auto&            rt      = bl.RenderTarget[0];
    rt.BlendEnable           = TRUE;
    rt.SrcBlend              = D3D11_BLEND_ONE;
    rt.DestBlend             = D3D11_BLEND_INV_SRC_ALPHA;
    rt.BlendOp               = D3D11_BLEND_OP_ADD;
    rt.SrcBlendAlpha         = D3D11_BLEND_ONE;
    rt.DestBlendAlpha        = D3D11_BLEND_ONE;
    rt.BlendOpAlpha          = D3D11_BLEND_OP_ADD;
    rt.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    return SUCCEEDED(dev->CreateBlendState(&bl, &g_bs));
}

}    // namespace

bool Draw(ID3D11Device* dev, ID3D11DeviceContext* ctx, const XMMATRIX& viewProj, const XMFLOAT3& eye, const RibbonLook& look)
{
    const int count = (std::min)(look.count, RibbonLook::POINT_MAX);
    if(count < 2)
        return true;
    if(dev == nullptr || ctx == nullptr || g_failed)
        return false;
    if(!g_ready) {
        g_ready  = Create(dev);
        g_failed = !g_ready;
        if(g_failed)
            return false;
    }

    RibbonCB cb{};
    XMStoreFloat4x4(&cb.viewProj, XMMatrixTranspose(viewProj));
    cb.eye   = XMFLOAT4(eye.x, eye.y, eye.z, (float)(count - 1));
    cb.color = XMFLOAT4(look.color.x, look.color.y, look.color.z, look.gain);
    cb.core  = XMFLOAT4(look.core.x, look.core.y, look.core.z, look.coreWidth);
    cb.shape = XMFLOAT4(look.headWidth, look.tailWidth, look.headAlpha, look.tailAlpha);
    cb.cover = XMFLOAT4(look.cover, look.headFade, 0.0f, 0.0f);
    for(int i = 0; i < count; ++i) cb.points[i] = XMFLOAT4(look.points[i].x, look.points[i].y, look.points[i].z, 0.0f);
    ctx->UpdateSubresource(g_cb.Get(), 0, nullptr, &cb, 0, 0);

    const float factor[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    ctx->IASetInputLayout(nullptr);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    ctx->VSSetConstantBuffers(0, 1, g_cb.GetAddressOf());
    ctx->PSSetConstantBuffers(0, 1, g_cb.GetAddressOf());
    ctx->VSSetShader(g_vs.Get(), nullptr, 0);
    ctx->PSSetShader(g_ps.Get(), nullptr, 0);
    ctx->RSSetState(g_rs.Get());
    ctx->OMSetDepthStencilState(g_ds.Get(), 0);
    ctx->OMSetBlendState(g_bs.Get(), factor, 0xFFFFFFFF);
    ctx->Draw((UINT)count * 2, 0);
    return true;
}

void Shutdown()
{
    g_cb.Reset();
    g_vs.Reset();
    g_ps.Reset();
    g_rs.Reset();
    g_ds.Reset();
    g_bs.Reset();
    g_ready = g_failed = false;
}

}    // namespace NativeRibbon
