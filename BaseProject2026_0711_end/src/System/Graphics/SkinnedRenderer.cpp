//---------------------------------------------------------------------------
//! @file   SkinnedRenderer.cpp
//! @brief  CPU-skinning draw layer (see SkinnedRenderer.h). ASCII comments only.
//!         Vertex chain (fixed order): raw * bonePalette * fit * model * viewProj
//!         with per-vertex top-4 influence blending, matching the validated
//!         --dx11-skin-probe exactly for model=identity.
//---------------------------------------------------------------------------
#include "System/Graphics/SkinnedRenderer.h"
#include "System/Graphics/SkinnedMesh.h"
#include "System/Graphics/PbrShading.h"
#include "System/Graphics/EnvironmentIBL.h"

#include <d3dcompiler.h>
#include <cstring>
#include <cmath>
#include <algorithm>

using namespace DirectX;
using Microsoft::WRL::ComPtr;

namespace {

struct CBData {
    XMFLOAT4 lightDir;
    XMFLOAT4 baseColor;
    XMFLOAT4 texFlags;    // E4-C: x/y = base/emissive texture presence
                          // Phase3 PBR: z = rough/metal maps, w = normal map
    XMFLOAT4 eyePos;      // Phase3 PBR: camera position (unused by Lambert PS)
    XMFLOAT4 material;    // Phase3 PBR: (rough, metal, ambient, lightI) (unused by Lambert PS)
};

//! CPU-skinned vertex: final clip-space position + world-space normal + tint + uv.
//! Phase3 adds world position (PBR eye vector) + tangent/bitangent (normal map).
//! The Lambert input layout ignores the trailing fields (stride only).
struct ClipVertex { XMFLOAT4 clip; XMFLOAT3 nrm; XMFLOAT4 col; XMFLOAT2 uv;
                    XMFLOAT3 wpos; XMFLOAT3 tan; XMFLOAT3 bit; };

//! CPU-skinned: the vertex buffer already carries final clip-space position.
const char* kVsCode =
    "struct VI { float4 clip:POSITION; float3 nrm:NORMAL; float4 col:COLOR; float2 uv:TEXCOORD0; };\n"
    "struct VO { float4 pos:SV_Position; float3 nrm:TEXCOORD0; float4 col:COLOR; float2 uv:TEXCOORD1; };\n"
    "VO main(VI i){ VO o; o.pos = i.clip; o.nrm = normalize(i.nrm); o.col = i.col; o.uv = i.uv; return o; }\n";
//! E4-C: optional textures, flag-gated (null SRVs never sampled). Textures are
//! straight-alpha RGBA8; tint comes from the base map when bound.
const char* kPsCode =
    "cbuffer CB : register(b0) { float4 lightDir; float4 baseColor; float4 texFlags; };\n"
    "Texture2D tBase : register(t0);\n"
    "Texture2D tEmissive : register(t1);\n"
    "SamplerState ss : register(s0);\n"
    "float4 main(float4 pos:SV_Position, float3 nrm:TEXCOORD0, float4 col:COLOR, float2 uv:TEXCOORD1):SV_Target {\n"
    "  float3 L = normalize(lightDir.xyz);\n"
    "  float d = max(dot(normalize(nrm), L), 0.0);\n"
    "  float4 tint = float4(1.0,1.0,1.0,1.0);\n"
    "  if(texFlags.x > 0.5) tint *= tBase.Sample(ss, uv);\n"
    "  float3 c = baseColor.rgb * col.rgb * tint.rgb * (0.35 + 0.65 * d);\n"
    "  if(texFlags.y > 0.5) c += tEmissive.Sample(ss, uv).rgb;\n"
    "  return float4(c, baseColor.a * tint.a);    // night28: opacity feeds SRC_ALPHA (opaque blend ignores)\n"
    "}\n";

//! Phase3 (skinned PBR): clip position + world normal/tangent basis from CPU
//! skinning. wpos is world space (NOT clip) for the eye vector.
const char* kVsPbrCode =
    "struct VI { float4 clip:POSITION; float3 nrm:NORMAL; float4 col:COLOR; float2 uv:TEXCOORD0; float3 wpos:TEXCOORD1; float3 tan:TEXCOORD2; float3 bit:TEXCOORD3; };\n"
    "struct VO { float4 pos:SV_Position; float3 nrm:TEXCOORD0; float4 col:COLOR; float2 uv:TEXCOORD1; float3 wpos:TEXCOORD2; float3 tan:TEXCOORD3; float3 bit:TEXCOORD4; };\n"
    "VO main(VI i){ VO o; o.pos = i.clip; o.nrm = normalize(i.nrm); o.col = i.col; o.uv = i.uv; o.wpos = i.wpos; o.tan = normalize(i.tan); o.bit = normalize(i.bit); return o; }\n";
//! BRDF comes from PbrShading::FragLib() (shared with GameRender static PBR).
//! Normal-map decode mirrors kPsPbrTbnCode exactly (green = +V, right-handed
//! [T B N] basis, which the CPU side enforces per vertex). Emissive texture is
//! added after shading, matching the skinned Lambert look.
const std::string kPsPbrCode =
    std::string(
    "cbuffer CB : register(b0) { float4 lightDir; float4 baseColor; float4 texFlags; float4 eyePos; float4 material; };\n"
    "Texture2D tBase : register(t0);\n"
    "Texture2D tEmissive : register(t1);\n"
    "Texture2D tRough : register(t2);\n"
    "Texture2D tMetal : register(t3);\n"
    "Texture2D tNormal : register(t4);\n"
    "SamplerState ss : register(s0);\n"
    // E4 night30 (dev --native-shadow): SHADOW CB b1 + map t5 + compare s1
    // (same layouts as the static PBR passes). Flag-gated: flag=0 or a null
    // SRV leaves the old math byte-for-byte identical.
    "cbuffer SHADOW : register(b1) { float4x4 lightVP; float shadowBias; float shadowOn; float shadowTexel; float shadowPad; };\n"
    "Texture2D<float> tShadow : register(t5);\n"
    "SamplerComparisonState scmp : register(s1);\n"
    // E4 night30c (dev --native-ibl): IBL CB b2 + cube t6 + sampler s2 (same
    // layout as the static PBR passes). Flag-gated: flag=0 => old math.
    "cbuffer IBL : register(b2) { float iblOn; float iblIntensity; float iblAmbScale; float envMipMax; };\n"
    "TextureCube tEnv : register(t6);\n"
    "SamplerState sEnv : register(s2);\n")
    + PbrShading::FragLib() +
    "float4 main(float4 pos:SV_Position, float3 nrm:TEXCOORD0, float4 col:COLOR, float2 uv:TEXCOORD1, float3 wpos:TEXCOORD2, float3 tan:TEXCOORD3, float3 bit:TEXCOORD4):SV_Target {\n"
    "  float3 N = normalize(nrm);\n"
    "  if(texFlags.w > 0.5) {\n"
    "    float3 Tt = normalize(tan); float3 Bt = normalize(bit);\n"
    "    float3 nt = tNormal.Sample(ss, uv).xyz * 2.0 - 1.0;\n"
    "    N = normalize(Tt*nt.x + Bt*nt.y + N*nt.z);\n"
    "  }\n"
    "  float4 tint = baseColor;\n"
    "  if(texFlags.x > 0.5) tint *= tBase.Sample(ss, uv);\n"
    "  float3 baseCol = tint.rgb * col.rgb;\n"
    "  float rough = material.x; float metal = material.y;\n"
    "  if(texFlags.z > 0.5) { rough = tRough.Sample(ss, uv).r; metal = tMetal.Sample(ss, uv).r; }\n"
    "  rough = clamp(rough, 0.05, 1.0); metal = clamp(metal, 0.0, 1.0);\n"
    "  float3 V = normalize(eyePos.xyz - wpos);\n"
    "  float3 L = normalize(lightDir.xyz);\n"
    "  float shadow = 1.0;\n"
    "  if(shadowOn > 0.5) {\n"
    "    float4 lp = mul(float4(wpos,1.0), lightVP);\n"
    "    float2 uvs = lp.xy / lp.w; uvs = float2(uvs.x*0.5+0.5, 0.5 - uvs.y*0.5);\n"
    // E4 night30b: ortho clip z [-1,1] -> depth texture [0,1] remap (see GameRender).
    "    shadow = ShadowVis(tShadow, scmp, uvs, lp.z/lp.w*0.5f+0.5f, shadowBias, shadowTexel);\n"
    "  }\n"
    + PbrShading::IblTail() +
    "  float3 c = PbrShadeDirectS(N, V, L, baseCol, rough, metal, ambEff, material.w, shadow) + ibl;\n"
    "  if(texFlags.y > 0.5) c += tEmissive.Sample(ss, uv).rgb;\n"
    "  return float4(c, tint.a);    // linear HDR (caller blit tonemaps); night28 tint.a=opacity*texA\n"
    "}\n";

//! E4 night30 depth-only pair (shadow cast pass): position is the CPU-skinned
//! light-space clip coordinate, nothing else is read.
const char* kVsDepthCode =
    "struct VI { float4 clip:POSITION; };\n"
    "struct VO { float4 pos:SV_Position; };\n"
    "VO main(VI i){ VO o; o.pos = i.clip; return o; }\n";
const char* kPsDepthCode =
    "float4 main():SV_Target { return float4(0.0,0.0,0.0,0.0); }\n";

} // namespace

