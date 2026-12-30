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

constexpr ULONGLONG FLOW_LOOP_MS = 62832;    // 20 pi seconds: every wave in the shader is back at its start

struct CircleCB {
    XMFLOAT4X4 viewProj;
    XMFLOAT4   centerRadius;
    XMFLOAT4   colorOpacity;
    XMFLOAT4   params;    // angle, time in seconds, 0, 0
    XMFLOAT4   axisX;     // the two directions lying in the circle
    XMFLOAT4   axisY;
};

// The quad is generated from SV_VertexID; q spans -1..1 across the circle, and the quad reaches a little
// further (EXTENT) so that the glow around the ring is not cut off.
const char* kCode =
    "cbuffer CB : register(b0) { float4x4 viewProj; float4 centerRadius; float4 colorOpacity; float4 params; float4 axisX; float4 axisY; };\n"
    "static const float EXTENT  = 1.25;\n"
    // radius and half width of the rings, from the outside
    "static const float RING_R  = 0.94,  RING_W  = 0.018;\n"
    "static const float INNER_R = 0.72,  INNER_W = 0.011;\n"
    "static const float HAIR_W  = 0.0045;\n"     // the very thin rings
    "static const float LINE_W  = 0.011;\n"      // sides of the star
    "static const float STAR_D  = 0.36;\n"       // distance of the star's sides from the center (its tips touch the inner ring)
    "static const float STAR_L  = 0.6235;\n"     // half the length of a side = STAR_D * sqrt(3)
    "static const float RUNES   = 26.0;\n"       // number of letters between the rings
    "static const float GLOW    = 0.5;\n"        // strength of the glow around the lines
    "static const float CORE    = 0.6;\n"       // how white the middle of a line is
    "static const float FLOW    = 0.4;\n"        // how much the brightness varies along the lines
    "struct VO { float4 pos:SV_Position; float2 q:TEXCOORD0; };\n"
    "VO vs(uint id:SV_VertexID) {\n"
    "  VO o; o.q = float2((id & 1) ? EXTENT : -EXTENT, (id & 2) ? EXTENT : -EXTENT);\n"
    "  float3 w = centerRadius.xyz + (axisX.xyz * o.q.x + axisY.xyz * o.q.y) * centerRadius.w;\n"
    "  o.pos = mul(float4(w, 1.0), viewProj); return o; }\n"
    "float2 turn(float2 p, float a) { float s, c; sincos(a, s, c); return float2(p.x * c - p.y * s, p.x * s + p.y * c); }\n"
    "float hash(float n) { return frac(sin(n * 12.9898) * 43758.5453); }\n"
    // line of half width w around d = 0; e = how much d changes over one pixel.
    // x = the whole line, y = its hot middle. Lines thinner than a pixel are widened and dimmed instead of breaking up
    "float2 stroke(float d, float w, float e) {\n"
    "  float dim = saturate(w / (0.6 * e) * 0.6 + 0.4); float hw = max(w, 0.6 * e); d = abs(d);\n"
    "  return float2(saturate((hw - d) / e + 0.5), saturate(1.0 - d / (hw * 0.75))) * dim; }\n"
    "float seg(float2 p, float2 a, float2 b) { float2 ba = b - a; return length(p - a - ba * saturate(dot(p - a, ba) / dot(ba, ba))); }\n"
    // letter made of a stem and two slanted strokes picked by the cell number; p spans about -1..1
    "float rune(float2 p, float n) {\n"
    "  float x = floor(hash(n) * 3.0) - 1.0; float side = x > 0.5 ? -1.0 : 1.0;\n"
    "  float2 stem = float2(x * 0.6, 0.0);\n"
    "  float y0 = 1.0 - floor(hash(n + 31.0) * 3.0) * 0.5, y1 = -floor(hash(n + 57.0) * 3.0) * 0.5;\n"
    "  float slant = hash(n + 83.0) > 0.5 ? 0.7 : -0.7;\n"
    "  float d = seg(p, stem + float2(0, -1), stem + float2(0, 1));\n"
    "  d = min(d, seg(p, float2(stem.x, y0), float2(stem.x + side * 0.9, y0 - 0.7)));\n"
    "  return min(d, seg(p, float2(stem.x, y1), float2(stem.x + side * 0.9 * (hash(n + 7.0) > 0.35 ? 1.0 : -1.0), y1 + slant))); }\n"
    "float4 ps(VO i):SV_Target {\n"
    "  float r = length(i.q); float er = max(fwidth(r), 1e-4); float time = params.y;\n"
    "  float2 l = stroke(r - RING_R, RING_W, er);\n"
    "  l = max(l, stroke(r - INNER_R, INNER_W, er));\n"
    "  l = max(l, stroke(r - 0.895, HAIR_W, er) * 0.8);\n"
    "  l = max(l, stroke(r - 0.685, HAIR_W, er) * 0.8);\n"
    "  l = max(l, stroke(r - 0.33, HAIR_W, er) * 0.8);\n"
    // distance to the nearest thick line, for the glow
    "  float d = min(abs(r - RING_R) - RING_W, abs(r - INNER_R) - INNER_W);\n"
    // letters between the rings, only when the circle is large enough on screen to read them
    "  float detail = saturate(2.2 - er * 90.0);\n"
    "  float2 p = turn(i.q, params.x);\n"
    "  float cell = (atan2(p.y, p.x) / 6.2831853 + 0.5) * RUNES;\n"
    "  float2 g = float2((frac(cell) - 0.5) * 6.2831853 * 0.808 / RUNES, r - 0.808) / 0.05;\n"
    "  l = max(l, stroke(rune(g, floor(cell)) * 0.05, 0.0075, er) * detail);\n"
    // six-pointed star inside the inner ring, turning the other way
    "  float2 s = turn(i.q, -params.x * 0.7);\n"
    "  float2 ex = ddx(s), ey = ddy(s);\n"
    "  for(int k = 0; k < 6; ++k) {\n"
    "    float2 n; sincos(k * 1.0471976, n.y, n.x);\n"
    "    float e = max(abs(dot(ex, n)) + abs(dot(ey, n)), 1e-4);\n"
    "    float t = dot(s, float2(-n.y, n.x));\n"
    "    float v = dot(s, n) - STAR_D;\n"
    "    l = max(l, stroke(v, LINE_W, e) * step(abs(t), STAR_L));\n"
    "    d = min(d, length(float2(v, max(abs(t) - STAR_L, 0.0))) - LINE_W);\n"
    "  }\n"
    "  d = max(d, 0.0);\n"
    // brightness slowly running around the circle
    "  float w = atan2(i.q.y, i.q.x);\n"
    "  float flow = 1.0 + FLOW * (0.6 * sin(w * 2.0 - time * 1.7) + 0.4 * sin(w * 5.0 + time * 2.3 + r * 6.0));\n"
    "  float glow = (exp(-d * 40.0) + (r > RING_R ? exp(-d * 14.0) : 0.0)) * GLOW * saturate((EXTENT - r) / (EXTENT - RING_R)) * (1.0 - l.x) * flow;\n"
    "  float film = 0.05 * saturate((RING_R - r) / er + 0.5) * (1.0 - l.x);\n"    // faint film between the lines
    // premultiplied, linear light: deep color at the edge of a line, almost white in the middle;
    // the glow covers less than it adds, so it reads as light
    "  float3 c = pow(colorOpacity.rgb, 2.2);\n"
    "  float3 hot = lerp(c * 1.15, c * 1.4 + 1.6, saturate(l.y * CORE * flow));\n"
    "  float3 rgb = hot * l.x * lerp(1.0, flow, 0.5) + c * (film * 1.6 + glow * 1.5);\n"
    "  return float4(rgb, saturate(l.x * 0.97 + film + glow * 0.45)) * colorOpacity.w;\n"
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
    cb.params       = XMFLOAT4(look.angle, (float)(GetTickCount64() % FLOW_LOOP_MS) * 0.001f, 0.0f, 0.0f);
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
