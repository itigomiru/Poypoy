//-----------------------------------------------------------------------------
//! @file   DebugDraw3D.cpp
//! @brief  Stage4 E2: native debug draw implementation. ASCII-only.
//!         Layer order/state rules follow RENDER_MIGRATION_PLAN.md section 8:
//!         DxLib::RenderVertex() -> own state -> draw -> RefreshDxLib().
//!         CB packing convention copied from GameRender (verified in E0):
//!         store XMMatrixTranspose(matrix), HLSL mul(v, M).
//-----------------------------------------------------------------------------
#include "System/Graphics/DebugDraw3D.h"

#include <d3dcompiler.h>
#include <vector>
#include <cstring>
#include <cmath>

using Microsoft::WRL::ComPtr;
using namespace DirectX;

namespace DebugDraw3D {

namespace {

struct Vert {
    XMFLOAT4 pos;    // xyz world position
    XMFLOAT4 col;    // rgba [0,1]
};

// Old path = pass-through to DxLib (default). Flag switches to native.
bool g_native = [] {
    const wchar_t* cl = GetCommandLineW();
    return cl != nullptr && wcsstr(cl, L"--native-dbgdraw") != nullptr;
}();

ID3D11Device*                g_device = nullptr;
ID3D11DeviceContext*         g_ctx    = nullptr;
ComPtr<ID3D11VertexShader>   g_vs;
ComPtr<ID3D11PixelShader>    g_ps;
ComPtr<ID3D11InputLayout>    g_layout;
ComPtr<ID3D11Buffer>         g_cb;
ComPtr<ID3D11RasterizerState> g_rs;
ComPtr<ID3D11DepthStencilState> g_dsDepth;    // test LESS_EQUAL, no write
ComPtr<ID3D11DepthStencilState> g_dsNone;     // test off, no write
ComPtr<ID3D11BlendState>     g_bs;
bool g_ready = false;

std::vector<Vert> g_depthBuf;
std::vector<Vert> g_freeBuf;

struct DynVb {
    ComPtr<ID3D11Buffer> buf;
    UINT capVerts = 0;
    bool Ensure(ID3D11Device* dev, UINT need) {
        if(need <= capVerts) return true;
        UINT cap = (need < 1024u) ? 1024u : need * 2u;
        buf = nullptr;
        D3D11_BUFFER_DESC bd{};
        bd.ByteWidth        = cap * sizeof(Vert);
        bd.Usage            = D3D11_USAGE_DYNAMIC;
        bd.BindFlags        = D3D11_BIND_VERTEX_BUFFER;
        bd.CPUAccessFlags   = D3D11_CPU_ACCESS_WRITE;
        if(FAILED(dev->CreateBuffer(&bd, nullptr, &buf))) return false;
        capVerts = cap;
        return true;
    }
};
DynVb g_depthVb, g_freeVb;

bool g_hasView = false;
XMFLOAT4X4 g_vp;    // stored transposed (cbuffer convention, see header)

// Row-major engine (hlslpp) matrix -> XMMATRIX (XMFLOAT4X4 ctor is the same
// row-major byte order; both are 16 contiguous floats, verified by the
// VectorMath.h load() pattern).
XMMATRIX loadXM(const matrix& m)
{
    const XMFLOAT4X4& f = *reinterpret_cast<const XMFLOAT4X4*>(&m);
    return XMLoadFloat4x4(&f);
}

void pushLine(std::vector<Vert>& buf, const DxLib::VECTOR& a, const DxLib::VECTOR& b, u32 col)
{
    Vert v0;
    v0.pos = XMFLOAT4(a.x, a.y, a.z, 1.0f);
    v0.col = XMFLOAT4(((col >> 16) & 0xFF) / 255.0f, ((col >> 8) & 0xFF) / 255.0f, (col & 0xFF) / 255.0f, 1.0f);
    Vert v1 = v0;
    v1.pos = XMFLOAT4(b.x, b.y, b.z, 1.0f);
    buf.push_back(v0);
    buf.push_back(v1);
}

// Horizontal ring at height y with radius rr. n segments.
void pushRingY(std::vector<Vert>& buf, const DxLib::VECTOR& c, float rr, float y, int n, u32 col)
{
    for(int i = 0; i < n; ++i) {
        float t0 = (float)i / (float)n * 2.0f * 3.14159265f;
        float t1 = (float)(i + 1) / (float)n * 2.0f * 3.14159265f;
        pushLine(buf, DxLib::VECTOR{ c.x + rr * cosf(t0), c.y + y, c.z + rr * sinf(t0) },
                 DxLib::VECTOR{ c.x + rr * cosf(t1), c.y + y, c.z + rr * sinf(t1) }, col);
    }
}

// Ring in a plane spanned by unit basis u/v around center c, radius rr.
void pushRing(std::vector<Vert>& buf, const DxLib::VECTOR& c, const XMFLOAT3& u, const XMFLOAT3& v, float rr, int n, u32 col)
{
    for(int i = 0; i < n; ++i) {
        float t0 = (float)i / (float)n * 2.0f * 3.14159265f;
        float t1 = (float)(i + 1) / (float)n * 2.0f * 3.14159265f;
        DxLib::VECTOR p0{ c.x + rr * (cosf(t0) * u.x + sinf(t0) * v.x),
                          c.y + rr * (cosf(t0) * u.y + sinf(t0) * v.y),
                          c.z + rr * (cosf(t0) * u.z + sinf(t0) * v.z) };
        DxLib::VECTOR p1{ c.x + rr * (cosf(t1) * u.x + sinf(t1) * v.x),
                          c.y + rr * (cosf(t1) * u.y + sinf(t1) * v.y),
                          c.z + rr * (cosf(t1) * u.z + sinf(t1) * v.z) };
        pushLine(buf, p0, p1, col);
    }
}

bool Init()
{
    g_device = reinterpret_cast<ID3D11Device*>(const_cast<void*>(DxLib::GetUseDirect3D11Device()));
    g_ctx    = reinterpret_cast<ID3D11DeviceContext*>(const_cast<void*>(DxLib::GetUseDirect3D11DeviceContext()));
    if(g_device == nullptr || g_ctx == nullptr) return false;

    static const char* kVs =
        "cbuffer CB : register(b0) { float4x4 vp; };\n"
        "struct VI { float3 pos:POSITION; float4 col:COLOR; };\n"
        "struct VO { float4 pos:SV_Position; float4 col:COLOR; };\n"
        "VO main(VI i){ VO o; o.pos = mul(float4(i.pos,1.0), vp); o.col = i.col; return o; }\n";
    static const char* kPs =
        "float4 main(float4 pos:SV_Position, float4 col:COLOR):SV_Target { return col; }\n";

    ComPtr<ID3DBlob> vsBlob, psBlob, err;
    if(FAILED(D3DCompile(kVs, strlen(kVs), nullptr, nullptr, nullptr, "main", "vs_5_0", 0, 0, &vsBlob, &err))) return false;
    if(FAILED(D3DCompile(kPs, strlen(kPs), nullptr, nullptr, nullptr, "main", "ps_5_0", 0, 0, &psBlob, &err))) return false;
    if(FAILED(g_device->CreateVertexShader(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), nullptr, &g_vs))) return false;
    if(FAILED(g_device->CreatePixelShader(psBlob->GetBufferPointer(), psBlob->GetBufferSize(), nullptr, &g_ps))) return false;