SkinnedRenderer& SkinnedRenderer::Get()
{
    static SkinnedRenderer s_inst;
    return s_inst;
}

bool SkinnedRenderer::Init(ID3D11Device* device, ID3D11DeviceContext* context)
{
    if (ready_) return true;
    if (device == nullptr || context == nullptr) return false;
    device_  = device;
    context_ = context;

    ComPtr<ID3DBlob> vsBlob, psBlob, err;
    if (FAILED(D3DCompile(kVsCode, strlen(kVsCode), nullptr, nullptr, nullptr,
                          "main", "vs_5_0", 0, 0, &vsBlob, &err))) return false;
    if (FAILED(D3DCompile(kPsCode, strlen(kPsCode), nullptr, nullptr, nullptr,
                          "main", "ps_5_0", 0, 0, &psBlob, &err))) return false;
    if (FAILED(device->CreateVertexShader(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), nullptr, &vs_))) return false;
    if (FAILED(device->CreatePixelShader(psBlob->GetBufferPointer(), psBlob->GetBufferSize(), nullptr, &ps_))) return false;

    D3D11_INPUT_ELEMENT_DESC il[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0,                        D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"NORMAL",   0, DXGI_FORMAT_R32G32B32_FLOAT,    0, offsetof(ClipVertex, nrm), D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"COLOR",    0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(ClipVertex, col), D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT,       0, offsetof(ClipVertex, uv),  D3D11_INPUT_PER_VERTEX_DATA, 0},
    };
    if (FAILED(device->CreateInputLayout(il, 4, vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), &layout_))) return false;

    D3D11_BUFFER_DESC cbd{}; cbd.ByteWidth = (UINT)sizeof(CBData);
    cbd.Usage = D3D11_USAGE_DYNAMIC; cbd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    cbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if (FAILED(device->CreateBuffer(&cbd, nullptr, &cbuffer_))) return false;

    D3D11_RASTERIZER_DESC rsd{}; rsd.FillMode = D3D11_FILL_SOLID; rsd.CullMode = D3D11_CULL_NONE;
    if (FAILED(device->CreateRasterizerState(&rsd, &rs_))) return false;

    D3D11_DEPTH_STENCIL_DESC dsd{};
    dsd.DepthEnable = TRUE; dsd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL; dsd.DepthFunc = D3D11_COMPARISON_LESS;
    if (FAILED(device->CreateDepthStencilState(&dsd, &ds_))) return false;
    // night28 transparent pass: depth TEST stays on, write goes off.
    D3D11_DEPTH_STENCIL_DESC dsnw{};
    dsnw.DepthEnable = TRUE; dsnw.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO; dsnw.DepthFunc = D3D11_COMPARISON_LESS;
    if (FAILED(device->CreateDepthStencilState(&dsnw, &dsNoWrite_))) return false;

    D3D11_SAMPLER_DESC smpd{};    // E4-C: linear/wrap, single-mip textures
    smpd.Filter    = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    smpd.AddressU  = D3D11_TEXTURE_ADDRESS_WRAP;
    smpd.AddressV  = D3D11_TEXTURE_ADDRESS_WRAP;
    smpd.AddressW  = D3D11_TEXTURE_ADDRESS_WRAP;
    smpd.MaxLOD    = 0.0f;
    if (FAILED(device->CreateSamplerState(&smpd, &sampler_))) return false;

    // Phase3 (skinned PBR): best-effort shader pair. If compile/layout fails we
    // leave the PBR members null, PbrAvailable() reports false and callers stay
    // on the Lambert Draw() path - the existing render path is never broken.
    {
        ComPtr<ID3DBlob> vsPbrBlob, psPbrBlob, pbrErr;
        bool pbrOk = SUCCEEDED(D3DCompile(kVsPbrCode, strlen(kVsPbrCode), nullptr, nullptr, nullptr,
                                          "main", "vs_5_0", 0, 0, &vsPbrBlob, &pbrErr))
                  && SUCCEEDED(D3DCompile(kPsPbrCode.c_str(), (UINT)kPsPbrCode.size(), nullptr, nullptr, nullptr,
                                          "main", "ps_5_0", 0, 0, &psPbrBlob, &pbrErr));
        if (pbrOk) {
            if (FAILED(device->CreateVertexShader(vsPbrBlob->GetBufferPointer(), vsPbrBlob->GetBufferSize(), nullptr, &vsPbr_))) pbrOk = false;
            if (pbrOk && FAILED(device->CreatePixelShader(psPbrBlob->GetBufferPointer(), psPbrBlob->GetBufferSize(), nullptr, &psPbr_))) pbrOk = false;
            if (pbrOk) {
                D3D11_INPUT_ELEMENT_DESC ilPbr[] = {
                    {"POSITION",  0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(ClipVertex, clip), D3D11_INPUT_PER_VERTEX_DATA, 0},
                    {"NORMAL",    0, DXGI_FORMAT_R32G32B32_FLOAT,    0, offsetof(ClipVertex, nrm),  D3D11_INPUT_PER_VERTEX_DATA, 0},
                    {"COLOR",     0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(ClipVertex, col),  D3D11_INPUT_PER_VERTEX_DATA, 0},
                    {"TEXCOORD",  0, DXGI_FORMAT_R32G32_FLOAT,       0, offsetof(ClipVertex, uv),   D3D11_INPUT_PER_VERTEX_DATA, 0},
                    {"TEXCOORD",  1, DXGI_FORMAT_R32G32B32_FLOAT,    0, offsetof(ClipVertex, wpos), D3D11_INPUT_PER_VERTEX_DATA, 0},
                    {"TEXCOORD",  2, DXGI_FORMAT_R32G32B32_FLOAT,    0, offsetof(ClipVertex, tan),  D3D11_INPUT_PER_VERTEX_DATA, 0},
                    {"TEXCOORD",  3, DXGI_FORMAT_R32G32B32_FLOAT,    0, offsetof(ClipVertex, bit),  D3D11_INPUT_PER_VERTEX_DATA, 0},
                };
                if (FAILED(device->CreateInputLayout(ilPbr, 7, vsPbrBlob->GetBufferPointer(), vsPbrBlob->GetBufferSize(), &layoutPbr_))) pbrOk = false;
            }
        }
        if (!pbrOk) { vsPbr_ = nullptr; psPbr_ = nullptr; layoutPbr_ = nullptr; }
    }

    // E4 night30: depth-only pair for the shadow cast pass (best-effort; a
    // failure only disables skinned shadow casting, DrawDepth no-ops).
    {
        ComPtr<ID3DBlob> vsDBlob, psDBlob, dErr;
        bool depOk = SUCCEEDED(D3DCompile(kVsDepthCode, strlen(kVsDepthCode), nullptr, nullptr, nullptr,
                                          "main", "vs_5_0", 0, 0, &vsDBlob, &dErr))
                  && SUCCEEDED(D3DCompile(kPsDepthCode, strlen(kPsDepthCode), nullptr, nullptr, nullptr,
                                          "main", "ps_5_0", 0, 0, &psDBlob, &dErr));
        if (depOk) {
            if (FAILED(device->CreateVertexShader(vsDBlob->GetBufferPointer(), vsDBlob->GetBufferSize(), nullptr, &vsDepth_))) depOk = false;
            if (depOk && FAILED(device->CreatePixelShader(psDBlob->GetBufferPointer(), psDBlob->GetBufferSize(), nullptr, &psDepth_))) depOk = false;
            if (depOk) {
                D3D11_INPUT_ELEMENT_DESC ilDep[] = {
                    {"POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
                };
                if (FAILED(device->CreateInputLayout(ilDep, 1, vsDBlob->GetBufferPointer(), vsDBlob->GetBufferSize(), &layoutDepth_))) depOk = false;
            }
        }
        if (!depOk) { vsDepth_ = nullptr; psDepth_ = nullptr; layoutDepth_ = nullptr; }
    }

    ready_ = true;
    assets_.resize(1);   // slot 0 reserved as invalid handle
    return true;
}

