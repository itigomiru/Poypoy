//---------------------------------------------------------------------------
//! @file   SkinnedRenderer.cpp
//! @brief  GPU-skinning draw layer (see SkinnedRenderer.h). ASCII comments only.
//!         Vertex chain (fixed order): raw * bonePalette * fit * model * viewProj
//!         with per-vertex top-4 influence blending.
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
    XMFLOAT4 recolor;     // color that replaces the blue parts, w = strength (unused by Lambert PS)
};

//! Bind-pose vertex, uploaded once. The vertex shader does the skinning.
struct GpuVertex { XMFLOAT3 pos; XMFLOAT3 nrm; XMFLOAT2 uv; XMFLOAT3 tan; XMFLOAT3 bit;
                   unsigned char bone[4]; float weight[4]; };

//! Per-draw vertex constants. Only the used part of the palette is written.
struct CBSkin {
    XMFLOAT4X4 viewProj;
    XMFLOAT4X4 toWorld;    // fit * model
    XMFLOAT4   params;     // x = bone hue debug, y = bone count
    XMFLOAT4X4 bones[SkinnedMesh::MAX_BONES];
};
static_assert(SkinnedMesh::MAX_BONES == 72, "update the bones[] size in kVsCode");

//! One vertex shader for color, PBR and depth. Its outputs start with the
//! Lambert PS inputs, so every pixel shader here can consume it.
const char* kVsCode =
    "cbuffer SKIN : register(b0) { float4x4 viewProj; float4x4 toWorld; float4 params; float4x4 bones[72]; };\n"
    "struct VI { float3 pos:POSITION; float3 nrm:NORMAL; float2 uv:TEXCOORD0; float3 tan:TEXCOORD1; float3 bit:TEXCOORD2; uint4 bi:BLENDINDICES; float4 bw:BLENDWEIGHT; };\n"
    "struct VO { float4 pos:SV_Position; float3 nrm:TEXCOORD0; float4 col:COLOR; float2 uv:TEXCOORD1; float3 wpos:TEXCOORD2; float3 tan:TEXCOORD3; float3 bit:TEXCOORD4; };\n"
    "VO main(VI i){ VO o;\n"
    "  float4x4 M = mul(bones[i.bi.x]*i.bw.x + bones[i.bi.y]*i.bw.y + bones[i.bi.z]*i.bw.z + bones[i.bi.w]*i.bw.w, toWorld);\n"
    "  float4 wp = float4(mul(float4(i.pos,1.0), M).xyz, 1.0);\n"
    "  o.wpos = wp.xyz; o.pos = mul(wp, viewProj);\n"
    "  o.nrm = normalize(mul(i.nrm, (float3x3)M)); o.tan = normalize(mul(i.tan, (float3x3)M)); o.bit = normalize(mul(i.bit, (float3x3)M));\n"
    "  o.uv = i.uv; o.col = float4(1.0,1.0,1.0,1.0);\n"
    "  if(params.x > 0.5) { float h = i.bi.x / max(params.y,1.0) * 6.2831853; o.col.rgb = 0.45 + 0.45*cos(h + float3(0.0,2.0943951,4.1887902)); }\n"
    "  return o; }\n";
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

