// ASCII-only.
// Procedural night sky. See NativeSky.h.

#include "NativeSky.h"
#include "PbrShading.h"

#include <d3dcompiler.h>
#include <wrl/client.h>
#include <cstring>

using Microsoft::WRL::ComPtr;
using namespace DirectX;

namespace NativeSky {

namespace {

struct SkyCB {
    XMFLOAT4X4 invViewProj;
    XMFLOAT4   eyeTime;
    XMFLOAT4   earth;    // unit direction, apparent radius
    XMFLOAT4   sun;      // unit direction towards the light of the scene
};

const char* kCode = R"(
cbuffer CB : register(b0) { float4x4 invViewProj; float4 eyeTime; float4 earth; float4 sun; };
struct VO { float4 pos : SV_Position; float2 ndc : TEXCOORD0; };
VO vs(uint id : SV_VertexID) {
    VO o;
    o.ndc = float2(id == 1 ? 3.0 : -1.0, id == 2 ? 3.0 : -1.0);
    o.pos = float4(o.ndc, 1.0, 1.0);    // far plane
    return o;
}
float hash(float3 p) { p = frac(p * float3(0.1031, 0.1030, 0.0973)); p += dot(p, p.yzx + 33.33); return frac((p.x + p.y) * p.z); }
float noise(float3 p) {
    float3 i = floor(p), f = frac(p); f = f * f * (3.0 - 2.0 * f);
    return lerp(lerp(lerp(hash(i), hash(i + float3(1,0,0)), f.x), lerp(hash(i + float3(0,1,0)), hash(i + float3(1,1,0)), f.x), f.y),
                lerp(lerp(hash(i + float3(0,0,1)), hash(i + float3(1,0,1)), f.x), lerp(hash(i + float3(0,1,1)), hash(i + float3(1,1,1)), f.x), f.y), f.z);
}
float fbm(float3 p) { float s = 0.0, a = 0.5; [unroll] for(int i = 0; i < 5; ++i) { s += noise(p) * a; p = p * 2.03 + 7.1; a *= 0.5; } return s; }

// One star in some of the cells of a grid; the view ray's sphere cuts through them.
float3 stars(float3 dir, float scale, float density, float size, float bright) {
    float3 p = dir * scale, cell = floor(p);
    float  h = hash(cell + 17.0);
    if(h > density) return 0.0;
    float3 at      = 0.3 + 0.4 * float3(hash(cell + 3.0), hash(cell + 5.0), hash(cell + 11.0));
    float  glow    = saturate(1.0 - length(frac(p) - at) / size);
    float  twinkle = 0.8 + 0.2 * sin(eyeTime.w * (1.0 + 3.0 * h / density) + h * 900.0);
    float3 tint    = lerp(float3(0.65, 0.78, 1.0), float3(1.0, 0.86, 0.66), hash(cell + 29.0));
    return tint * glow * glow * bright * twinkle * (0.3 + 0.7 * hash(cell + 41.0));
}

float4 ps(VO i) : SV_Target {
    float4 far = mul(float4(i.ndc, 1.0, 1.0), invViewProj);
    float3 dir = normalize(far.xyz / far.w - eyeTime.xyz);

    float3 sky  = lerp(float3(0.0045, 0.0060, 0.0200), float3(0.0010, 0.0014, 0.0060), saturate(dir.y * 1.6));
    float  band = exp(-pow(dot(dir, normalize(float3(0.55, 0.75, -0.30))) * 3.2, 2.0));
    float  dust = fbm(dir * 6.0);
    sky += band * (float3(0.020, 0.016, 0.034) * saturate(dust * 2.0 - 0.5));
    sky += stars(dir, 55.0, 0.10, 0.22, 2.2) + stars(dir, 130.0, 0.10 + 0.10 * band, 0.28, 0.7);

    if(earth.w > 0.0) {
        float3 E = earth.xyz;
        float3 R = normalize(cross(float3(0.0, 1.0, 0.0), E));
        float3 U = cross(E, R);
        float  f = dot(dir, E);
        float2 q = float2(dot(dir, R), dot(dir, U)) / max(f, 0.001) / tan(earth.w);
        float  d = f > 0.0 ? length(q) : 100.0;
        float3 light = normalize(float3(dot(sun.xyz, R), dot(sun.xyz, U), 0.62));    // same side as the scene light, but always partly towards the viewer

        // thin air glowing outside the lit edge
        float lit = saturate(dot(normalize(float3(q, 0.35)), light) * 1.2 + 0.15);
        sky += float3(0.10, 0.32, 0.95) * exp(-max(d - 1.0, 0.0) * 14.0) * lit * 0.55 * step(1.0, d);

        float3 n    = float3(q, sqrt(saturate(1.0 - d * d)));
        float  turn = eyeTime.w * 0.015 + 2.2;
        float  c = cos(turn), s = sin(turn);
        float3 g     = float3(n.x * c + n.z * s, n.y, n.z * c - n.x * s);    // point on the turning ground
        float  land  = smoothstep(0.50, 0.56, fbm(g * 2.3 + 4.0));
        float3 soil  = lerp(float3(0.045, 0.16, 0.035), float3(0.30, 0.22, 0.10), smoothstep(0.42, 0.62, fbm(g * 5.0 + 20.0)));
        float3 base  = lerp(float3(0.010, 0.070, 0.27), soil, land);
        base = lerp(base, float3(0.75, 0.80, 0.85), smoothstep(0.80, 0.90, abs(g.y) + 0.10 * noise(g * 9.0)));
        float cloud = smoothstep(0.50, 0.72, fbm(g * float3(3.2, 6.0, 3.2) + float3(eyeTime.w * 0.01, 40.0, 0.0)));
        base = lerp(base, 0.85, cloud * 0.85);
        float  day  = smoothstep(-0.10, 0.55, dot(n, light));
        float  spec = pow(saturate(dot(n, normalize(light + float3(0.0, 0.0, 1.0)))), 50.0) * (1.0 - land) * (1.0 - cloud) * 0.35;
        float  rim  = pow(1.0 - n.z, 3.0);
        float3 globe = base * (day * 1.25 + 0.006) + spec + float3(0.12, 0.38, 1.0) * rim * day * 0.8;
        float  edge  = fwidth(d) + 0.0001;
        sky = lerp(sky, globe, saturate((1.0 - d) / edge + 0.5));
    }
    return float4(sky, 0.0);
}
)";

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
    bd.ByteWidth = (UINT)sizeof(SkyCB);
    bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    if(FAILED(dev->CreateBuffer(&bd, nullptr, &g_cb))) return false;

