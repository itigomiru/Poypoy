// ASCII-only.
// Procedural energy wall renderer. See NativeWall.h.

#include "NativeWall.h"

#include <d3dcompiler.h>
#include <wrl/client.h>
#include <algorithm>
#include <cmath>
#include <cstring>

using Microsoft::WRL::ComPtr;
using namespace DirectX;

namespace NativeWall {

namespace {

constexpr int   SEGMENTS  = 192;     // sides of the round wall
constexpr float SINK      = 5.0f;    // the wall reaches this far into the ground, so bumps never leave a gap
constexpr float CELL_SIZE = 7.0f;    // width of one hexagon

struct WallCB {
    XMFLOAT4X4 viewProj;
    XMFLOAT4   centerRadius;
    XMFLOAT4   shape;       // height, sink, segments, hexagons around the wall
    XMFLOAT4   flow;        // time, opacity, spark size, spark speed
    XMFLOAT4   color;       // rgb, spot count
    XMFLOAT4   spotColor;   // rgb, boost
    XMFLOAT4   right;       // camera right, spot radius
    XMFLOAT4   up;          // camera up, 0
    XMFLOAT4   spots[WallLook::SPOT_MAX];
};

// Both the wall strip and the sparks are generated from SV_VertexID.
const char* kCode =
    "cbuffer CB : register(b0) { float4x4 viewProj; float4 centerRadius; float4 shape; float4 flow; float4 color; float4 spotColor; float4 right; float4 up; float4 spots[8]; };\n"
    // 0 on the surface of a spot's ball, rising smoothly to 1 towards its center; overlapping balls blend
    "float hot(float3 p) {\n"
    "  float rest = 1.0;\n"
    "  for(int k = 0; k < (int)color.w; ++k) rest *= 1.0 - smoothstep(0.0, 0.7, 1.0 - distance(p, spots[k].xyz) / max(right.w, 1e-4));\n"
    "  return 1.0 - rest; }\n"
    "struct VO { float4 pos:SV_Position; float3 w:TEXCOORD0; float2 q:TEXCOORD1; };\n"
    "VO vs(uint id:SV_VertexID) {\n"
    "  VO o; float t = (id >> 1) / shape.z; float s, c; sincos(t * 6.2831853, s, c);\n"
    "  float y = (id & 1) ? shape.x : -shape.y;\n"
    "  o.w = centerRadius.xyz + float3(c * centerRadius.w, y, s * centerRadius.w);\n"
    "  o.q = float2(t, y);\n"
    "  o.pos = mul(float4(o.w, 1.0), viewProj); return o; }\n"
    "float4 ps(VO i):SV_Target {\n"
    "  float v = saturate(i.q.y / shape.x); float h = hot(i.w);\n"
    "  float fall = (1.0 - v) * (1.0 - v);\n"
    // hexagon grid: distance to the nearest cell border
    "  float cells = shape.w; float size = 6.2831853 * centerRadius.w / cells;\n"
    "  float2 p = float2(i.q.x * cells, i.q.y / size); float2 r = float2(1.0, 1.7320508);\n"
    "  float2 a = (frac(p / r) - 0.5) * r; float2 b = (frac(p / r + 0.5) - 0.5) * r;\n"
    "  float2 g = dot(a, a) < dot(b, b) ? a : b; g = abs(g);\n"
    "  float d = 0.5 - max(g.x, dot(g, float2(0.5, 0.8660254)));\n"
    "  float e = max(max(fwidth(p.x), fwidth(p.y)), 1e-4);\n"
    "  float net = saturate((0.03 - d) / e + 0.5) * saturate(0.06 / e + 0.2);\n"
    // soft bands climbing the wall
    "  float band = 0.5 + 0.5 * sin(i.q.y * 0.55 - flow.x * 2.2 + 1.5 * sin(i.q.x * 6.2831853 * 9.0 + flow.x * 0.4));\n"
    "  float foot = exp(-max(i.q.y, 0.0) * 0.9);\n"
    "  float x = 0.03 + fall * (0.10 + 0.07 * band) + net * (0.06 + 0.22 * fall) + foot * 0.45;\n"
    "  x *= saturate((1.0 - v) * 6.0) * flow.y * lerp(1.0, spotColor.w, h);\n"
    "  float3 rgb = pow(lerp(color.rgb, spotColor.rgb, h), 2.2);\n"
    "  return float4(rgb * x * 1.5, saturate(x * 0.8)); }\n"    // premultiplied, linear light
    "uint mix(uint x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; x ^= x >> 16; return x; }\n"
    "float rnd(inout uint s) { s = mix(s + 0x9e3779b9u); return (s & 0xffffffu) / 16777216.0; }\n"
    "struct SO { float4 pos:SV_Position; float2 q:TEXCOORD0; float2 k:TEXCOORD1; };\n"
    "SO vsSpark(uint id:SV_VertexID) {\n"
    "  static const float2 quad[6] = { float2(-1,-1), float2(1,-1), float2(-1,1), float2(-1,1), float2(1,-1), float2(1,1) };\n"
    "  uint n = id / 6; float2 q = quad[id % 6]; uint s = mix(n + 1);\n"
    "  float rate = flow.w * (0.6 + 0.8 * rnd(s)) / shape.x;\n"
    "  float t = flow.x * rate + rnd(s); s = mix(s ^ (uint)floor(t)); t = frac(t);\n"    // a new place every time it is born again
    "  float ang = rnd(s) * 6.2831853; float top = shape.x * (0.55 + 0.45 * rnd(s)); float sz = flow.z * (0.5 + 0.5 * rnd(s));\n"
    "  float rad = centerRadius.w - 1.5 * rnd(s) + 0.5 * sin(t * 9.0 + ang * 40.0);\n"
    "  float sn, cs; sincos(ang, sn, cs);\n"
    "  float3 w = centerRadius.xyz + float3(cs * rad, t * top, sn * rad);\n"
    "  float h = hot(w);\n"
    "  sz *= lerp(1.0, 1.4, h);\n"
    "  w += (right.xyz * q.x + up.xyz * q.y) * sz;\n"
    "  SO o; o.pos = mul(float4(w, 1.0), viewProj); o.q = q; o.k = float2(smoothstep(0.0, 0.08, t) * (1.0 - t), h); return o; }\n"
    "float4 psSpark(SO i):SV_Target {\n"
    "  float r = dot(i.q, i.q); float x = saturate(exp(-r * 4.0) - 0.02) * i.k.x * lerp(0.75, 1.0, i.k.y);\n"
    "  float3 rgb = pow(lerp(color.rgb, spotColor.rgb, i.k.y), 2.2) + 0.15;\n"
    "  return float4(rgb * x * lerp(1.6, 1.6 * spotColor.w, i.k.y), x * 0.5); }\n";

ComPtr<ID3D11Buffer>            g_cb;
ComPtr<ID3D11VertexShader>      g_vs;
ComPtr<ID3D11PixelShader>       g_ps;
ComPtr<ID3D11VertexShader>      g_vsSpark;
ComPtr<ID3D11PixelShader>       g_psSpark;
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
    bd.ByteWidth = (UINT)sizeof(WallCB);
    bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    if(FAILED(dev->CreateBuffer(&bd, nullptr, &g_cb))) return false;