//! BRDF comes from PbrShading::FragLib() (shared with GameRender static PBR).
//! Normal-map decode mirrors kPsPbrTbnCode exactly (green = +V up). Emissive texture is
//! added after shading, matching the skinned Lambert look.
const std::string kPsPbrCode =
    std::string(
    "cbuffer CB : register(b0) { float4 lightDir; float4 baseColor; float4 texFlags; float4 eyePos; float4 material; float4 recolor; };\n"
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
    "  float blue = saturate((tint.b - max(tint.r, tint.g)) / max(tint.b, 0.001) * 3.0) * recolor.w;    // 0 on skin, gold and leather\n"
    "  tint.rgb = lerp(tint.rgb, recolor.rgb * tint.b, blue);\n"
    "  float3 baseCol = tint.rgb * col.rgb;\n"
    "  float rough = material.x; float metal = material.y;\n"
    "  if(fmod(texFlags.z, 2.0) > 0.5) rough = tRough.Sample(ss, uv).r;    // 1 = rough, 2 = metal, 3 = both\n"
    "  if(texFlags.z > 1.5) metal = tMetal.Sample(ss, uv).r;\n"
    "  rough = clamp(rough, 0.05, 1.0); metal = clamp(metal, 0.0, 1.0);\n"
    "  float3 V = normalize(eyePos.xyz - wpos);\n"
    "  float3 L = normalize(lightDir.xyz);\n"
    "  float shadow = 1.0;\n"
    "  if(shadowOn > 0.5) {\n"
    "    float4 lp = mul(float4(wpos + normalize(nrm)*shadowPad,1.0), lightVP);\n"
    "    float2 uvs = lp.xy / lp.w; uvs = float2(uvs.x*0.5+0.5, 0.5 - uvs.y*0.5);\n"
    "    shadow = ShadowVis(tShadow, scmp, uvs, lp.z/lp.w, shadowBias, shadowTexel);\n"
    "  }\n"
    + PbrShading::IblTail() +
    "  float3 c = PbrShadeDirectS(N, V, L, baseCol, rough, metal, ambEff, material.w, shadow) + ibl + baseCol * FxLight(wpos, N);\n"
    "  if(texFlags.y > 0.5) c += tEmissive.Sample(ss, uv).rgb;\n"
    "  return float4(c, tint.a);    // linear HDR (caller blit tonemaps); night28 tint.a=opacity*texA\n"
    "}\n";

//! Depth-only PS (shadow cast pass).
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
        {"POSITION",     0, DXGI_FORMAT_R32G32B32_FLOAT,    0, offsetof(GpuVertex, pos),    D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"NORMAL",       0, DXGI_FORMAT_R32G32B32_FLOAT,    0, offsetof(GpuVertex, nrm),    D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD",     0, DXGI_FORMAT_R32G32_FLOAT,       0, offsetof(GpuVertex, uv),     D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD",     1, DXGI_FORMAT_R32G32B32_FLOAT,    0, offsetof(GpuVertex, tan),    D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD",     2, DXGI_FORMAT_R32G32B32_FLOAT,    0, offsetof(GpuVertex, bit),    D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"BLENDINDICES", 0, DXGI_FORMAT_R8G8B8A8_UINT,      0, offsetof(GpuVertex, bone),   D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"BLENDWEIGHT",  0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(GpuVertex, weight), D3D11_INPUT_PER_VERTEX_DATA, 0},
    };
    if (FAILED(device->CreateInputLayout(il, 7, vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), &layout_))) return false;

    D3D11_BUFFER_DESC cbd{}; cbd.ByteWidth = (UINT)sizeof(CBData);
    cbd.Usage = D3D11_USAGE_DYNAMIC; cbd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    cbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if (FAILED(device->CreateBuffer(&cbd, nullptr, &cbuffer_))) return false;
    cbd.ByteWidth = (UINT)sizeof(CBSkin);
    if (FAILED(device->CreateBuffer(&cbd, nullptr, &cbSkin_))) return false;

    D3D11_RASTERIZER_DESC rsd{}; rsd.FillMode = D3D11_FILL_SOLID; rsd.CullMode = D3D11_CULL_NONE; rsd.DepthClipEnable = TRUE;
    if (FAILED(device->CreateRasterizerState(&rsd, &rs_))) return false;

    D3D11_DEPTH_STENCIL_DESC dsd{};
    dsd.DepthEnable = TRUE; dsd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL; dsd.DepthFunc = D3D11_COMPARISON_LESS;
    if (FAILED(device->CreateDepthStencilState(&dsd, &ds_))) return false;
    // night28 transparent pass: depth TEST stays on, write goes off.
    D3D11_DEPTH_STENCIL_DESC dsnw{};
    dsnw.DepthEnable = TRUE; dsnw.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO; dsnw.DepthFunc = D3D11_COMPARISON_LESS;
    if (FAILED(device->CreateDepthStencilState(&dsnw, &dsNoWrite_))) return false;

    D3D11_SAMPLER_DESC smpd{};    // anisotropic/wrap, full mip chains
    smpd.Filter    = D3D11_FILTER_ANISOTROPIC;
    smpd.MaxAnisotropy = 8;
    smpd.AddressU  = D3D11_TEXTURE_ADDRESS_WRAP;
    smpd.AddressV  = D3D11_TEXTURE_ADDRESS_WRAP;
    smpd.AddressW  = D3D11_TEXTURE_ADDRESS_WRAP;
    smpd.MaxLOD    = D3D11_FLOAT32_MAX;
    if (FAILED(device->CreateSamplerState(&smpd, &sampler_))) return false;

    // Best effort: without the PBR shader PbrAvailable() is false and callers use
    // the Lambert Draw(); without the depth shader only shadow casting is lost.
    ComPtr<ID3DBlob> blob;
    if (SUCCEEDED(D3DCompile(kPsPbrCode.c_str(), kPsPbrCode.size(), nullptr, nullptr, nullptr,
                             "main", "ps_5_0", 0, 0, &blob, err.ReleaseAndGetAddressOf())))
        device->CreatePixelShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, &psPbr_);
    if (SUCCEEDED(D3DCompile(kPsDepthCode, strlen(kPsDepthCode), nullptr, nullptr, nullptr,
                             "main", "ps_5_0", 0, 0, blob.ReleaseAndGetAddressOf(), err.ReleaseAndGetAddressOf())))
        device->CreatePixelShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, &psDepth_);

    ready_ = true;
    assets_.resize(1);   // slot 0 reserved as invalid handle
    return true;
}