    D3D11_INPUT_ELEMENT_DESC il[] = {
        { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0,  0, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "COLOR",    0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 16, D3D11_INPUT_PER_VERTEX_DATA, 0 },
    };
    if(FAILED(g_device->CreateInputLayout(il, 2, vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), &g_layout))) return false;

    D3D11_BUFFER_DESC cbd{};
    cbd.ByteWidth      = (UINT)sizeof(XMFLOAT4X4);
    cbd.Usage          = D3D11_USAGE_DYNAMIC;
    cbd.BindFlags      = D3D11_BIND_CONSTANT_BUFFER;
    cbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if(FAILED(g_device->CreateBuffer(&cbd, nullptr, &g_cb))) return false;

    D3D11_RASTERIZER_DESC rsd{};
    rsd.FillMode = D3D11_FILL_SOLID;
    rsd.CullMode = D3D11_CULL_NONE;
    if(FAILED(g_device->CreateRasterizerState(&rsd, &g_rs))) return false;

    D3D11_DEPTH_STENCIL_DESC dsd{};
    dsd.DepthEnable    = TRUE;
    dsd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    dsd.DepthFunc      = D3D11_COMPARISON_LESS_EQUAL;
    if(FAILED(g_device->CreateDepthStencilState(&dsd, &g_dsDepth))) return false;
    dsd.DepthEnable    = FALSE;
    dsd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    if(FAILED(g_device->CreateDepthStencilState(&dsd, &g_dsNone))) return false;