    ComPtr<ID3DBlob> vs, ps, err;
    if(FAILED(D3DCompile(kCode, strlen(kCode), nullptr, nullptr, nullptr, "vs", "vs_5_0", 0, 0, &vs, &err)) ||
       FAILED(D3DCompile(kCode, strlen(kCode), nullptr, nullptr, nullptr, "ps", "ps_5_0", 0, 0, &ps, &err))) {
        if(err != nullptr) OutputDebugStringA((const char*)err->GetBufferPointer());
        return false;
    }
    if(FAILED(dev->CreateVertexShader(vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, &g_vs))) return false;
    if(FAILED(dev->CreatePixelShader(ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, &g_ps))) return false;

    D3D11_RASTERIZER_DESC rd{};
    rd.FillMode        = D3D11_FILL_SOLID;
    rd.CullMode        = D3D11_CULL_NONE;
    rd.DepthClipEnable = TRUE;
    if(FAILED(dev->CreateRasterizerState(&rd, &g_rs))) return false;

    D3D11_DEPTH_STENCIL_DESC dd{};
    dd.DepthEnable    = TRUE;
    dd.DepthFunc      = D3D11_COMPARISON_LESS_EQUAL;
    dd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    if(FAILED(dev->CreateDepthStencilState(&dd, &g_ds))) return false;

    D3D11_BLEND_DESC bl{};
    bl.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    return SUCCEEDED(dev->CreateBlendState(&bl, &g_bs));
}

}    // namespace

bool Draw(ID3D11Device* dev, ID3D11DeviceContext* ctx, const XMMATRIX& viewProj, const XMFLOAT3& eye, const SkyLook& look)
{
    if(dev == nullptr || ctx == nullptr || g_failed)
        return false;
    if(!g_ready) {
        g_ready  = Create(dev);
        g_failed = !g_ready;
        if(g_failed)
            return false;
    }

    SkyCB cb{};
    XMStoreFloat4x4(&cb.invViewProj, XMMatrixTranspose(XMMatrixInverse(nullptr, viewProj)));
    cb.eyeTime = XMFLOAT4(eye.x, eye.y, eye.z, look.time);
    XMStoreFloat4(&cb.earth, XMVectorSetW(XMVector3Normalize(XMLoadFloat3(&look.earthDir)), look.earthRadius));
    XMStoreFloat4(&cb.sun, PbrShading::LightToDir());
    ctx->UpdateSubresource(g_cb.Get(), 0, nullptr, &cb, 0, 0);

    const float factor[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
    ctx->IASetInputLayout(nullptr);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx->VSSetShader(g_vs.Get(), nullptr, 0);
    ctx->PSSetShader(g_ps.Get(), nullptr, 0);
    ctx->GSSetShader(nullptr, nullptr, 0);
    ctx->VSSetConstantBuffers(0, 1, g_cb.GetAddressOf());
    ctx->PSSetConstantBuffers(0, 1, g_cb.GetAddressOf());
    ctx->RSSetState(g_rs.Get());
    ctx->OMSetDepthStencilState(g_ds.Get(), 0);
    ctx->OMSetBlendState(g_bs.Get(), factor, 0xffffffff);
    ctx->Draw(3, 0);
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
    g_ready  = false;
    g_failed = false;
}

}    // namespace NativeSky