void SkinnedRenderer::Shutdown()
{
    assets_.clear();
    ds_ = nullptr; dsNoWrite_ = nullptr; rs_ = nullptr; cbuffer_ = nullptr; sampler_ = nullptr;
    layout_ = nullptr; ps_ = nullptr; vs_ = nullptr;
    vsDepth_ = nullptr; psDepth_ = nullptr; layoutDepth_ = nullptr;   // night30 depth pair
    device_ = nullptr; context_ = nullptr;
    ready_ = false;
}

unsigned SkinnedRenderer::LoadMesh(SkinnedMesh* mesh)
{
    if (!ready_ || mesh == nullptr || mesh->VertexCount() == 0 || mesh->IndexCount() == 0) return 0;

    Asset a;
    a.mesh = mesh;
    a.indexCount = mesh->IndexCount();

    const unsigned nv = mesh->VertexCount();
    D3D11_BUFFER_DESC vbd{};
    vbd.ByteWidth = (UINT)(nv * sizeof(ClipVertex));
    vbd.Usage = D3D11_USAGE_DYNAMIC; vbd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    vbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if (FAILED(device_->CreateBuffer(&vbd, nullptr, &a.vb))) return 0;

    const std::vector<uint32_t>& inds = mesh->Indices();
    D3D11_SUBRESOURCE_DATA ibInit{ inds.data(), 0, 0 };
    D3D11_BUFFER_DESC ibd{}; ibd.ByteWidth = (UINT)(inds.size() * sizeof(uint32_t));
    ibd.Usage = D3D11_USAGE_DEFAULT; ibd.BindFlags = D3D11_BIND_INDEX_BUFFER;
    if (FAILED(device_->CreateBuffer(&ibd, &ibInit, &a.ib))) return 0;

    // Phase3: bind-pose tangent per vertex from the triangle UV basis
    // (Gram-Schmidt against the normal), bitangent = normalize(cross(N,T)) so
    // [T B N] is orthonormal right-handed - the same decode contract the
    // static TBN PBR shader assumes (green=+V). UV handedness is carried by
    // the sign of the UV-determinant folded into T. Only used when a normal
    // map is bound; vertices with degenerate UVs get an arbitrary tangent
    // frame, which the shader consumes as a mild (never NaN) perturbation.
    {
        const std::vector<SkinnedMesh::Vertex>& vs = mesh->Vertices();
        std::vector<XMFLOAT3> tacc(nv, XMFLOAT3(0.0f, 0.0f, 0.0f));
        for (size_t ti = 0; ti + 2 < inds.size(); ti += 3) {
            const uint32_t i0 = inds[ti], i1 = inds[ti + 1], i2 = inds[ti + 2];
            if (i0 >= nv || i1 >= nv || i2 >= nv) continue;
            const SkinnedMesh::Vertex& p0 = vs[i0];
            const SkinnedMesh::Vertex& p1 = vs[i1];
            const SkinnedMesh::Vertex& p2 = vs[i2];
            const float e1x = p1.px - p0.px, e1y = p1.py - p0.py, e1z = p1.pz - p0.pz;
            const float e2x = p2.px - p0.px, e2y = p2.py - p0.py, e2z = p2.pz - p0.pz;
            const float w1x = p1.u - p0.u, w1y = p1.v - p0.v;
            const float w2x = p2.u - p0.u, w2y = p2.v - p0.v;
            const float det = w1x * w2y - w2x * w1y;
            if (std::fabs(det) < 1e-8f) continue;
            const float f = 1.0f / det;
            const XMFLOAT3 tt(f * (w2y * e1x - w1y * e2x), f * (w2y * e1y - w1y * e2y), f * (w2y * e1z - w1y * e2z));
            tacc[i0].x += tt.x; tacc[i0].y += tt.y; tacc[i0].z += tt.z;
            tacc[i1].x += tt.x; tacc[i1].y += tt.y; tacc[i1].z += tt.z;
            tacc[i2].x += tt.x; tacc[i2].y += tt.y; tacc[i2].z += tt.z;
        }
        a.tan.resize(nv);
        a.bit.resize(nv);
        for (unsigned k = 0; k < nv; ++k) {
            const SkinnedMesh::Vertex& sv = vs[k];
            XMVECTOR n = XMVector3Normalize(XMVectorSet(sv.nx, sv.ny, sv.nz, 0.0f));
            XMFLOAT3 tn;
            XMStoreFloat3(&tn, n);
            XMFLOAT3 t = tacc[k];
            float tl = std::sqrtf(t.x * t.x + t.y * t.y + t.z * t.z);
            if (tl < 1e-6f) {           // no UV basis: arbitrary orthonormal fallback
                XMVECTOR ax = (std::fabs(tn.y) > 0.9f) ? XMVectorSet(1.0f, 0.0f, 0.0f, 0.0f)
                                                       : XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f);
                XMStoreFloat3(&t, XMVector3Normalize(XMVector3Cross(n, ax)));
            }
            else {
                // t - n(n.t), then normalize (projection onto the tangent plane)
                const float d = t.x * tn.x + t.y * tn.y + t.z * tn.z;
                t.x -= tn.x * d; t.y -= tn.y * d; t.z -= tn.z * d;
                tl = std::sqrtf(t.x * t.x + t.y * t.y + t.z * t.z);
                if (tl < 1e-6f) {       // tangent parallel to normal: fallback frame
                    XMVECTOR ax = (std::fabs(tn.y) > 0.9f) ? XMVectorSet(1.0f, 0.0f, 0.0f, 0.0f)
                                                           : XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f);
                    XMStoreFloat3(&t, XMVector3Normalize(XMVector3Cross(n, ax)));
                }
                else { t.x /= tl; t.y /= tl; t.z /= tl; }
            }
            XMFLOAT3 b;
            XMStoreFloat3(&b, XMVector3Normalize(XMVector3Cross(n, XMVectorSet(t.x, t.y, t.z, 0.0f))));
            a.tan[k] = t;
            a.bit[k] = b;
        }
    }

    assets_.push_back(a);
    return (unsigned)assets_.size() - 1u;
}