    D3D11_BLEND_DESC bld{};
    bld.RenderTarget[0].RenderTargetWriteMask = 0xF;    // R|G|B|A (UINT8 field; enum names absent in this SDK d3d11.h)
    if(FAILED(g_device->CreateBlendState(&bld, &g_bs))) return false;

    g_ready = true;
    return true;
}

}    // namespace

void Line(const DxLib::VECTOR& a, const DxLib::VECTOR& b, u32 color, bool depthTest)
{
    if(!g_native) {
        DxLib::DrawLine3D(a, b, color);
        return;
    }
    pushLine(depthTest ? g_depthBuf : g_freeBuf, a, b, color);
}

void WireSphere(const DxLib::VECTOR& center, float radius, int subdivision, u32 edgeColor, u32 insideColor, bool wire, bool depthTest)
{
    if(!g_native) {
        DxLib::DrawSphere3D(center, radius, subdivision, edgeColor, insideColor, wire);
        return;
    }
    std::vector<Vert>& buf = depthTest ? g_depthBuf : g_freeBuf;
    int n = subdivision < 4 ? 4 : (subdivision > 24 ? 24 : subdivision);
    // 3 horizontal rings (equator + two half-height rings) + 2 vertical
    // great circles. Approximation of the DxLib wire sphere.
    pushRingY(buf, center, radius, 0.0f, n, edgeColor);
    float rr = radius * 0.8660254f;    // cos(30deg)
    pushRingY(buf, center, rr,  radius * 0.5f, n, edgeColor);
    pushRingY(buf, center, rr, -radius * 0.5f, n, edgeColor);
    pushRing(buf, center, XMFLOAT3(1, 0, 0), XMFLOAT3(0, 1, 0), radius, n, edgeColor);
    pushRing(buf, center, XMFLOAT3(0, 1, 0), XMFLOAT3(0, 0, 1), radius, n, edgeColor);
}

void WireCapsule(const DxLib::VECTOR& start, const DxLib::VECTOR& end, float radius, int subdivision, u32 edgeColor, u32 insideColor, bool wire, bool depthTest)
{
    if(!g_native) {
        DxLib::DrawCapsule3D(start, end, radius, subdivision, edgeColor, insideColor, wire);
        return;
    }
    std::vector<Vert>& buf = depthTest ? g_depthBuf : g_freeBuf;
    int n = subdivision < 4 ? 4 : (subdivision > 24 ? 24 : subdivision);

    float dx = end.x - start.x, dy = end.y - start.y, dz = end.z - start.z;
    float len = sqrtf(dx * dx + dy * dy + dz * dz);
    if(len < 1e-5f) {
        WireSphere(start, radius, subdivision, edgeColor, insideColor, wire, depthTest);
        return;
    }
    dx /= len; dy /= len; dz /= len;
    // Perpendicular basis: pick the axis least aligned with the capsule axis.
    float ax = 0, ay = 0, az = 0;
    if(fabsf(dy) > 0.9f) { ax = 1; }    else { az = 1; }
    // u = normalize(cross(axis, aux))
    float ux = dy * az - dz * ay;
    float uy = dz * ax - dx * az;
    float uz = dx * ay - dy * ax;
    float ul = sqrtf(ux * ux + uy * uy + uz * uz);
    ux /= ul; uy /= ul; uz /= ul;
    // v = cross(axis, u)
    float vx = dy * uz - dz * uy;
    float vy = dz * ux - dx * uz;
    float vz = dx * uy - dy * ux;

    pushRing(buf, start, XMFLOAT3(ux, uy, uz), XMFLOAT3(vx, vy, vz), radius, n, edgeColor);
    pushRing(buf, end,   XMFLOAT3(ux, uy, uz), XMFLOAT3(vx, vy, vz), radius, n, edgeColor);
    // 4 side lines at the cardinal angles.
    for(int i = 0; i < 4; ++i) {
        float t = (float)i * 0.25f * 2.0f * 3.14159265f;
        float sx = cosf(t) * ux + sinf(t) * vx;
        float sy = cosf(t) * uy + sinf(t) * vy;
        float sz = cosf(t) * uz + sinf(t) * vz;
        pushLine(buf, DxLib::VECTOR{ start.x + radius * sx, start.y + radius * sy, start.z + radius * sz },
                 DxLib::VECTOR{ end.x + radius * sx, end.y + radius * sy, end.z + radius * sz }, edgeColor);
    }
}