void SkinnedRenderer::Shutdown()
{
    assets_.clear();
    ds_ = nullptr; dsNoWrite_ = nullptr; rs_ = nullptr; cbuffer_ = nullptr; sampler_ = nullptr;
    layout_ = nullptr; ps_ = nullptr; vs_ = nullptr;
    psPbr_ = nullptr; psDepth_ = nullptr; cbSkin_ = nullptr;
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
    const std::vector<uint32_t>& inds = mesh->Indices();
    D3D11_SUBRESOURCE_DATA ibInit{ inds.data(), 0, 0 };
    D3D11_BUFFER_DESC ibd{}; ibd.ByteWidth = (UINT)(inds.size() * sizeof(uint32_t));
    ibd.Usage = D3D11_USAGE_DEFAULT; ibd.BindFlags = D3D11_BIND_INDEX_BUFFER;
    if (FAILED(device_->CreateBuffer(&ibd, &ibInit, &a.ib))) return 0;

    // Bind-pose tangent frame from the triangle UVs. The bitangent points along
    // +V UP (green of an OpenGL normal map); its sign is kept per vertex so
    // mirrored UVs light correctly.
    std::vector<XMFLOAT3> tan, bit;
    {
        const std::vector<SkinnedMesh::Vertex>& vs = mesh->Vertices();
        std::vector<XMFLOAT3> tacc(nv, XMFLOAT3(0.0f, 0.0f, 0.0f)), bacc(tacc);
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
            // minus: v runs downward in memory, the bitangent runs up
            const XMFLOAT3 bb(-f * (w1x * e2x - w2x * e1x), -f * (w1x * e2y - w2x * e1y), -f * (w1x * e2z - w2x * e1z));
            for (uint32_t ix : { i0, i1, i2 }) { bacc[ix].x += bb.x; bacc[ix].y += bb.y; bacc[ix].z += bb.z; }
            tacc[i0].x += tt.x; tacc[i0].y += tt.y; tacc[i0].z += tt.z;
            tacc[i1].x += tt.x; tacc[i1].y += tt.y; tacc[i1].z += tt.z;
            tacc[i2].x += tt.x; tacc[i2].y += tt.y; tacc[i2].z += tt.z;
        }
        tan.resize(nv);
        bit.resize(nv);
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
            XMVECTOR bv = XMVector3Normalize(XMVector3Cross(n, XMLoadFloat3(&t)));
            if (XMVectorGetX(XMVector3Dot(bv, XMLoadFloat3(&bacc[k]))) < 0.0f) bv = XMVectorNegate(bv);
            XMStoreFloat3(&b, bv);
            tan[k] = t;
            bit[k] = b;
        }
    }

    std::vector<GpuVertex> gv(nv);
    for (unsigned k = 0; k < nv; ++k) {
        const SkinnedMesh::Vertex& sv = mesh->Vertices()[k];
        gv[k].pos = XMFLOAT3(sv.px, sv.py, sv.pz);
        gv[k].nrm = XMFLOAT3(sv.nx, sv.ny, sv.nz);
        gv[k].uv  = XMFLOAT2(sv.u, sv.v);
        gv[k].tan = tan[k];
        gv[k].bit = bit[k];
        memcpy(gv[k].bone, sv.boneIdx, sizeof(gv[k].bone));
        memcpy(gv[k].weight, sv.boneWeight, sizeof(gv[k].weight));
    }
    D3D11_SUBRESOURCE_DATA vbInit{ gv.data(), 0, 0 };
    D3D11_BUFFER_DESC vbd{};
    vbd.ByteWidth = (UINT)(nv * sizeof(GpuVertex));
    vbd.Usage = D3D11_USAGE_IMMUTABLE; vbd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    if (FAILED(device_->CreateBuffer(&vbd, &vbInit, &a.vb))) return 0;

    assets_.push_back(a);
    return (unsigned)assets_.size() - 1u;
}