void SkinnedRenderer::Draw(unsigned handle, const std::vector<XMFLOAT4X4>& palette,
                           const XMMATRIX& model, const XMFLOAT4& baseColor,
                           const XMMATRIX& view, const XMMATRIX& proj,
                           ID3D11ShaderResourceView* baseSrv, ID3D11ShaderResourceView* emissiveSrv,
                           bool depthWrite)
{
    if (!ready_ || handle == 0 || handle >= assets_.size()) return;
    Asset& a = assets_[handle];
    SkinnedMesh* mesh = a.mesh;
    const unsigned nv = mesh->VertexCount();
    if (nv == 0) return;

    const XMMATRIX fit = mesh->Fit();
    const XMMATRIX viewProj = view * proj;
    const bool palOk = (palette.size() >= (size_t)mesh->BoneCount());

    // constant buffer: fixed light + per-draw base color + E4-C texture flags
    CBData cb{};
    XMStoreFloat4(&cb.lightDir, XMVector3Normalize(XMVectorSet(0.3f, -1.0f, -0.6f, 0.0f)));
    cb.baseColor = baseColor;
    cb.texFlags  = XMFLOAT4(baseSrv ? 1.0f : 0.0f, emissiveSrv ? 1.0f : 0.0f, 0.0f, 0.0f);
    D3D11_MAPPED_SUBRESOURCE mp{};
    if (SUCCEEDED(context_->Map(cbuffer_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mp))) {
        memcpy(mp.pData, &cb, sizeof(CBData));
        context_->Unmap(cbuffer_.Get(), 0);
    }

    // rebuild CPU-skinned clip-space vertices for this pose
    if (SUCCEEDED(context_->Map(a.vb.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mp))) {
        ClipVertex* dst = (ClipVertex*)mp.pData;
        const std::vector<SkinnedMesh::Vertex>& verts = mesh->Vertices();
        const unsigned nb = mesh->BoneCount();
        for (unsigned k = 0; k < nv; ++k) {
            const SkinnedMesh::Vertex& sv = verts[k];
            XMMATRIX M = XMMatrixIdentity();
            if (palOk) {
                M = XMLoadFloat4x4(&palette[sv.boneIdx[0]]) * sv.boneWeight[0]
                  + XMLoadFloat4x4(&palette[sv.boneIdx[1]]) * sv.boneWeight[1]
                  + XMLoadFloat4x4(&palette[sv.boneIdx[2]]) * sv.boneWeight[2]
                  + XMLoadFloat4x4(&palette[sv.boneIdx[3]]) * sv.boneWeight[3];
            }
            // fixed chain: raw -> palette -> fit -> model -> clip
            XMVECTOR p = XMVectorSet(sv.px, sv.py, sv.pz, 1.0f);
            p = XMVector3Transform(p, M);
            p = XMVector3Transform(p, fit);
            p = XMVector3Transform(p, model);
            // CRITICAL: perspective must go through XMVector4Transform (clip.w = z_view)
            XMStoreFloat4(&dst[k].clip, XMVector4Transform(p, viewProj));
            XMVECTOR n = XMVectorSet(sv.nx, sv.ny, sv.nz, 0.0f);
            n = XMVector3Transform(n, fit);
            n = XMVector3Transform(n, model);
            XMStoreFloat3(&dst[k].nrm, XMVector3Normalize(n));
            dst[k].uv = XMFLOAT2(sv.u, sv.v);    // E4-C (0,0 when mesh has no UV)
            XMFLOAT4 cc(1.0f, 1.0f, 1.0f, 1.0f);
            if (debugColorByBone_) {   // top-bone hue coding: shows skinning regions
                float hh = (float)sv.boneIdx[0] / (float)(nb > 0 ? nb : 1) * 6.2831853f;
                cc.x = 0.45f + 0.45f * cosf(hh);
                cc.y = 0.45f + 0.45f * cosf(hh + 2.0943951f);
                cc.z = 0.45f + 0.45f * cosf(hh + 4.1887902f);
            }
            dst[k].col = cc;
        }
        context_->Unmap(a.vb.Get(), 0);
    }

    context_->RSSetState(rs_.Get());
    context_->OMSetDepthStencilState((depthWrite ? ds_ : dsNoWrite_).Get(), 0);
    context_->IASetInputLayout(layout_.Get());
    context_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    UINT stride = (UINT)sizeof(ClipVertex), offset = 0;
    context_->IASetVertexBuffers(0, 1, a.vb.GetAddressOf(), &stride, &offset);
    context_->IASetIndexBuffer(a.ib.Get(), DXGI_FORMAT_R32_UINT, 0);
    context_->VSSetShader(vs_.Get(), nullptr, 0);
    context_->PSSetShader(ps_.Get(), nullptr, 0);
    context_->PSSetConstantBuffers(0, 1, cbuffer_.GetAddressOf());
    // E4-C texture binds (flag-gated sampling; null SRVs never dereferenced).
    ID3D11ShaderResourceView* srvs[2] = { baseSrv, emissiveSrv };
    context_->PSSetShaderResources(0, 2, srvs);
    context_->PSSetSamplers(0, 1, sampler_.GetAddressOf());
    context_->DrawIndexed(a.indexCount, 0, 0);
}