void SetViewProj(const matrix& view, const matrix& proj)
{
    XMMATRIX vp = XMMatrixMultiply(loadXM(view), loadXM(proj));
    XMStoreFloat4x4(&g_vp, XMMatrixTranspose(vp));    // cbuffer convention
    g_hasView = true;
}

void Flush()
{
    if(!g_native) return;
    if(g_depthBuf.empty() && g_freeBuf.empty()) return;

    if(!g_ready) {
        if(!Init()) {
            g_native = false;    // permanent fail-safe to the old path
            return;
        }
    }
    if(!g_hasView) return;    // no camera pushed this frame

    DxLib::RenderVertex();    // E0 rule: flush the DxLib queue before native draws

    //----------------------------------------------------------
    // Save/restore the depth-stencil state around the native pass
    // (E0 state discipline). The "present-time depth-state leak" theory
    // behind the earlier note in this block was disproven by flip-time
    // state probes on 2026-12-09 (flip-time OM state is identical between
    // working and black configs); the restore is kept regardless.
    //----------------------------------------------------------
    ID3D11DepthStencilState* savedDs = nullptr;
    UINT                     savedRef = 0;
    g_ctx->OMGetDepthStencilState(&savedDs, &savedRef);

    D3D11_MAPPED_SUBRESOURCE ms;
    if(SUCCEEDED(g_ctx->Map(g_cb.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &ms))) {
        *reinterpret_cast<XMFLOAT4X4*>(ms.pData) = g_vp;
        g_ctx->Unmap(g_cb.Get(), 0);
    }

    g_ctx->OMSetBlendState(g_bs.Get(), nullptr, 0xFFFFFFFF);
    g_ctx->RSSetState(g_rs.Get());
    g_ctx->VSSetShader(g_vs.Get(), nullptr, 0);
    g_ctx->PSSetShader(g_ps.Get(), nullptr, 0);
    g_ctx->VSSetConstantBuffers(0, 1, g_cb.GetAddressOf());
    g_ctx->IASetInputLayout(g_layout.Get());
    g_ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_LINELIST);

    const UINT stride  = sizeof(Vert);
    const UINT offset0 = 0;

    if(!g_freeBuf.empty() && g_freeVb.Ensure(g_device, (UINT)g_freeBuf.size())) {
        if(SUCCEEDED(g_ctx->Map(g_freeVb.buf.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &ms))) {
            memcpy(ms.pData, g_freeBuf.data(), g_freeBuf.size() * sizeof(Vert));
            g_ctx->Unmap(g_freeVb.buf.Get(), 0);
        }
        ID3D11Buffer* pb = g_freeVb.buf.Get();
        g_ctx->IASetVertexBuffers(0, 1, &pb, &stride, &offset0);
        g_ctx->OMSetDepthStencilState(g_dsNone.Get(), 0);
        g_ctx->Draw((UINT)g_freeBuf.size(), 0);
    }
    if(!g_depthBuf.empty() && g_depthVb.Ensure(g_device, (UINT)g_depthBuf.size())) {
        if(SUCCEEDED(g_ctx->Map(g_depthVb.buf.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &ms))) {
            memcpy(ms.pData, g_depthBuf.data(), g_depthBuf.size() * sizeof(Vert));
            g_ctx->Unmap(g_depthVb.buf.Get(), 0);
        }
        ID3D11Buffer* pb = g_depthVb.buf.Get();
        g_ctx->IASetVertexBuffers(0, 1, &pb, &stride, &offset0);
        g_ctx->OMSetDepthStencilState(g_dsDepth.Get(), 0);
        g_ctx->Draw((UINT)g_depthBuf.size(), 0);
    }

    DxLib::RefreshDxLibDirect3DSetting();    // E0 rule: restore DxLib state after
    g_ctx->OMSetDepthStencilState(savedDs, savedRef);
    if(savedDs) savedDs->Release();

    g_depthBuf.clear();
    g_freeBuf.clear();
}

}    // namespace DebugDraw3D