//! Upload the pose and bind everything the vertex stage needs.
bool SkinnedRenderer::BindGeometry(const Asset& a, const std::vector<XMFLOAT4X4>& palette,
                                   const XMMATRIX& model, const XMMATRIX& viewProj)
{
    const size_t bones = a.mesh->BoneCount();
    if (bones > (size_t)SkinnedMesh::MAX_BONES) return false;
    D3D11_MAPPED_SUBRESOURCE mp{};
    if (FAILED(context_->Map(cbSkin_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mp))) return false;
    CBSkin* cb = (CBSkin*)mp.pData;
    XMStoreFloat4x4(&cb->viewProj, XMMatrixTranspose(viewProj));
    XMStoreFloat4x4(&cb->toWorld, XMMatrixTranspose(a.mesh->Fit() * model));
    cb->params = XMFLOAT4(debugColorByBone_ ? 1.0f : 0.0f, (float)bones, 0.0f, 0.0f);
    const bool palOk = palette.size() >= bones;
    for (size_t i = 0; i < (std::max)(bones, (size_t)1); ++i)
        XMStoreFloat4x4(&cb->bones[i], (palOk && i < bones) ? XMMatrixTranspose(XMLoadFloat4x4(&palette[i])) : XMMatrixIdentity());
    context_->Unmap(cbSkin_.Get(), 0);

    context_->RSSetState(rs_.Get());
    context_->IASetInputLayout(layout_.Get());
    context_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    const UINT stride = (UINT)sizeof(GpuVertex), offset = 0;
    context_->IASetVertexBuffers(0, 1, a.vb.GetAddressOf(), &stride, &offset);
    context_->IASetIndexBuffer(a.ib.Get(), DXGI_FORMAT_R32_UINT, 0);
    context_->VSSetShader(vs_.Get(), nullptr, 0);
    context_->VSSetConstantBuffers(0, 1, cbSkin_.GetAddressOf());
    return true;
}

void SkinnedRenderer::Draw(unsigned handle, const std::vector<XMFLOAT4X4>& palette,
                           const XMMATRIX& model, const XMFLOAT4& baseColor,
                           const XMMATRIX& view, const XMMATRIX& proj,
                           ID3D11ShaderResourceView* baseSrv, ID3D11ShaderResourceView* emissiveSrv,
                           bool depthWrite)
{
    if (!ready_ || handle == 0 || handle >= assets_.size()) return;
    Asset& a = assets_[handle];

    // constant buffer: fixed light + per-draw base color + E4-C texture flags
    CBData cb{};
    XMStoreFloat4(&cb.lightDir, PbrShading::LightToDir());
    cb.baseColor = baseColor;
    cb.texFlags  = XMFLOAT4(baseSrv ? 1.0f : 0.0f, emissiveSrv ? 1.0f : 0.0f, 0.0f, 0.0f);
    D3D11_MAPPED_SUBRESOURCE mp{};
    if (SUCCEEDED(context_->Map(cbuffer_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mp))) {
        memcpy(mp.pData, &cb, sizeof(CBData));
        context_->Unmap(cbuffer_.Get(), 0);
    }

    if (!BindGeometry(a, palette, model, view * proj)) return;
    context_->OMSetDepthStencilState((depthWrite ? ds_ : dsNoWrite_).Get(), 0);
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

    CBData cb{};
    XMStoreFloat4(&cb.lightDir, PbrShading::LightToDir());
    cb.baseColor = baseColor;
    cb.texFlags  = XMFLOAT4(baseSrv ? 1.0f : 0.0f, emissiveSrv ? 1.0f : 0.0f,
                            (roughSrv ? 1.0f : 0.0f) + (metalSrv ? 2.0f : 0.0f),
                            (normalSrv != nullptr) ? 1.0f : 0.0f);
    XMStoreFloat4(&cb.eyePos, XMVectorSet(eyePos.x, eyePos.y, eyePos.z, 0.0f));
    cb.material = XMFLOAT4(rough, metal, ambient, lightIntensity);
    cb.recolor  = recolor_;
    D3D11_MAPPED_SUBRESOURCE mp{};
    if (SUCCEEDED(context_->Map(cbuffer_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mp))) {
        memcpy(mp.pData, &cb, sizeof(CBData));
        context_->Unmap(cbuffer_.Get(), 0);
    }

    if (!BindGeometry(a, palette, model, view * proj)) return;
    context_->OMSetDepthStencilState((depthWrite ? ds_ : dsNoWrite_).Get(), 0);
    context_->PSSetShader(psPbr_.Get(), nullptr, 0);
    context_->PSSetConstantBuffers(0, 1, cbuffer_.GetAddressOf());
    // E4 night30: t5 = shadow map (flag-gated, never sampled when flag off).
    ID3D11ShaderResourceView* srvs[6] = { baseSrv, emissiveSrv, roughSrv, metalSrv,
                                          normalSrv, shadowSrv };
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

// Depth-only draw with the same pose as the color pass, so the cast shadow
// follows the animation.
void SkinnedRenderer::DrawDepth(unsigned handle, const std::vector<XMFLOAT4X4>& palette,
                                const XMMATRIX& model, const XMMATRIX& lightViewProj)
{
    if (!ready_ || psDepth_ == nullptr || handle == 0 || handle >= assets_.size()) return;
    const Asset& a = assets_[handle];
    if (!BindGeometry(a, palette, model, lightViewProj)) return;
    context_->PSSetShader(psDepth_.Get(), nullptr, 0);
    context_->DrawIndexed(a.indexCount, 0, 0);
}
