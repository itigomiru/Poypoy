// ASCII-only.
// Translucent rim-lit sphere renderer. See NativeSphere.h.

#include "NativeSphere.h"

#include <d3dcompiler.h>
#include <wrl/client.h>
#include <cmath>
#include <cstring>
#include <vector>

using Microsoft::WRL::ComPtr;
using namespace DirectX;

namespace NativeSphere {

namespace {

constexpr int SLICES = 48;    // around the vertical axis
constexpr int STACKS = 24;    // from pole to pole

struct SphereCB {
    XMFLOAT4X4 viewProj;
    XMFLOAT4   centerRadius;
    XMFLOAT4   colorOpacity;
    XMFLOAT4   eye;
    XMFLOAT4   look;      // body, rim, highlight, band
    XMFLOAT4   ground;    // groundY, bandWidth, clipAbove, 0
};

const char* kCode =
    "cbuffer CB : register(b0) { float4x4 viewProj; float4 centerRadius; float4 colorOpacity; float4 eye; float4 look; float4 ground; };\n"
    "struct VO { float4 pos:SV_Position; float3 n:TEXCOORD0; float3 w:TEXCOORD1; };\n"
    "VO vs(float3 p:POSITION) { VO o; o.n = p; o.w = centerRadius.xyz + p * centerRadius.w; o.pos = mul(float4(o.w, 1.0), viewProj); return o; }\n"
    "float4 ps(VO i):SV_Target {\n"
    "  clip(ground.z - i.w.y);\n"
    "  float3 N = normalize(i.n); float3 V = normalize(eye.xyz - i.w);\n"
    "  float nv = dot(N, V);\n"
    "  float a = look.x + look.y * pow(1.0 - saturate(abs(nv)), 2.5);\n"
    "  a += look.w * saturate(1.0 - abs(i.w.y - ground.x) / ground.y);\n"
    "  a = saturate(a) * colorOpacity.w;\n"
    "  float3 H = normalize(V + normalize(float3(0.35, 1.0, 0.25)));\n"
    "  float g = nv > 0.0 ? pow(saturate(dot(N, H)), 90.0) * look.z * colorOpacity.w : 0.0;\n"
    "  return float4(pow(colorOpacity.rgb, 2.2) * a + g, saturate(a + g));\n"    // premultiplied, linear light
    "}\n";

ComPtr<ID3D11Buffer>            g_vb, g_ib, g_cb;
ComPtr<ID3D11VertexShader>      g_vs;
ComPtr<ID3D11PixelShader>       g_ps;
ComPtr<ID3D11InputLayout>       g_layout;
ComPtr<ID3D11RasterizerState>   g_rs;
ComPtr<ID3D11DepthStencilState> g_ds;
ComPtr<ID3D11BlendState>        g_bs;
UINT                            g_index_count = 0;
bool                            g_ready       = false;
bool                            g_failed      = false;    // do not retry every frame

bool Create(ID3D11Device* dev)
{
    std::vector<XMFLOAT3> vertices;
    std::vector<UINT16>   indices;
    for(int y = 0; y <= STACKS; ++y) {
        const float v = XM_PI * y / STACKS;
        for(int x = 0; x <= SLICES; ++x) {
            const float u = XM_2PI * x / SLICES;
            vertices.push_back(XMFLOAT3(std::sin(v) * std::cos(u), std::cos(v), std::sin(v) * std::sin(u)));
        }
    }
    for(int y = 0; y < STACKS; ++y) {
        for(int x = 0; x < SLICES; ++x) {
            const UINT16 a = (UINT16)(y * (SLICES + 1) + x);
            const UINT16 b = (UINT16)(a + SLICES + 1);
            for(UINT16 i : { a, b, (UINT16)(a + 1), (UINT16)(a + 1), b, (UINT16)(b + 1) }) indices.push_back(i);
        }
    }
    g_index_count = (UINT)indices.size();

    D3D11_BUFFER_DESC bd{};
    bd.Usage     = D3D11_USAGE_DEFAULT;
    bd.ByteWidth = (UINT)(vertices.size() * sizeof(XMFLOAT3));
    bd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    D3D11_SUBRESOURCE_DATA init{ vertices.data(), 0, 0 };
    if(FAILED(dev->CreateBuffer(&bd, &init, &g_vb))) return false;
    bd.ByteWidth = (UINT)(indices.size() * sizeof(UINT16));
    bd.BindFlags = D3D11_BIND_INDEX_BUFFER;
    init.pSysMem = indices.data();
    if(FAILED(dev->CreateBuffer(&bd, &init, &g_ib))) return false;
    bd.ByteWidth = (UINT)sizeof(SphereCB);
    bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    if(FAILED(dev->CreateBuffer(&bd, nullptr, &g_cb))) return false;

    ComPtr<ID3DBlob> vs, ps, err;
    if(FAILED(D3DCompile(kCode, strlen(kCode), nullptr, nullptr, nullptr, "vs", "vs_5_0", 0, 0, &vs, &err))) return false;
    if(FAILED(D3DCompile(kCode, strlen(kCode), nullptr, nullptr, nullptr, "ps", "ps_5_0", 0, 0, &ps, &err))) return false;
    if(FAILED(dev->CreateVertexShader(vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, &g_vs))) return false;
    if(FAILED(dev->CreatePixelShader(ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, &g_ps))) return false;
    const D3D11_INPUT_ELEMENT_DESC il{ "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 };
    if(FAILED(dev->CreateInputLayout(&il, 1, vs->GetBufferPointer(), vs->GetBufferSize(), &g_layout))) return false;

    D3D11_RASTERIZER_DESC rd{};
    rd.FillMode        = D3D11_FILL_SOLID;
    rd.CullMode        = D3D11_CULL_NONE;    // the far side shows through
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

bool Draw(ID3D11Device* dev, ID3D11DeviceContext* ctx, const XMMATRIX& viewProj, const XMFLOAT3& eye, const SphereLook& look)
{
    if(dev == nullptr || ctx == nullptr || g_failed)
        return false;
    if(!g_ready) {
        g_ready  = Create(dev);
        g_failed = !g_ready;
        if(g_failed)
            return false;
    }

    SphereCB cb{};
    XMStoreFloat4x4(&cb.viewProj, XMMatrixTranspose(viewProj));
    cb.centerRadius = XMFLOAT4(look.center.x, look.center.y, look.center.z, look.radius);
    cb.colorOpacity = XMFLOAT4(look.color.x, look.color.y, look.color.z, look.opacity);
    cb.eye          = XMFLOAT4(eye.x, eye.y, eye.z, 1.0f);
    cb.look         = XMFLOAT4(look.body, look.rim, look.highlight, look.band);
    cb.ground       = XMFLOAT4(look.groundY, look.bandWidth > 0.0f ? look.bandWidth : 1.0f, look.clipAbove, 0.0f);
    ctx->UpdateSubresource(g_cb.Get(), 0, nullptr, &cb, 0, 0);

    const UINT  stride = (UINT)sizeof(XMFLOAT3), offset = 0;
    const float factor[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
    ctx->IASetInputLayout(g_layout.Get());
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx->IASetVertexBuffers(0, 1, g_vb.GetAddressOf(), &stride, &offset);
    ctx->IASetIndexBuffer(g_ib.Get(), DXGI_FORMAT_R16_UINT, 0);
    ctx->VSSetShader(g_vs.Get(), nullptr, 0);
    ctx->VSSetConstantBuffers(0, 1, g_cb.GetAddressOf());
    ctx->PSSetShader(g_ps.Get(), nullptr, 0);
    ctx->PSSetConstantBuffers(0, 1, g_cb.GetAddressOf());
    ctx->RSSetState(g_rs.Get());
    ctx->OMSetDepthStencilState(g_ds.Get(), 0);
    ctx->OMSetBlendState(g_bs.Get(), factor, 0xFFFFFFFF);
    ctx->DrawIndexed(g_index_count, 0, 0);
    return true;
}

void Shutdown()
{
    g_vb.Reset(); g_ib.Reset(); g_cb.Reset();
    g_vs.Reset(); g_ps.Reset(); g_layout.Reset();
    g_rs.Reset(); g_ds.Reset(); g_bs.Reset();
    g_ready = g_failed = false;
}

}    // namespace NativeSphere