void SkinnedRenderer::DrawPbr(unsigned handle, const std::vector<XMFLOAT4X4>& palette,
                              const XMMATRIX& model, const XMFLOAT4& baseColor,
                              const XMFLOAT3& eyePos,
                              const XMMATRIX& view, const XMMATRIX& proj,
                              ID3D11ShaderResourceView* baseSrv, ID3D11ShaderResourceView* emissiveSrv,
                              ID3D11ShaderResourceView* roughSrv, ID3D11ShaderResourceView* metalSrv,
                              ID3D11ShaderResourceView* normalSrv,
                              float rough, float metal, float ambient, float lightIntensity,
                              bool depthWrite,
                              ID3D11ShaderResourceView* shadowSrv, ID3D11Buffer* shadowCb,
                              ID3D11SamplerState* shadowCmp)
{
    if (!ready_ || psPbr_ == nullptr || handle == 0 || handle >= assets_.size()) return;
    Asset& a = assets_[handle];
    SkinnedMesh* mesh = a.mesh;
    const unsigned nv = mesh->VertexCount();
    if (nv == 0) return;

    const XMMATRIX fit = mesh->Fit();
    const XMMATRIX viewProj = view * proj;
    const bool palOk = (palette.size() >= (size_t)mesh->BoneCount());
    const bool hasTbn = !a.tan.empty() && a.tan.size() == nv;

    // Phase3 light direction matches GameRender::DrawPbr exactly so the
    // static<->skinned PBR comparison is fair (skinned Lambert keeps its
    // historical (0.3,-1,-0.6) light untouched for A/B).
    CBData cb{};
    XMStoreFloat4(&cb.lightDir, XMVector3Normalize(XMVectorSet(0.35f, -1.0f, -0.4f, 0.0f)));
    cb.baseColor = baseColor;
    cb.texFlags  = XMFLOAT4(baseSrv ? 1.0f : 0.0f, emissiveSrv ? 1.0f : 0.0f,
                            (roughSrv != nullptr && metalSrv != nullptr) ? 1.0f : 0.0f,
                            (normalSrv != nullptr && hasTbn) ? 1.0f : 0.0f);
    XMStoreFloat4(&cb.eyePos, XMVectorSet(eyePos.x, eyePos.y, eyePos.z, 0.0f));
    cb.material = XMFLOAT4(rough, metal, ambient, lightIntensity);
    D3D11_MAPPED_SUBRESOURCE mp{};
    if (SUCCEEDED(context_->Map(cbuffer_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mp))) {
        memcpy(mp.pData, &cb, sizeof(CBData));
        context_->Unmap(cbuffer_.Get(), 0);
    }

    // Rebuild CPU-skinned vertices. Unlike the Lambert path (historical
    // approximation: normals never see the palette rotation), PBR normals AND
    // the tangent frame are rotated by the blended bone matrix M - specular
    // shading needs the true skinned orientation. Chain unchanged:
    //   raw * palette(M) * fit * model   (then clip = *viewProj)
    if (SUCCEEDED(context_->Map(a.vb.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mp))) {
        ClipVertex* dst = (ClipVertex*)mp.pData;
        const std::vector<SkinnedMesh::Vertex>& verts = mesh->Vertices();
        for (unsigned k = 0; k < nv; ++k) {
            const SkinnedMesh::Vertex& sv = verts[k];
            XMMATRIX M = XMMatrixIdentity();
            if (palOk) {
                M = XMLoadFloat4x4(&palette[sv.boneIdx[0]]) * sv.boneWeight[0]
                  + XMLoadFloat4x4(&palette[sv.boneIdx[1]]) * sv.boneWeight[1]
                  + XMLoadFloat4x4(&palette[sv.boneIdx[2]]) * sv.boneWeight[2]
                  + XMLoadFloat4x4(&palette[sv.boneIdx[3]]) * sv.boneWeight[3];
            }
            XMVECTOR p = XMVectorSet(sv.px, sv.py, sv.pz, 1.0f);
            p = XMVector3Transform(p, M);
            XMVECTOR wp = XMVector3Transform(p, fit);   // world (before view)
            wp = XMVector3Transform(wp, model);
            // CRITICAL: perspective must go through XMVector4Transform (clip.w = z_view)
            XMStoreFloat4(&dst[k].clip, XMVector4Transform(wp, viewProj));
            XMStoreFloat3(&dst[k].wpos, wp);
            XMVECTOR n = XMVectorSet(sv.nx, sv.ny, sv.nz, 0.0f);
            n = XMVector3Transform(n, M);
            n = XMVector3Transform(n, fit);
            n = XMVector3Transform(n, model);
            XMStoreFloat3(&dst[k].nrm, XMVector3Normalize(n));
            if (hasTbn) {
                XMVECTOR t = XMVectorSet(a.tan[k].x, a.tan[k].y, a.tan[k].z, 0.0f);
                XMVECTOR b = XMVectorSet(a.bit[k].x, a.bit[k].y, a.bit[k].z, 0.0f);
                t = XMVector3Transform(t, M);
                t = XMVector3Transform(t, fit);
                t = XMVector3Transform(t, model);
                b = XMVector3Transform(b, M);
                b = XMVector3Transform(b, fit);
                b = XMVector3Transform(b, model);
                XMStoreFloat3(&dst[k].tan, XMVector3Normalize(t));
                XMStoreFloat3(&dst[k].bit, XMVector3Normalize(b));
            }
            else {
                dst[k].tan = XMFLOAT3(0.0f, 0.0f, 0.0f);
                dst[k].bit = XMFLOAT3(0.0f, 0.0f, 0.0f);
            }
            dst[k].uv = XMFLOAT2(sv.u, sv.v);
            dst[k].col = XMFLOAT4(1.0f, 1.0f, 1.0f, 1.0f);
        }
        context_->Unmap(a.vb.Get(), 0);
    }

    context_->RSSetState(rs_.Get());
    context_->OMSetDepthStencilState((depthWrite ? ds_ : dsNoWrite_).Get(), 0);
    context_->IASetInputLayout(layoutPbr_.Get());
    context_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    UINT stride = (UINT)sizeof(ClipVertex), offset = 0;
    context_->IASetVertexBuffers(0, 1, a.vb.GetAddressOf(), &stride, &offset);
    context_->IASetIndexBuffer(a.ib.Get(), DXGI_FORMAT_R32_UINT, 0);
    context_->VSSetShader(vsPbr_.Get(), nullptr, 0);
    context_->PSSetShader(psPbr_.Get(), nullptr, 0);
    context_->PSSetConstantBuffers(0, 1, cbuffer_.GetAddressOf());
    // E4 night30: t5 = shadow map (flag-gated, never sampled when flag off).
    ID3D11ShaderResourceView* srvs[6] = { baseSrv, emissiveSrv, roughSrv, metalSrv,
                                          hasTbn ? normalSrv : nullptr, shadowSrv };
    context_->PSSetShaderResources(0, 6, srvs);
    context_->PSSetSamplers(0, 1, sampler_.GetAddressOf());
    ID3D11SamplerState* smp1 = shadowCmp;
    context_->PSSetSamplers(1, 1, &smp1);
    ID3D11Buffer* cbShadow = shadowCb;   // SHADOW CB (flag=0 default = old math)
    if (cbShadow != nullptr) context_->PSSetConstantBuffers(1, 1, &cbShadow);
    // E4 night30c (dev --native-ibl): environment IBL (cube t6 + sampler s2 +
    // param CB b2). CB always bound (flag=0 => old math); cube/sampler null when off.
    ID3D11ShaderResourceView* envSrv = EnvironmentIBL::Get().Srv();
    if (envSrv != nullptr) context_->PSSetShaderResources(6, 1, &envSrv);
    ID3D11SamplerState* envSmp = EnvironmentIBL::Get().Sampler();
    if (envSmp != nullptr) context_->PSSetSamplers(2, 1, &envSmp);
    ID3D11Buffer* iblCb = EnvironmentIBL::Get().Cb();
    if (iblCb != nullptr) context_->PSSetConstantBuffers(2, 1, &iblCb);
    context_->DrawIndexed(a.indexCount, 0, 0);
}

