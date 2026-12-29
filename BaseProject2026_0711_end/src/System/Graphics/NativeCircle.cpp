// ASCII-only.
// Procedural magic circle renderer. See NativeCircle.h.

#include "NativeCircle.h"

#include <d3dcompiler.h>
#include <wrl/client.h>
#include <cstring>

using Microsoft::WRL::ComPtr;
using namespace DirectX;

namespace NativeCircle {

namespace {

struct CircleCB {
    XMFLOAT4X4 viewProj;
    XMFLOAT4   centerRadius;
    XMFLOAT4   colorOpacity;
    XMFLOAT4   params;    // angle, 0, 0, 0
    XMFLOAT4   axisX;     // the two directions lying in the circle
    XMFLOAT4   axisY;
};

// The quad is generated from SV_VertexID; q spans -1..1 across the circle.
const char* kCode =
    "cbuffer CB : register(b0) { float4x4 viewProj; float4 centerRadius; float4 colorOpacity; float4 params; float4 axisX; float4 axisY; };\n"
    "struct VO { float4 pos:SV_Position; float2 q:TEXCOORD0; };\n"
    "VO vs(uint id:SV_VertexID) {\n"
    "  VO o; o.q = float2((id & 1) ? 1.0 : -1.0, (id & 2) ? 1.0 : -1.0);\n"
    "  float3 w = centerRadius.xyz + (axisX.xyz * o.q.x + axisY.xyz * o.q.y) * centerRadius.w;\n"
    "  o.pos = mul(float4(w, 1.0), viewProj); return o; }\n"
    "float2 turn(float2 p, float a) { float s, c; sincos(a, s, c); return float2(p.x * c - p.y * s, p.x * s + p.y * c); }\n"
    // line of half width w around d = 0; e = how much d changes over one pixel
    "float stroke(float d, float w, float e) { return saturate((w - abs(d)) / e + 0.5) * saturate(2.0 * w / e + 0.35); }\n"
    "float4 ps(VO i):SV_Target {\n"
    "  float r = length(i.q); float er = max(fwidth(r), 1e-4);\n"
    "  float a = stroke(r - 0.94, 0.035, er);\n"
    // letters inside the ring, only when the circle is large enough on screen to read them
    "  float detail = saturate(2.0 - er * 40.0);\n"
    "  float2 p = turn(i.q, params.x);\n"
    "  float cell = (atan2(p.y, p.x) / 6.2831853 + 0.5) * 20.0;\n"
    "  float h = frac(sin(floor(cell) * 12.9898) * 43758.5453);\n"
    "  float u = (frac(cell) - 0.5) * 0.26 + (h - 0.5) * 0.06;\n"
    "  a += stroke(u, 0.016, er) * stroke(r - 0.82, 0.03 + 0.03 * h, er) * detail;\n"
    // six-pointed star, turning the other way
    "  float2 s = turn(i.q, -params.x * 0.7);\n"
    "  float2 ex = ddx(s), ey = ddy(s);\n"
    "  for(int k = 0; k < 6; ++k) {\n"
    "    float2 n; sincos(k * 1.0471976, n.y, n.x);\n"
    "    float e = max(abs(dot(ex, n)) + abs(dot(ey, n)), 1e-4);\n"
    "    float t = dot(s, float2(-n.y, n.x));\n"
    "    a += stroke(dot(s, n) - 0.45, 0.026, e) * step(abs(t), 0.78);\n"
    "  }\n"
    "  a = saturate(a) * 0.95 + 0.10;\n"    // faint film between the lines
    "  a *= saturate((0.985 - r) / er + 0.5) * colorOpacity.w;\n"
    "  return float4(pow(colorOpacity.rgb, 2.2) * 1.6 * a, a);\n"    // premultiplied, linear light
    "}\n";

ComPtr<ID3D11Buffer>            g_cb;
ComPtr<ID3D11VertexShader>      g_vs;
ComPtr<ID3D11PixelShader>       g_ps;
ComPtr<ID3D11RasterizerState>   g_rs;
ComPtr<ID3D11DepthStencilState> g_ds;
ComPtr<ID3D11BlendState>        g_bs;
bool                            g_ready  = false;
bool                            g_failed = false;    // do not retry every frame

bool Create(ID3D11Device* dev)
{
    D3D11_BUFFER_DESC bd{};
    bd.Usage     = D3D11_USAGE_DEFAULT;
    bd.ByteWidth = (UINT)sizeof(CircleCB);
    bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    if(FAILED(dev->CreateBuffer(&bd, nullptr, &g_cb))) return false;

    ComPtr<ID3DBlob> vs, ps, err;
    if(FAILED(D3DCompile(kCode, strlen(kCode), nullptr, nullptr, nullptr, "vs", "vs_5_0", 0, 0, &vs, &err))) return false;
    if(FAILED(D3DCompile(kCode, strlen(kCode), nullptr, nullptr, nullptr, "ps", "ps_5_0", 0, 0, &ps, &err))) return false;
    if(FAILED(dev->CreateVertexShader(vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, &g_vs))) return false;
    if(FAILED(dev->CreatePixelShader(ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, &g_ps))) return false;

    D3D11_RASTERIZER_DESC rd{};
    rd.FillMode        = D3D11_FILL_SOLID;
    rd.CullMode        = D3D11_CULL_NONE;    // visible from below too
    rd.DepthClipEnable = TRUE;
    if(FAILED(dev->CreateRasterizerState(&rd, &g_rs))) return false;

    D3D11_DEPTH_STENCIL_DESC dd{};
    dd.DepthEnable    = TRUE;
    dd.DepthFunc      = D3D11_COMPARISON_LESS_EQUAL;
    dd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    if(FAILED(dev->CreateDepthStencilState(&dd, &g_ds))) return false;

    D3D11_BLEND_DESC bl{};
    auto& rt                 = bl.RenderTarget[0];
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

bool Draw(ID3D11Device* dev, ID3D11DeviceContext* ctx, const XMMATRIX& viewProj, const CircleLook& look)
{
    if(dev == nullptr || ctx == nullptr || g_failed)
        return false;
    if(!g_ready) {
        g_ready  = Create(dev);
        g_failed = !g_ready;
        if(g_failed)
            return false;
    }

    CircleCB cb{};
    XMStoreFloat4x4(&cb.viewProj, XMMatrixTranspose(viewProj));
    cb.centerRadius = XMFLOAT4(look.center.x, look.center.y, look.center.z, look.radius);
    cb.colorOpacity = XMFLOAT4(look.color.x, look.color.y, look.color.z, look.opacity);
    cb.params       = XMFLOAT4(look.angle, 0.0f, 0.0f, 0.0f);
    const XMVECTOR side = XMLoadFloat3(&look.side);
    XMStoreFloat4(&cb.axisX, side);
    XMStoreFloat4(&cb.axisY, XMVector3Cross(side, XMLoadFloat3(&look.normal)));
    ctx->UpdateSubresource(g_cb.Get(), 0, nullptr, &cb, 0, 0);

    const float factor[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
    ctx->IASetInputLayout(nullptr);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    ctx->VSSetShader(g_vs.Get(), nullptr, 0);
    ctx->VSSetConstantBuffers(0, 1, g_cb.GetAddressOf());
    ctx->PSSetShader(g_ps.Get(), nullptr, 0);
    ctx->PSSetConstantBuffers(0, 1, g_cb.GetAddressOf());
    ctx->RSSetState(g_rs.Get());
    ctx->OMSetDepthStencilState(g_ds.Get(), 0);
    ctx->OMSetBlendState(g_bs.Get(), factor, 0xFFFFFFFF);
    ctx->Draw(4, 0);
    return true;
}

void Shutdown()
{
    g_cb.Reset(); g_vs.Reset(); g_ps.Reset();
    g_rs.Reset(); g_ds.Reset(); g_bs.Reset();
    g_ready = g_failed = false;
}

}    // namespace NativeCircle