    ComPtr<ID3DBlob> vs, ps, vsSpark, psSpark;
    if(!Compile("vs", "vs_5_0", vs) || !Compile("ps", "ps_5_0", ps) || !Compile("vsSpark", "vs_5_0", vsSpark) || !Compile("psSpark", "ps_5_0", psSpark))
        return false;
    if(FAILED(dev->CreateVertexShader(vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, &g_vs))) return false;
    if(FAILED(dev->CreatePixelShader(ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, &g_ps))) return false;
    if(FAILED(dev->CreateVertexShader(vsSpark->GetBufferPointer(), vsSpark->GetBufferSize(), nullptr, &g_vsSpark))) return false;
    if(FAILED(dev->CreatePixelShader(psSpark->GetBufferPointer(), psSpark->GetBufferSize(), nullptr, &g_psSpark))) return false;

    D3D11_RASTERIZER_DESC rd{};
    rd.FillMode        = D3D11_FILL_SOLID;
    rd.CullMode        = D3D11_CULL_NONE;    // both sides are visible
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

bool Draw(ID3D11Device* dev, ID3D11DeviceContext* ctx, const XMMATRIX& viewProj, const XMFLOAT3& camRight, const XMFLOAT3& camUp, const WallLook& look)
{
    if(dev == nullptr || ctx == nullptr || g_failed)
        return false;
    if(!g_ready) {
        g_ready  = Create(dev);
        g_failed = !g_ready;
        if(g_failed)
            return false;
    }

    const int spotCount = std::clamp(look.spotCount, 0, WallLook::SPOT_MAX);

    WallCB cb{};
    XMStoreFloat4x4(&cb.viewProj, XMMatrixTranspose(viewProj));
    cb.centerRadius = XMFLOAT4(look.center.x, look.center.y, look.center.z, look.radius);
    // a whole number of hexagons, so the pattern closes without a seam
    cb.shape     = XMFLOAT4(look.height, SINK, (float)SEGMENTS, (std::max)(std::round(XM_2PI * look.radius / CELL_SIZE), 1.0f));
    cb.flow      = XMFLOAT4(look.time, look.opacity, look.sparkSize, look.sparkSpeed);
    cb.color     = XMFLOAT4(look.color.x, look.color.y, look.color.z, (float)spotCount);
    cb.spotColor = XMFLOAT4(look.spotColor.x, look.spotColor.y, look.spotColor.z, look.spotBoost);
    cb.right     = XMFLOAT4(camRight.x, camRight.y, camRight.z, look.spotRadius);
    cb.up        = XMFLOAT4(camUp.x, camUp.y, camUp.z, 0.0f);
    for(int i = 0; i < spotCount; ++i) cb.spots[i] = XMFLOAT4(look.spots[i].x, look.spots[i].y, look.spots[i].z, 0.0f);
    ctx->UpdateSubresource(g_cb.Get(), 0, nullptr, &cb, 0, 0);

    const float factor[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
    ctx->IASetInputLayout(nullptr);
    ctx->VSSetConstantBuffers(0, 1, g_cb.GetAddressOf());
    ctx->PSSetConstantBuffers(0, 1, g_cb.GetAddressOf());
    ctx->RSSetState(g_rs.Get());
    ctx->OMSetDepthStencilState(g_ds.Get(), 0);
    ctx->OMSetBlendState(g_bs.Get(), factor, 0xFFFFFFFF);

    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    ctx->VSSetShader(g_vs.Get(), nullptr, 0);
    ctx->PSSetShader(g_ps.Get(), nullptr, 0);
    ctx->Draw((SEGMENTS + 1) * 2, 0);

    if(look.sparks > 0) {
        ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        ctx->VSSetShader(g_vsSpark.Get(), nullptr, 0);
        ctx->PSSetShader(g_psSpark.Get(), nullptr, 0);
        ctx->Draw((UINT)look.sparks * 6, 0);
    }
    return true;
}

void Shutdown()
{
    g_cb.Reset(); g_vs.Reset(); g_ps.Reset(); g_vsSpark.Reset(); g_psSpark.Reset();
    g_rs.Reset(); g_ds.Reset(); g_bs.Reset();
    g_ready = g_failed = false;
}

}    // namespace NativeWall