// E4 night30: depth-only skinned draw. Same chain and palette as the color
// pass (so the cast follows the animation), only position is computed. The
// VB is rebuilt for this draw; the color pass re-skins it afterwards exactly
// as before.
void SkinnedRenderer::DrawDepth(unsigned handle, const std::vector<XMFLOAT4X4>& palette,
                                const XMMATRIX& model, const XMMATRIX& lightViewProj)
{
    if (!ready_ || vsDepth_ == nullptr || handle == 0 || handle >= assets_.size()) return;
    Asset& a = assets_[handle];
    SkinnedMesh* mesh = a.mesh;
    const unsigned nv = mesh->VertexCount();
    if (nv == 0) return;

    const XMMATRIX fit = mesh->Fit();
    const XMMATRIX lightVP = lightViewProj;
    const bool palOk = (palette.size() >= (size_t)mesh->BoneCount());

    D3D11_MAPPED_SUBRESOURCE mp{};
    if (FAILED(context_->Map(a.vb.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mp))) return;
    ClipVertex* dst = (ClipVertex*)mp.pData;
    const std::vector<SkinnedMesh::Vertex>& verts = mesh->Vertices();
    for (unsigned k = 0; k < nv; ++k) {
        const SkinnedMesh::Vertex& sv = verts[k];
        XMMATRIX M = XMMatrixIdentity();
        if (palOk) {
            M = XMLoadFloat4x4(&palette[sv.boneIdx[0]]) * sv.boneWeight[0]
              + XMLoadFloat4x4(&palette[sv.boneIdx[1]]) * sv.boneWeight[1]
              + XMLoadFloat4x4(&palette[sv.boneIdx[2]]) * sv.boneWeight[2]
              + XMLoadFloat4x4(&palette[sv.boneIdx[3]]) * sv.boneWeight[3];
        }
        XMVECTOR p = XMVectorSet(sv.px, sv.py, sv.pz, 1.0f);
        p = XMVector3Transform(p, M);
        p = XMVector3Transform(p, fit);
        p = XMVector3Transform(p, model);
        // CRITICAL: light-space clip must go through XMVector4Transform (w).
        XMStoreFloat4(&dst[k].clip, XMVector4Transform(p, lightVP));
        // Remaining fields unread by the depth pair; write zeros for safety.
        dst[k].nrm = XMFLOAT3(0.0f, 0.0f, 0.0f);
        dst[k].col = XMFLOAT4(0.0f, 0.0f, 0.0f, 0.0f);
        dst[k].uv = XMFLOAT2(0.0f, 0.0f);
        dst[k].wpos = XMFLOAT3(0.0f, 0.0f, 0.0f);
        dst[k].tan = XMFLOAT3(0.0f, 0.0f, 0.0f);
        dst[k].bit = XMFLOAT3(0.0f, 0.0f, 0.0f);
    }
    context_->Unmap(a.vb.Get(), 0);

    context_->RSSetState(rs_.Get());
    context_->IASetInputLayout(layoutDepth_.Get());
    context_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    UINT stride = (UINT)sizeof(ClipVertex), offset = 0;
    context_->IASetVertexBuffers(0, 1, a.vb.GetAddressOf(), &stride, &offset);
    context_->IASetIndexBuffer(a.ib.Get(), DXGI_FORMAT_R32_UINT, 0);
    context_->VSSetShader(vsDepth_.Get(), nullptr, 0);
    context_->PSSetShader(psDepth_.Get(), nullptr, 0);
    context_->DrawIndexed(a.indexCount, 0, 0);
}
