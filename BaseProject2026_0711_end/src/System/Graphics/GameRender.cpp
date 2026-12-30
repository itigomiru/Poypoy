//---------------------------------------------------------------------------
//! @file   GameRender.cpp
//! @brief  Game mesh draw layer (Stage 4 seam). See GameRender.h for the
//!         matrix convention that is baked in here. ASCII comments only.
//---------------------------------------------------------------------------
#include "System/Graphics/GameRender.h"
#include "System/Graphics/SkinnedRenderer.h"
#include "System/Graphics/AnimationController.h"
#include "System/Graphics/PbrShading.h"
#include "System/Graphics/ShadowRenderer.h"
#include "System/Graphics/EnvironmentIBL.h"

#include <d3dcompiler.h>
#include <unordered_map>
#include <string>
#include <cstring>
#include <cmath>
#include <cstdarg>
#include <cstdio>

#include "System/Graphics/FbxSceneFile.h"
#include <assimp/Importer.hpp>
#include <assimp/scene.h>
#include <assimp/postprocess.h>

namespace GR {
using namespace DirectX;

struct CBData {
    XMFLOAT4X4 mvp;
    XMFLOAT4X4 model;
    XMFLOAT4   lightDir;
    XMFLOAT4   baseColor;
};

// E4-B-B material variant: emissive added, baseColor.a drives output alpha.
// E4-C: texFlags = (hasBaseTexture, hasEmissiveTexture, 0, 0). Sampling is
// flag-gated so null SRVs are never dereferenced; without textures the PS
// reduces to the original E4-B-B flat-material math.
struct CBDataMat {
    XMFLOAT4X4 mvp;
    XMFLOAT4X4 model;
    XMFLOAT4   lightDir;
    XMFLOAT4   emissive;
    XMFLOAT4   baseColor;    // w = alpha
    XMFLOAT4   texFlags;     // x/y = texture presence flags (E4-C)
};

// E4 Phase2 (PBR): Cook-Torrance. material = (rough, metal, ambient, unused);
// texFlags = (base, emissive, roughness, metalness) presence flags. 128 bytes.
struct CBDataPbr {
    XMFLOAT4X4 mvp;
    XMFLOAT4X4 model;
    XMFLOAT4   lightDir;
    XMFLOAT4   eyePos;
    XMFLOAT4   emissive;
    XMFLOAT4   baseColor;    // w = alpha
    XMFLOAT4   material;     // x=rough y=metal z=ambient
    XMFLOAT4   texFlags;
};

// E4 night29 (Crystal glass): b1 glass parameter block. invVP converts
// SV_Position pixels to screen uv; the tints stay in this layer (see .h).
struct CBGlass {
    XMFLOAT2   invVP;
    float      refrScale;
    float      refrMix;
    XMFLOAT4   refrTint;
    XMFLOAT4   fresTint;
    float      fresnel;
    float      emisScale;
    XMFLOAT2   pad;
};

// E4 night30 (dev flag --native-shadow): SHADOW cbuffer header + the PCF tail
// injected into the three PBR PS bodies (flat / TBN / glass). Shadow-free PS
// math is unchanged: the flag comes from the CB and gates everything.
// Static/skinned variants bind it at b1, the glass PS at b2 (GLASS owns b1).
// Sampler: t5 + s1 for the two plain PBR PS; the glass PS uses t6 + s2
// (its t5/s1 are the night29 background copy).
static const char* kShadowHdr =
    "cbuffer SHADOW : register(b1) { float4x4 lightVP; float shadowBias; float shadowOn; float shadowTexel; float shadowPad; };\n"
    "Texture2D<float> tShadow : register(t5);\n"
    "SamplerComparisonState scmp : register(s1);\n";
static const char* kShadowHdrGlass =
    "cbuffer SHADOW : register(b2) { float4x4 lightVP; float shadowBias; float shadowOn; float shadowTexel; float shadowPad; };\n"
    "Texture2D<float> tShadow : register(t6);\n"
    "SamplerComparisonState scmp : register(s2);\n";
static const char* kShadowTail =
    "  float shadow = 1.0;\n"
    "  if(shadowOn > 0.5) {\n"
    "    float4 lp = mul(float4(wpos + N*shadowPad,1.0), lightVP);\n"
    "    float2 uvs = lp.xy / lp.w; uvs = float2(uvs.x*0.5+0.5, 0.5 - uvs.y*0.5);\n"
    // D3D ortho clip z is already [0,1]: it is compared as is.
    "    shadow = ShadowVis(tShadow, scmp, uvs, lp.z/lp.w, shadowBias, shadowTexel);\n"
    "  }\n";
// E4 night30c (dev flag --native-ibl): IBL cbuffer + cube-map + sampler header.
// Static/skinned bind the IBL CB at b2, the cube at t6, the sampler at s2; the
// glass PS binds them at b3/t7/s3 (its b1/b2, s1/s2, t5/t6 are the night29 glass
// + shadow pair, so there is no clash). The IBL CB is ALWAYS bound (flag=0
// default => ambScale=1, no IBL => old math); the cube/sampler stay null when IBL
// is off and are never sampled (the IBL flag gates). The shared tail math lives
// in PbrShading::IblTail().
static const char* kIblHdr =
    "cbuffer IBL : register(b2) { float iblOn; float iblIntensity; float iblAmbScale; float envMipMax; };\n"
    "TextureCube tEnv : register(t6);\n"
    "SamplerState sEnv : register(s2);\n";
static const char* kIblHdrGlass =
    "cbuffer IBL : register(b3) { float iblOn; float iblIntensity; float iblAmbScale; float envMipMax; };\n"
    "TextureCube tEnv : register(t7);\n"
    "SamplerState sEnv : register(s3);\n";
//! Depth-only PS (shadow cast pass): position comes from kVsCode's mvp, the
//! color output is irrelevant (depth DSV only).
static const char* kPsDepthCode =
    "float4 main():SV_Target { return float4(0.0,0.0,0.0,0.0); }\n";

// Row-vector convention: store Transpose(); HLSL applies mul(v, M).
// E4 night26: tiny aiVector3D helpers used to orthonormalize the tangent-space
// basis in LoadMesh. ASCII only; used only when a normal map is bound.
static float Len3(const aiVector3D& v) { return sqrtf(v.x*v.x + v.y*v.y + v.z*v.z); }
static void  Norm3(aiVector3D& v) { float l = Len3(v); if (l > 1e-5f) { v.x/=l; v.y/=l; v.z/=l; } }
static float Dot3(const aiVector3D& a, const aiVector3D& b) { return a.x*b.x + a.y*b.y + a.z*b.z; }
static aiVector3D Cross3(const aiVector3D& a, const aiVector3D& b) {
    return aiVector3D(a.y*b.z - a.z*b.y, a.z*b.x - a.x*b.z, a.x*b.y - a.y*b.x);
}
static aiVector3D Perp3(const aiVector3D& n) {   // unit vector perpendicular to n
    aiVector3D a = (fabsf(n.x) > fabsf(n.z)) ? aiVector3D(-n.y, n.x, 0.0f) : aiVector3D(0.0f, -n.z, n.y);
    Norm3(a);
    return a;
}
// E4-C: VS also passes uv through (TEXCOORD2); the original kPsCode ignores
// it (PS input signatures are prefix-compatible with VS outputs).
// Optional world-space clip plane (all zero = nothing is cut). The clip
// distance is the last VS output, so pixel shaders do not need to know it.
#define CLIP_CB "cbuffer CLIP : register(b4) { float4 clipPlane; };\n"
static const char* kVsCode =
    "cbuffer CB : register(b0) { float4x4 mvp; float4x4 model; float4 lightDir; float4 baseColor; };\n"
    CLIP_CB
    "struct VI { float3 pos:POSITION; float3 nrm:NORMAL; float2 uv:TEXCOORD0; };\n"
    "struct VO { float4 pos:SV_Position; float3 nrm:TEXCOORD0; float3 wpos:TEXCOORD1; float2 uv:TEXCOORD2; float clip:SV_ClipDistance0; };\n"
    "VO main(VI i){ VO o; o.pos = mul(float4(i.pos,1.0), mvp); float4 wp = mul(float4(i.pos,1.0), model); o.wpos = wp.xyz; o.nrm = normalize(mul(float4(i.nrm,0.0), model).xyz); o.uv = i.uv; o.clip = dot(clipPlane, float4(wp.xyz,1.0)); return o; }\n";
static const char* kPsCode =
    "cbuffer CB : register(b0) { float4x4 mvp; float4x4 model; float4 lightDir; float4 baseColor; };\n"
    "float4 main(float4 pos:SV_Position, float3 nrm:TEXCOORD0, float3 wpos:TEXCOORD1):SV_Target {\n"
    "  float3 L = normalize(lightDir.xyz);\n"
    "  float3 N = normalize(nrm);\n"
    "  float d = max(dot(N, L), 0.0);\n"
    "  float3 eye = normalize(float3(0.0,0.6,-1.0) - wpos);\n"
    "  float rim = pow(1.0 - max(dot(N, eye), 0.0), 3.0);\n"
    "  float3 c = baseColor.rgb * (0.32 + 0.60 * d) + rim * 0.25;\n"
    "  return float4(c, 1.0);\n"
    "}\n";
// E4-B-B/E4-C material PS: lambert + rim + emissive, optional textures.
// texFlags.x gates tBase (albedo = tint * tex), texFlags.y gates tEmissive
// (added in HDR before the caller's tonemap). No texture -> original look.
static const char* kPsMatCode =
    "cbuffer CB : register(b0) { float4x4 mvp; float4x4 model; float4 lightDir; float4 emissive; float4 baseColor; float4 texFlags; };\n"
    "Texture2D tBase : register(t0);\n"
    "Texture2D tEmissive : register(t1);\n"
    "SamplerState ss : register(s0);\n"
    "float4 main(float4 pos:SV_Position, float3 nrm:TEXCOORD0, float3 wpos:TEXCOORD1, float2 uv:TEXCOORD2):SV_Target {\n"
    "  float3 L = normalize(lightDir.xyz);\n"
    "  float3 N = normalize(nrm);\n"
    "  float d = max(dot(N, L), 0.0);\n"
    "  float3 eye = normalize(float3(0.0,0.6,-1.0) - wpos);\n"
    "  float rim = pow(1.0 - max(dot(N, eye), 0.0), 3.0);\n"
    "  float4 tint = baseColor;\n"
    "  if(texFlags.x > 0.5) tint *= tBase.Sample(ss, uv);\n"
    "  float3 c = tint.rgb * (0.32 + 0.60 * d) + rim * 0.25;\n"
    "  if(texFlags.z > 0.5) return float4(emissive.rgb, 1.0);    // flat color (outlines)\n"
    "  float3 e = emissive.rgb;\n"
    "  if(texFlags.y > 0.5) e *= tEmissive.Sample(ss, uv).rgb;    // tinted HDR glow\n"
    "  return float4(c + e, tint.a);\n"
    "}\n";
// E4 Phase2 (PBR): GGX + Smith + Schlick ported from the --pbr-probe reference,
// but with REAL vertex normal (nrm) and REAL camera eyePos (the probe used a
// fake uv-dome normal + fixed eye). The probe's own Reinhard (c/(1+c)) + gamma
// (pow(...,0.4545)) tonemap is DELIBERATELY omitted: output is linear HDR and
// the caller's existing tonemap blit handles it (HDR RT format / exposure are
// unchanged per plan constraints). lightColor is folded to 1 (game light is unit).
// Phase2: D_GGX/V_Smith/FSchlick + the direct term now come from
// PbrShading::FragLib() (single source shared with SkinnedRenderer PBR).
// Math shape unchanged; compiled result verified via amb0.35 A/B stats.
static const std::string kPsPbrCode =
    std::string(
    "cbuffer CB : register(b0) { float4x4 mvp; float4x4 model; float4 lightDir; float4 eyePos; float4 emissive; float4 baseColor; float4 material; float4 texFlags; };\n"
    "Texture2D tBase : register(t0);\n"
    "Texture2D tEmissive : register(t1);\n"
    "Texture2D tRough : register(t2);\n"
    "Texture2D tMetal : register(t3);\n"
    "SamplerState ss : register(s0);\n")
    + kShadowHdr + kIblHdr +
    PbrShading::FragLib() + SurfaceShading::Lib() +
    "float4 main(float4 pos:SV_Position, float3 nrm:TEXCOORD0, float3 wpos:TEXCOORD1, float2 uv:TEXCOORD2):SV_Target {\n"
    "  float3 N = normalize(nrm);\n"
    "  float4 tint = baseColor;\n"
    "  if(texFlags.x > 0.5) tint *= tBase.Sample(ss, uv);\n"
    "  float3 baseCol = tint.rgb;\n"
    "  float footprint = max(length(ddx(wpos)), length(ddy(wpos)));\n"
    "  if(eyePos.w > 1.5) SfGround(wpos, footprint, N, baseCol);    // Style::Ground\n"
    "  float rough = material.x; float metal = material.y;\n"
    "  if(texFlags.z > 0.5) rough = tRough.Sample(ss, uv).r;\n"
    "  if(texFlags.w > 0.5) metal = tMetal.Sample(ss, uv).r;\n"
    "  rough = clamp(rough, 0.05, 1.0); metal = clamp(metal, 0.0, 1.0);\n"
    "  float3 V = normalize(eyePos.xyz - wpos);\n"
    "  float3 L = normalize(lightDir.xyz);\n"
    + kShadowTail + PbrShading::IblTail() +
    "  float3 c = PbrShadeDirectS(N, V, L, baseCol, rough, metal, ambEff, material.w, shadow) + ibl + baseCol * FxLight(wpos, N);\n"
    "  float3 e = emissive.rgb;\n"
    "  if(texFlags.y > 0.5) e *= tEmissive.Sample(ss, uv).rgb;\n"
    "  return float4(c + e, tint.a);    // linear HDR (caller blit tonemaps)\n"
    "}\n";
// E4 night26 (tangent-space PBR): a variant pair that decodes a tangent-space
// normal map. kVsTbnCode shares kVsCode's cbuffer prefix + world transform but
// also reads the interleaved tangent/bitangent and emits a world-space TBN.
// kPsPbrTbnCode is COPIED verbatim from kPsPbrCode; the ONLY functional change
// is that N is perturbed by the normal map (t4) before the identical Cook-
// Torrance math. Normal-map decode assumes OpenGL Y+ (green = +V), matching the
// albedo/emissive V convention that already renders correctly through the same
// UV+loader; the TBN's +V (bitangent) direction comes from assimp's MikkTSpace.
static const char* kVsTbnCode =
    "cbuffer CB : register(b0) { float4x4 mvp; float4x4 model; float4 lightDir; float4 baseColor; };\n"
    CLIP_CB
    "struct VI { float3 pos:POSITION; float3 nrm:NORMAL; float2 uv:TEXCOORD0; float3 tan:TEXCOORD1; float3 bit:TEXCOORD2; };\n"
    "struct VO { float4 pos:SV_Position; float3 T:TEXCOORD0; float3 B:TEXCOORD1; float3 N:TEXCOORD2; float3 wpos:TEXCOORD3; float2 uv:TEXCOORD4; float clip:SV_ClipDistance0; };\n"
    "VO main(VI i){ VO o; o.pos = mul(float4(i.pos,1.0), mvp); float4 wp = mul(float4(i.pos,1.0), model); o.wpos = wp.xyz; float3 N = normalize(mul(float4(i.nrm,0.0), model).xyz); float3 T = normalize(mul(float4(i.tan,0.0), model).xyz); float3 B = normalize(mul(float4(i.bit,0.0), model).xyz); o.T=T; o.B=B; o.N=N; o.uv=i.uv; o.clip = dot(clipPlane, float4(wp.xyz,1.0)); return o; }\n";
static const std::string kPsPbrTbnCode =
    std::string(
    "cbuffer CB : register(b0) { float4x4 mvp; float4x4 model; float4 lightDir; float4 eyePos; float4 emissive; float4 baseColor; float4 material; float4 texFlags; };\n"
    "Texture2D tBase : register(t0);\n"
    "Texture2D tEmissive : register(t1);\n"
    "Texture2D tRough : register(t2);\n"
    "Texture2D tMetal : register(t3);\n"
    "Texture2D tNormal : register(t4);\n"
    "SamplerState ss : register(s0);\n")
    + kShadowHdr + kIblHdr +
    PbrShading::FragLib() + SurfaceShading::Lib() +
    "float4 main(float4 pos:SV_Position, float3 T:TEXCOORD0, float3 B:TEXCOORD1, float3 N0:TEXCOORD2, float3 wpos:TEXCOORD3, float2 uv:TEXCOORD4):SV_Target {\n"
    "  float3 Tt = normalize(T); float3 Bt = normalize(B); float3 Nt = normalize(N0);\n"
    "  float3 nt = tNormal.Sample(ss, uv).xyz * 2.0 - 1.0;\n"
    "  float3 N = normalize(Tt*nt.x + Bt*nt.y + Nt*nt.z);\n"
    "  float4 tint = baseColor;\n"
    "  if(texFlags.x > 0.5) tint *= tBase.Sample(ss, uv);\n"
    "  float3 baseCol = tint.rgb;\n"
    "  float rough = material.x; float metal = material.y;\n"
    "  if(texFlags.z > 0.5) rough = tRough.Sample(ss, uv).r;\n"
    "  if(texFlags.w > 0.5) metal = tMetal.Sample(ss, uv).r;\n"
    "  rough = clamp(rough, 0.05, 1.0); metal = clamp(metal, 0.0, 1.0);\n"
    "  float3 V = normalize(eyePos.xyz - wpos);\n"
    "  float3 L = normalize(lightDir.xyz);\n"
    + kShadowTail + PbrShading::IblTail() +
    "  float3 c = PbrShadeDirectS(N, V, L, baseCol, rough, metal, ambEff, material.w, shadow) + ibl + baseCol * FxLight(wpos, N);\n"
    "  float3 facetN = normalize(cross(ddx(wpos), ddy(wpos)));\n"
    "  if(eyePos.w > 0.5 && eyePos.w < 1.5) {    // Style::Crystal\n"
    "    if(dot(facetN, V) < 0.0) facetN = -facetN;\n"
    "    float3 envSpec = 0.0; float3 envDiff = ambEff;\n"
    "    if(iblOn > 0.5) { envSpec = tEnv.SampleLevel(sEnv, reflect(-V, facetN), 1.0).rgb * iblIntensity; envDiff = tEnv.SampleLevel(sEnv, facetN, max(envMipMax - 2.0, 0.0)).rgb * iblIntensity; }\n"
    "    return float4(SfCrystal(wpos, model, facetN, V, L, shadow, material.w, envSpec, envDiff) + float3(0.20, 0.45, 0.60) * FxLight(wpos, facetN), tint.a);\n"
    "  }\n"
    "  float3 e = emissive.rgb;\n"
    "  if(texFlags.y > 0.5) e *= tEmissive.Sample(ss, uv).rgb;\n"
    "  return float4(c + e, tint.a);    // linear HDR (caller blit tonemaps)\n"
    "}\n";
// E4 night29 (Crystal glass): COPIED verbatim from kPsPbrTbnCode (identical
// TBN decode + Cook-Torrance), with a glass tail that samples the PRE-CRYSTAL
// background copy (t5, prepared by PrepareGlass) offset by the perturbed world
// normal and blends it over the shaded crystal, plus a fresnel rim for edge
// reflectivity. Emissive stays (scaled). Used only by DrawPbrGlass, which the
// caller reaches only for the Crystal handles under --native-crystal-glass.
static const std::string kPsPbrGlassCode =
    std::string(
    "cbuffer CB : register(b0) { float4x4 mvp; float4x4 model; float4 lightDir; float4 eyePos; float4 emissive; float4 baseColor; float4 material; float4 texFlags; };\n"
    "cbuffer GLASS : register(b1) { float2 invVP; float refrScale; float refrMix; float4 refrTint; float4 fresTint; float fresnel; float emisScale; float2 pad; };\n"
    "Texture2D tBase : register(t0);\n"
    "Texture2D tEmissive : register(t1);\n"
    "Texture2D tRough : register(t2);\n"
    "Texture2D tMetal : register(t3);\n"
    "Texture2D tNormal : register(t4);\n"
    "Texture2D tBackground : register(t5);\n"
    "SamplerState ss : register(s0);\n"
    "SamplerState ssClamp : register(s1);\n")
    + kShadowHdrGlass + kIblHdrGlass +
    PbrShading::FragLib() +
    "float4 main(float4 pos:SV_Position, float3 T:TEXCOORD0, float3 B:TEXCOORD1, float3 N0:TEXCOORD2, float3 wpos:TEXCOORD3, float2 uv:TEXCOORD4):SV_Target {\n"
    "  float3 Tt = normalize(T); float3 Bt = normalize(B); float3 Nt = normalize(N0);\n"
    "  float3 nt = tNormal.Sample(ss, uv).xyz * 2.0 - 1.0;\n"
    "  float3 N = normalize(Tt*nt.x + Bt*nt.y + Nt*nt.z);\n"
    "  float4 tint = baseColor;\n"
    "  if(texFlags.x > 0.5) tint *= tBase.Sample(ss, uv);\n"
    "  float3 baseCol = tint.rgb;\n"
    "  float rough = material.x; float metal = material.y;\n"
    "  if(texFlags.z > 0.5) rough = tRough.Sample(ss, uv).r;\n"
    "  if(texFlags.w > 0.5) metal = tMetal.Sample(ss, uv).r;\n"
    "  rough = clamp(rough, 0.05, 1.0); metal = clamp(metal, 0.0, 1.0);\n"
    "  float3 V = normalize(eyePos.xyz - wpos);\n"
    "  float3 L = normalize(lightDir.xyz);\n"
    + kShadowTail + PbrShading::IblTail() +
    "  float3 c = PbrShadeDirectS(N, V, L, baseCol, rough, metal, ambEff, material.w, shadow) + ibl + baseCol * FxLight(wpos, N);\n"
    "  float3 e = emissive.rgb;\n"
    "  if(texFlags.y > 0.5) e *= tEmissive.Sample(ss, uv).rgb;\n"
    "  // glass tail: screen-space refraction of the pre-crystal background\n"
    "  float NdotV = max(dot(N, V), 0.0);\n"
    "  float F = pow(1.0 - NdotV, 4.0) * fresnel;\n"
    "  float2 suv = pos.xy * invVP;\n"
    "  float2 off = float2(N.x, N.z) * refrScale;\n"
    "  float2 tc = clamp(suv + off, float2(0.002, 0.002), float2(0.998, 0.998));\n"
    "  float3 bg = tBackground.Sample(ssClamp, tc).rgb;\n"
    "  float3 refr = bg * refrTint.rgb;\n"
    "  float3 g = lerp(c, refr, refrMix) + fresTint.rgb * F;\n"
    "  return float4(g + e * emisScale, tint.a);  // linear HDR (caller blit tonemaps)\n"
    "}\n";

static void CollectMeshXforms(const aiNode* node, const aiMatrix4x4& parent,
                              std::unordered_map<unsigned, aiMatrix4x4>& out)
{
    aiMatrix4x4 abs = parent * node->mTransformation;
    for(unsigned m = 0; m < node->mNumMeshes; ++m)
        out[node->mMeshes[m]] = abs;
    for(unsigned c = 0; c < node->mNumChildren; ++c)
        CollectMeshXforms(node->mChildren[c], abs, out);
}

} // namespace GR

using namespace DirectX;

static std::string g_lastLoadError;

//! @brief --dx11-logs gated diagnostic for the native PBR render path (append,
//!        ASCII); normal runs create no files. Mirrors the other native logs.
static void logGR(const char* fmt, ...)
{
    static FILE* f = nullptr;
    static const bool g_log = [] {
        const wchar_t* cl = GetCommandLineW();
        return cl != nullptr && wcsstr(cl, L"--dx11-logs") != nullptr;
    }();
    if (!g_log) return;
    if (f == nullptr) { if (fopen_s(&f, "e4_native_models.log", "at") != 0) return; }
    va_list ap; va_start(ap, fmt); vfprintf(f, fmt, ap); va_end(ap); fflush(f);
}

GameRender& GameRender::Get()
{
    static GameRender s_inst;
    return s_inst;
}

const std::string& GameRender::LastLoadError()
{
    return g_lastLoadError;
}

bool GameRender::Init(ID3D11Device* device, ID3D11DeviceContext* ctx)
{
    if (m_ready) return true;
    m_device = device;
    m_ctx    = ctx;
    if (device == nullptr || ctx == nullptr) return false;
    logGR("GameRender::Init: entered (device=%p)\n", (void*)device);

    ComPtr<ID3DBlob> vsBlob, psBlob, psMatBlob, psPbrBlob, err;
    if (FAILED(D3DCompile(GR::kVsCode, strlen(GR::kVsCode), nullptr, nullptr, nullptr,
                          "main", "vs_5_0", 0, 0, &vsBlob, &err))) return false;
    if (FAILED(D3DCompile(GR::kPsCode, strlen(GR::kPsCode), nullptr, nullptr, nullptr,
                          "main", "ps_5_0", 0, 0, &psBlob, &err))) return false;
    if (FAILED(D3DCompile(GR::kPsMatCode, strlen(GR::kPsMatCode), nullptr, nullptr, nullptr,
                          "main", "ps_5_0", 0, 0, &psMatBlob, &err))) return false;
    if (FAILED(D3DCompile(GR::kPsPbrCode.c_str(), (UINT)GR::kPsPbrCode.size(), nullptr, nullptr, nullptr,
                          "main", "ps_5_0", 0, 0, &psPbrBlob, &err))) {
        logGR("kPsPbrCode compile FAILED: %s\n", err ? (const char*)err->GetBufferPointer() : "(no err blob)");
        return false;
    }
    logGR("kPsPbrCode compile OK\n");
    if (FAILED(device->CreateVertexShader(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), nullptr, &m_vs))) return false;
    if (FAILED(device->CreatePixelShader(psBlob->GetBufferPointer(), psBlob->GetBufferSize(), nullptr, &m_ps))) return false;
    if (FAILED(device->CreatePixelShader(psMatBlob->GetBufferPointer(), psMatBlob->GetBufferSize(), nullptr, &m_psMat))) return false;
    if (FAILED(device->CreatePixelShader(psPbrBlob->GetBufferPointer(), psPbrBlob->GetBufferSize(), nullptr, &m_psPbr))) return false;

    D3D11_INPUT_ELEMENT_DESC il[] = {
        {"POSITION",0,DXGI_FORMAT_R32G32B32_FLOAT,0,0, D3D11_INPUT_PER_VERTEX_DATA,0},
        {"NORMAL",  0,DXGI_FORMAT_R32G32B32_FLOAT,0,12,D3D11_INPUT_PER_VERTEX_DATA,0},
        {"TEXCOORD",0,DXGI_FORMAT_R32G32_FLOAT,   0,24,D3D11_INPUT_PER_VERTEX_DATA,0},
    };
    if (FAILED(device->CreateInputLayout(il, 3, vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), &m_layout))) return false;

    D3D11_BUFFER_DESC cbd{}; cbd.ByteWidth = (UINT)sizeof(GR::CBData);
    cbd.Usage = D3D11_USAGE_DYNAMIC; cbd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    cbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if (FAILED(device->CreateBuffer(&cbd, nullptr, &m_cb))) return false;
    cbd.ByteWidth = (UINT)sizeof(GR::CBDataMat);
    if (FAILED(device->CreateBuffer(&cbd, nullptr, &m_cbMat))) return false;
    cbd.ByteWidth = (UINT)sizeof(GR::CBDataPbr);
    if (FAILED(device->CreateBuffer(&cbd, nullptr, &m_cbPbr))) return false;

    // Clip plane, all zero until SetClipAbove is called.
    const XMFLOAT4         noClip(0.0f, 0.0f, 0.0f, 0.0f);
    D3D11_SUBRESOURCE_DATA clipInit{ &noClip, 0, 0 };
    D3D11_BUFFER_DESC      clipDesc{};
    clipDesc.ByteWidth = (UINT)sizeof(XMFLOAT4);
    clipDesc.Usage     = D3D11_USAGE_DEFAULT;
    clipDesc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    if (FAILED(device->CreateBuffer(&clipDesc, &clipInit, &m_cbClip))) return false;

    D3D11_RASTERIZER_DESC rsd{}; rsd.FillMode = D3D11_FILL_SOLID; rsd.CullMode = D3D11_CULL_NONE; rsd.DepthClipEnable = TRUE;
    if (FAILED(device->CreateRasterizerState(&rsd, &m_rs))) return false;

    // Anisotropic/wrap sampler for material textures (full mip chains).
    D3D11_SAMPLER_DESC sd{};
    sd.Filter    = D3D11_FILTER_ANISOTROPIC;
    sd.MaxAnisotropy = 8;
    sd.AddressU  = D3D11_TEXTURE_ADDRESS_WRAP;
    sd.AddressV  = D3D11_TEXTURE_ADDRESS_WRAP;
    sd.AddressW  = D3D11_TEXTURE_ADDRESS_WRAP;
    sd.MaxLOD    = D3D11_FLOAT32_MAX;
    if (FAILED(device->CreateSamplerState(&sd, &m_sampler))) return false;

    // E4 night26: optional tangent-space PBR variant for normal mapping. Built
    // best-effort: if any step fails we leave these null and DrawPbr keeps using
    // the tangent-free m_psPbr path, so the existing render path is never broken.
    {
        ComPtr<ID3DBlob> vsTbnBlob, psPbrTbnBlob;
        bool tbnOk = SUCCEEDED(D3DCompile(GR::kVsTbnCode, strlen(GR::kVsTbnCode), nullptr, nullptr, nullptr,
                                          "main", "vs_5_0", 0, 0, &vsTbnBlob, &err))
                  && SUCCEEDED(D3DCompile(GR::kPsPbrTbnCode.c_str(), (UINT)GR::kPsPbrTbnCode.size(), nullptr, nullptr, nullptr,
                                          "main", "ps_5_0", 0, 0, &psPbrTbnBlob, &err));
        if (tbnOk) {
            if (FAILED(device->CreateVertexShader(vsTbnBlob->GetBufferPointer(), vsTbnBlob->GetBufferSize(), nullptr, &m_vsTbn))) tbnOk = false;
            if (tbnOk && FAILED(device->CreatePixelShader(psPbrTbnBlob->GetBufferPointer(), psPbrTbnBlob->GetBufferSize(), nullptr, &m_psPbrTbn))) tbnOk = false;
            if (tbnOk) {
                // Same GameMeshVert stream, extended past the 32B prefix with the
                // tangent (offset 32) and bitangent (offset 44). Single stream.
                D3D11_INPUT_ELEMENT_DESC ilTbn[] = {
                    {"POSITION",0,DXGI_FORMAT_R32G32B32_FLOAT,0,0,  D3D11_INPUT_PER_VERTEX_DATA,0},
                    {"NORMAL",  0,DXGI_FORMAT_R32G32B32_FLOAT,0,12, D3D11_INPUT_PER_VERTEX_DATA,0},
                    {"TEXCOORD",0,DXGI_FORMAT_R32G32_FLOAT,   0,24, D3D11_INPUT_PER_VERTEX_DATA,0},
                    {"TEXCOORD",1,DXGI_FORMAT_R32G32B32_FLOAT,0,32, D3D11_INPUT_PER_VERTEX_DATA,0},
                    {"TEXCOORD",2,DXGI_FORMAT_R32G32B32_FLOAT,0,44, D3D11_INPUT_PER_VERTEX_DATA,0},
                };
                if (FAILED(device->CreateInputLayout(ilTbn, 5, vsTbnBlob->GetBufferPointer(), vsTbnBlob->GetBufferSize(), &m_layoutTbn))) tbnOk = false;
            }
        }
        if (!tbnOk) { m_vsTbn = nullptr; m_psPbrTbn = nullptr; m_layoutTbn = nullptr; }
    }

    // E4 night29: optional Crystal-glass PS + params CB + background sampler.
    // Best-effort like the TBN block: failures leave glass disabled and the
    // callers fall back to DrawPbr (old look), so no other path is affected.
    {
        ComPtr<ID3DBlob> psGlassBlob;
        bool glassOk = SUCCEEDED(D3DCompile(GR::kPsPbrGlassCode.c_str(), (UINT)GR::kPsPbrGlassCode.size(),
                                            nullptr, nullptr, nullptr, "main", "ps_5_0", 0, 0, &psGlassBlob, &err));
        if (glassOk) {
            D3D11_BUFFER_DESC gcd{}; gcd.ByteWidth = (UINT)sizeof(GR::CBGlass);
            gcd.Usage = D3D11_USAGE_DYNAMIC; gcd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
            gcd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
            if (FAILED(device->CreateBuffer(&gcd, nullptr, &m_cbGlass))) glassOk = false;
        }
        if (glassOk) {
            D3D11_SAMPLER_DESC csd{};
            csd.Filter   = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
            csd.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
            csd.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
            csd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
            csd.MaxLOD   = 0.0f;
            if (FAILED(device->CreateSamplerState(&csd, &m_samplerClamp))) glassOk = false;
        }
        if (glassOk && FAILED(device->CreatePixelShader(psGlassBlob->GetBufferPointer(),
                                                        psGlassBlob->GetBufferSize(), nullptr, &m_psPbrGlass)))
            glassOk = false;
        if (!glassOk) { m_psPbrGlass = nullptr; m_cbGlass = nullptr; m_samplerClamp = nullptr; }
    }

    // E4 night30: depth-only PS for the shadow cast pass (best-effort like the
    // others) and the shadow param CB/sampler (ShadowRenderer owns them).
    // DrawDepth null-checks the PS, so a failure only disables shadows.
    {
        ComPtr<ID3DBlob> psDepthBlob;
        if (SUCCEEDED(D3DCompile(GR::kPsDepthCode, strlen(GR::kPsDepthCode), nullptr, nullptr, nullptr,
                                 "main", "ps_5_0", 0, 0, &psDepthBlob, &err)))
            device->CreatePixelShader(psDepthBlob->GetBufferPointer(), psDepthBlob->GetBufferSize(), nullptr, &m_psDepth);
        ShadowRenderer::Get().Init(device, ctx);
        logGR("calling EnvironmentIBL::Init\n");
        EnvironmentIBL::Get().Init(device, ctx);   // E4 night30c IBL sky
        logGR("EnvironmentIBL::Init returned\n");
    }

    m_ready = true;
    m_meshes.resize(1);   // slot 0 reserved as invalid handle
    return true;
}

void GameRender::Shutdown()
{
    m_meshes.clear();
    m_rs = nullptr; m_cb = nullptr; m_cbMat = nullptr; m_cbPbr = nullptr; m_layout = nullptr; m_layoutTbn = nullptr;
    m_ps = nullptr; m_psMat = nullptr; m_psPbr = nullptr; m_psPbrTbn = nullptr; m_vs = nullptr; m_vsTbn = nullptr; m_sampler = nullptr;
    m_psPbrGlass = nullptr; m_cbGlass = nullptr; m_samplerClamp = nullptr;   // E4 night29 glass
    m_glassBg = nullptr; m_glassSrv = nullptr; m_glassW = 0; m_glassH = 0;   // E4 night29 glass
    m_psDepth = nullptr;                                                      // E4 night30 shadow cast
    ShadowRenderer::Get().Shutdown();                                          // E4 night30 shadow map
    EnvironmentIBL::Get().Shutdown();                                          // E4 night30c IBL sky
    m_device = nullptr; m_ctx = nullptr;
    m_ready = false;
}

unsigned GameRender::CountMaterials(const char* path)
{
    const auto     importer = FbxSceneFile::Read(path, FbxSceneFile::Purpose::Material);
    const aiScene* scene    = importer->GetScene();
    return (scene != nullptr) ? scene->mNumMaterials : 0u;
}

unsigned GameRender::LoadMesh(const char* path, float* boxOut, int materialIndex)
{
    if (!m_ready) return 0;
    const auto     importer = FbxSceneFile::Read(path, FbxSceneFile::Purpose::Mesh);
    const aiScene* scene    = importer->GetScene();
    if (scene == nullptr || !scene->HasMeshes()) {
        g_lastLoadError = std::string("ReadFile: ") + (scene ? "no meshes" : importer->GetErrorString());
        return 0;
    }

    std::unordered_map<unsigned, aiMatrix4x4> xforms;
    if (scene->mRootNode != nullptr)
        GR::CollectMeshXforms(scene->mRootNode, aiMatrix4x4(), xforms);

    std::vector<GameMeshVert> verts;
    std::vector<uint32_t>     inds;
    float mn[3] = { 1e9f, 1e9f, 1e9f };
    float mx[3] = { -1e9f, -1e9f, -1e9f };

    for (unsigned m = 0; m < scene->mNumMeshes; ++m) {
        const aiMesh* mesh = scene->mMeshes[m];
        // The box always covers the whole file; geometry only the asked material.
        const bool wanted = (materialIndex < 0) || ((int)mesh->mMaterialIndex == materialIndex);
        uint32_t base = (uint32_t)verts.size();
        aiMatrix4x4 T = xforms.count(m) ? xforms[m] : aiMatrix4x4();
        aiMatrix3x3 rot(T.a1, T.a2, T.a3, T.b1, T.b2, T.b3, T.c1, T.c2, T.c3);
        bool hasN  = mesh->HasNormals();
        bool hasUV = (mesh->mTextureCoords[0] != nullptr);
        bool hasTan = mesh->HasTangentsAndBitangents();
        for (unsigned i = 0; i < mesh->mNumVertices; ++i) {
            GameMeshVert v{};
            aiVector3D p = T * mesh->mVertices[i];
            v.px = p.x; v.py = p.y; v.pz = p.z;
            if (hasN) { aiVector3D n = rot * mesh->mNormals[i]; n.Normalize(); v.nx = n.x; v.ny = n.y; v.nz = n.z; }
            else      { v.ny = 1.0f; }
            if (hasUV) { v.u = mesh->mTextureCoords[0][i].x; v.v = 1.0f - mesh->mTextureCoords[0][i].y; }    // FBX V is bottom-up, D3D top-down
            // E4 night26: tangent-space basis in loaded/world space for normal
            // mapping (header). assimp's MikkTSpace gives authoritative +U
            // (tangent) / +V (bitangent); rotate both exactly like the normal,
            // then Gram-Schmidt-orthonormalize (keeps U/V directions & signs) and
            // guard degenerate (zero-length) tangents. Only consumed when DrawPbr
            // has a normal map bound; harmless (and NaN-safe) for every mesh.
            aiVector3D nv(v.nx, v.ny, v.nz); GR::Norm3(nv);
            aiVector3D tv, bv;
            if (hasTan) { tv = rot * mesh->mTangents[i]; bv = rot * mesh->mBitangents[i]; }
            GR::Norm3(tv);
            if (GR::Len3(tv) < 1e-5f) tv = GR::Perp3(nv);                            // degenerate tangent
            tv = tv - nv * GR::Dot3(tv, nv); GR::Norm3(tv);                          // T perpendicular to N
            bv = bv - nv * GR::Dot3(bv, nv) - tv * GR::Dot3(bv, tv); GR::Norm3(bv);  // B perpendicular to N,T (assimp V dir)
            if (GR::Len3(bv) < 1e-5f) bv = GR::Cross3(nv, tv);                      // degenerate bitangent fallback
            GR::Norm3(bv);
            v.tx = tv.x; v.ty = tv.y; v.tz = tv.z;
            v.bx = bv.x; v.by = bv.y; v.bz = bv.z;
            if (wanted) verts.push_back(v);
            mn[0] = std::min(mn[0], v.px); mx[0] = std::max(mx[0], v.px);
            mn[1] = std::min(mn[1], v.py); mx[1] = std::max(mx[1], v.py);
            mn[2] = std::min(mn[2], v.pz); mx[2] = std::max(mx[2], v.pz);
        }
        for (unsigned f = 0; wanted && f < mesh->mNumFaces; ++f) {
            const aiFace& face = mesh->mFaces[f];
            for (unsigned k = 0; k < face.mNumIndices; ++k)
                inds.push_back(base + face.mIndices[k]);
        }
    }
    if (verts.empty() || inds.empty()) { g_lastLoadError = "empty mesh"; return 0; }

    if (boxOut != nullptr) {
        for (int i = 0; i < 3; ++i) { boxOut[i] = mn[i]; boxOut[i + 3] = mx[i]; }
    }

    GameRender::MeshData md;
    D3D11_SUBRESOURCE_DATA vi{ verts.data(), 0, 0 };
    D3D11_BUFFER_DESC vbd{}; vbd.ByteWidth = (UINT)(verts.size() * sizeof(GameMeshVert));
    vbd.Usage = D3D11_USAGE_DEFAULT; vbd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    if (FAILED(m_device->CreateBuffer(&vbd, &vi, &md.vb))) { g_lastLoadError = "vb create"; return 0; }
    D3D11_SUBRESOURCE_DATA ii{ inds.data(), 0, 0 };
    D3D11_BUFFER_DESC ibd{}; ibd.ByteWidth = (UINT)(inds.size() * sizeof(uint32_t));
    ibd.Usage = D3D11_USAGE_DEFAULT; ibd.BindFlags = D3D11_BIND_INDEX_BUFFER;
    if (FAILED(m_device->CreateBuffer(&ibd, &ii, &md.ib))) { g_lastLoadError = "ib create"; return 0; }
    md.indexCount = (UINT)inds.size();

    m_meshes.push_back(std::move(md));
    return (unsigned)(m_meshes.size() - 1);
}

void GameRender::Draw(unsigned handle, const DirectX::XMMATRIX& model,
                      const DirectX::XMFLOAT4& color,
                      const DirectX::XMMATRIX& view, const DirectX::XMMATRIX& proj)
{
    if (!m_ready || handle == 0 || handle >= m_meshes.size()) return;
    MeshData& md = m_meshes[handle];

    XMMATRIX mvp = model * view * proj;
    GR::CBData cb{};
    XMStoreFloat4x4(&cb.mvp,   XMMatrixTranspose(mvp));    // baked convention
    XMStoreFloat4x4(&cb.model, XMMatrixTranspose(model));
    XMStoreFloat4(&cb.lightDir, PbrShading::LightToDir());
    cb.baseColor = color;

    m_ctx->RSSetState(m_rs.Get());
    m_ctx->IASetInputLayout(m_layout.Get());
    m_ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    m_ctx->VSSetShader(m_vs.Get(), nullptr, 0);
    m_ctx->PSSetShader(m_ps.Get(), nullptr, 0);
    m_ctx->VSSetConstantBuffers(0, 1, m_cb.GetAddressOf());
    BindClip();
    m_ctx->PSSetConstantBuffers(0, 1, m_cb.GetAddressOf());

    D3D11_MAPPED_SUBRESOURCE mp{};
    if (FAILED(m_ctx->Map(m_cb.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mp))) return;
    memcpy(mp.pData, &cb, sizeof(GR::CBData));
    m_ctx->Unmap(m_cb.Get(), 0);

    UINT stride = (UINT)sizeof(GameMeshVert), offset = 0;
    m_ctx->IASetVertexBuffers(0, 1, md.vb.GetAddressOf(), &stride, &offset);
    m_ctx->IASetIndexBuffer(md.ib.Get(), DXGI_FORMAT_R32_UINT, 0);
    m_ctx->DrawIndexed(md.indexCount, 0, 0);
}

void GameRender::DrawMaterial(unsigned handle, const DirectX::XMMATRIX& model,
                              const DirectX::XMFLOAT4& baseColor, const DirectX::XMFLOAT4& emissive,
                              const DirectX::XMMATRIX& view, const DirectX::XMMATRIX& proj,
                              ID3D11ShaderResourceView* baseSrv, ID3D11ShaderResourceView* emissiveSrv,
                              bool flatColor)
{
    if (!m_ready || handle == 0 || handle >= m_meshes.size()) return;
    MeshData& md = m_meshes[handle];

    XMMATRIX mvp = model * view * proj;
    GR::CBDataMat cb{};
    XMStoreFloat4x4(&cb.mvp,   XMMatrixTranspose(mvp));    // baked convention
    XMStoreFloat4x4(&cb.model, XMMatrixTranspose(model));
    XMStoreFloat4(&cb.lightDir, PbrShading::LightToDir());
    cb.emissive  = emissive;
    cb.baseColor = baseColor;
    cb.texFlags  = XMFLOAT4(baseSrv ? 1.0f : 0.0f, emissiveSrv ? 1.0f : 0.0f, flatColor ? 1.0f : 0.0f, 0.0f);

    m_ctx->RSSetState(m_rs.Get());
    m_ctx->IASetInputLayout(m_layout.Get());
    m_ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    m_ctx->VSSetShader(m_vs.Get(), nullptr, 0);
    m_ctx->PSSetShader(m_psMat.Get(), nullptr, 0);
    m_ctx->VSSetConstantBuffers(0, 1, m_cbMat.GetAddressOf());
    BindClip();
    m_ctx->PSSetConstantBuffers(0, 1, m_cbMat.GetAddressOf());
    // E4-C texture binds (flag-gated sampling; null SRVs are never dereferenced).
    ID3D11ShaderResourceView* srvs[2] = { baseSrv, emissiveSrv };
    m_ctx->PSSetShaderResources(0, 2, srvs);
    m_ctx->PSSetSamplers(0, 1, m_sampler.GetAddressOf());

    D3D11_MAPPED_SUBRESOURCE mp{};
    if (FAILED(m_ctx->Map(m_cbMat.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mp))) return;
    memcpy(mp.pData, &cb, sizeof(GR::CBDataMat));
    m_ctx->Unmap(m_cbMat.Get(), 0);

    UINT stride = (UINT)sizeof(GameMeshVert), offset = 0;
    m_ctx->IASetVertexBuffers(0, 1, md.vb.GetAddressOf(), &stride, &offset);
    m_ctx->IASetIndexBuffer(md.ib.Get(), DXGI_FORMAT_R32_UINT, 0);
    m_ctx->DrawIndexed(md.indexCount, 0, 0);
}

void GameRender::DrawPbr(unsigned handle, const DirectX::XMMATRIX& model,
                         const DirectX::XMFLOAT4& baseColor, const DirectX::XMFLOAT4& emissive,
                         const DirectX::XMFLOAT3& eyePos, float rough, float metal, float ambient,
                         float lightIntensity,
                         const DirectX::XMMATRIX& view, const DirectX::XMMATRIX& proj,
                          ID3D11ShaderResourceView* baseSrv, ID3D11ShaderResourceView* emissiveSrv,
                           ID3D11ShaderResourceView* roughnessSrv, ID3D11ShaderResourceView* metallicSrv,
                           ID3D11ShaderResourceView* normalSrv,
                           ID3D11ShaderResourceView* shadowSrv, ID3D11Buffer* shadowCb,
                           ID3D11SamplerState* shadowCmp, SurfaceShading::Style style)
{
    if (!m_ready || handle == 0 || handle >= m_meshes.size() || !m_psPbr) return;
    MeshData& md = m_meshes[handle];

    XMMATRIX mvp = model * view * proj;
    GR::CBDataPbr cb{};
    XMStoreFloat4x4(&cb.mvp,   XMMatrixTranspose(mvp));     // baked convention
    XMStoreFloat4x4(&cb.model, XMMatrixTranspose(model));
    // Same light direction as DrawMaterial so the PBR<->Lambert A/B is fair.
    XMStoreFloat4(&cb.lightDir, PbrShading::LightToDir());
    XMStoreFloat4(&cb.eyePos, XMVectorSet(eyePos.x, eyePos.y, eyePos.z, static_cast<float>(style)));
    cb.emissive  = emissive;
    cb.baseColor = baseColor;
    cb.material  = XMFLOAT4(rough, metal, ambient, lightIntensity);
    cb.texFlags  = XMFLOAT4(baseSrv ? 1.0f : 0.0f, emissiveSrv ? 1.0f : 0.0f,
                            roughnessSrv ? 1.0f : 0.0f, metallicSrv ? 1.0f : 0.0f);

    // E4 night26: use the tangent-space variant only when a normal map is bound
    // AND the tangent pipeline is available; otherwise the original flat-normal
    // PBR path runs exactly as before (bit-identical fallback).
    bool useTbn = (normalSrv != nullptr) && (m_psPbrTbn != nullptr) &&
                  (m_vsTbn != nullptr) && (m_layoutTbn != nullptr);

    m_ctx->RSSetState(m_rs.Get());
    m_ctx->IASetInputLayout(useTbn ? m_layoutTbn.Get() : m_layout.Get());
    m_ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    m_ctx->VSSetShader(useTbn ? m_vsTbn.Get() : m_vs.Get(), nullptr, 0);
    m_ctx->PSSetShader(useTbn ? m_psPbrTbn.Get() : m_psPbr.Get(), nullptr, 0);
    m_ctx->VSSetConstantBuffers(0, 1, m_cbPbr.GetAddressOf());
    BindClip();
    m_ctx->PSSetConstantBuffers(0, 1, m_cbPbr.GetAddressOf());
    // Flag-gated sampling: null SRVs are never dereferenced by the shader. The
    // tangent variant adds t4 (normal map); srvs[4] stays null on the flat path.
    // E4 night30: t5 = shadow map (sampled only when the SHADOW CB flag is on;
    // the SHADOW CB is always bound, defaults flag=0 => old math untouched).
    ID3D11ShaderResourceView* srvs[6] = { baseSrv, emissiveSrv, roughnessSrv, metallicSrv,
                                          useTbn ? normalSrv : nullptr, shadowSrv };
    m_ctx->PSSetShaderResources(0, 6, srvs);
    m_ctx->PSSetSamplers(0, 1, m_sampler.GetAddressOf());
    ID3D11SamplerState* smp1 = shadowCmp;
    m_ctx->PSSetSamplers(1, 1, &smp1);
    ID3D11Buffer* cbShadow = shadowCb ? shadowCb : ShadowRenderer::Get().CbShadow();
    if (cbShadow != nullptr) m_ctx->PSSetConstantBuffers(1, 1, &cbShadow);
    // E4 night30c (dev --native-ibl): environment IBL. Cube t6 + linear sampler
    // s2 + param CB b2 from the EnvironmentIBL singleton. The CB is always bound
    // (flag=0 => old math); cube/sampler stay null when IBL is off (never sampled).
    ID3D11ShaderResourceView* envSrv = EnvironmentIBL::Get().Srv();
    if (envSrv != nullptr) m_ctx->PSSetShaderResources(6, 1, &envSrv);
    ID3D11SamplerState* envSmp = EnvironmentIBL::Get().Sampler();
    if (envSmp != nullptr) m_ctx->PSSetSamplers(2, 1, &envSmp);
    ID3D11Buffer* iblCb = EnvironmentIBL::Get().Cb();
    if (iblCb != nullptr) m_ctx->PSSetConstantBuffers(2, 1, &iblCb);

    D3D11_MAPPED_SUBRESOURCE mp{};
    if (FAILED(m_ctx->Map(m_cbPbr.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mp))) return;
    memcpy(mp.pData, &cb, sizeof(GR::CBDataPbr));
    m_ctx->Unmap(m_cbPbr.Get(), 0);

    UINT stride = (UINT)sizeof(GameMeshVert), offset = 0;
    m_ctx->IASetVertexBuffers(0, 1, md.vb.GetAddressOf(), &stride, &offset);
    m_ctx->IASetIndexBuffer(md.ib.Get(), DXGI_FORMAT_R32_UINT, 0);
    m_ctx->DrawIndexed(md.indexCount, 0, 0);
}

// ---------------------------------------------------------------------------
// E4 night29 Crystal glass (screen-space refraction). All four entry points
// are opt-in from NativeModelRegistry (--native-crystal-glass); nothing else
// calls them. Failure paths return false so callers can draw via DrawPbr.
// ---------------------------------------------------------------------------

bool GameRender::CrystalGlassReady() const
{
    return m_ready && m_psPbrGlass != nullptr && m_vsTbn != nullptr &&
           m_layoutTbn != nullptr && m_cbGlass != nullptr && m_samplerClamp != nullptr;
}

void GameRender::SetGlassParams(float refrScale, float refrMix, float fresnel, float emisScale)
{
    m_gRefrScale = refrScale;
    m_gRefrMix   = refrMix;
    m_gFresnel   = fresnel;
    m_gEmisScale = emisScale;
}

bool GameRender::PrepareGlass(ID3D11Resource* hdrSource, UINT width, UINT height)
{
    if (!m_ready || hdrSource == nullptr || width == 0 || height == 0) return false;
    if (m_glassBg == nullptr || m_glassW != width || m_glassH != height) {
        m_glassSrv = nullptr;
        m_glassBg  = nullptr;
        D3D11_TEXTURE2D_DESC td{};
        td.Width = width; td.Height = height; td.MipLevels = 1; td.ArraySize = 1;
        td.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;   // match the HDR RT exactly
        td.SampleDesc.Count = 1; td.Usage = D3D11_USAGE_DEFAULT;
        td.BindFlags = D3D11_BIND_SHADER_RESOURCE;    // SRV only: never an OM target
        if (FAILED(m_device->CreateTexture2D(&td, nullptr, &m_glassBg))) { m_glassW = 0; m_glassH = 0; return false; }
        if (FAILED(m_device->CreateShaderResourceView(m_glassBg.Get(), nullptr, &m_glassSrv))) {
            m_glassBg = nullptr; m_glassW = 0; m_glassH = 0; return false;
        }
        m_glassW = width; m_glassH = height;
    }
    m_glassInvVP = XMFLOAT2(1.0f / (float)width, 1.0f / (float)height);
    // GPU copy: source may still be bound as the OM render target (no draw in
    // flight); destination is a different resource, so no RT/SRV hazard.
    m_ctx->CopySubresourceRegion(m_glassBg.Get(), 0, 0, 0, 0, hdrSource, 0, nullptr);
    return m_glassSrv != nullptr;
}

bool GameRender::DrawPbrGlass(unsigned handle, const DirectX::XMMATRIX& model,
                              const DirectX::XMFLOAT4& baseColor, const DirectX::XMFLOAT4& emissive,
                              const DirectX::XMFLOAT3& eyePos, float rough, float metal, float ambient,
                              float lightIntensity,
                              const DirectX::XMMATRIX& view, const DirectX::XMMATRIX& proj,
                              ID3D11ShaderResourceView* baseSrv, ID3D11ShaderResourceView* emissiveSrv,
                              ID3D11ShaderResourceView* roughnessSrv, ID3D11ShaderResourceView* metallicSrv,
                              ID3D11ShaderResourceView* normalSrv,
                              ID3D11ShaderResourceView* shadowSrv, ID3D11Buffer* shadowCb,
                              ID3D11SamplerState* shadowCmp)
{
    // Glass needs the TBN path (normal map decodes the refraction offset) and
    // a background copy staged THIS frame. Everything else = caller fallback.
    if (!CrystalGlassReady() || handle == 0 || handle >= m_meshes.size() ||
        m_glassSrv == nullptr || m_glassW == 0 || normalSrv == nullptr) return false;
    MeshData& md = m_meshes[handle];

    XMMATRIX mvp = model * view * proj;
    GR::CBDataPbr cb{};
    XMStoreFloat4x4(&cb.mvp,   XMMatrixTranspose(mvp));     // baked convention
    XMStoreFloat4x4(&cb.model, XMMatrixTranspose(model));
    XMStoreFloat4(&cb.lightDir, PbrShading::LightToDir());
    XMStoreFloat4(&cb.eyePos, XMVectorSet(eyePos.x, eyePos.y, eyePos.z, 0.0f));
    cb.emissive  = emissive;
    cb.baseColor = baseColor;
    cb.material  = XMFLOAT4(rough, metal, ambient, lightIntensity);
    cb.texFlags  = XMFLOAT4(baseSrv ? 1.0f : 0.0f, emissiveSrv ? 1.0f : 0.0f,
                            roughnessSrv ? 1.0f : 0.0f, metallicSrv ? 1.0f : 0.0f);

    GR::CBGlass gcb{};
    gcb.invVP     = m_glassInvVP;
    gcb.refrScale = m_gRefrScale;
    gcb.refrMix   = m_gRefrMix;
    gcb.refrTint  = m_gRefrTint;
    gcb.fresTint  = m_gFresTint;
    gcb.fresnel   = m_gFresnel;
    gcb.emisScale = m_gEmisScale;

    m_ctx->RSSetState(m_rs.Get());
    m_ctx->IASetInputLayout(m_layoutTbn.Get());
    m_ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    m_ctx->VSSetShader(m_vsTbn.Get(), nullptr, 0);
    m_ctx->PSSetShader(m_psPbrGlass.Get(), nullptr, 0);
    m_ctx->VSSetConstantBuffers(0, 1, m_cbPbr.GetAddressOf());
    BindClip();
    m_ctx->PSSetConstantBuffers(0, 1, m_cbPbr.GetAddressOf());
    m_ctx->PSSetConstantBuffers(1, 1, m_cbGlass.GetAddressOf());
    // t0..t4 identical to the TBN PBR pass; t5 = pre-crystal background copy;
    // E4 night30: t6 = shadow map (SHADOW CB rides b2, sampler s2 - b1/s1 are
    // the night29 glass pair, so there is no slot clash).
    ID3D11ShaderResourceView* srvs[7] = { baseSrv, emissiveSrv, roughnessSrv, metallicSrv,
                                          normalSrv, m_glassSrv.Get(), shadowSrv };
    m_ctx->PSSetShaderResources(0, 7, srvs);
    m_ctx->PSSetSamplers(0, 1, m_sampler.GetAddressOf());
    m_ctx->PSSetSamplers(1, 1, m_samplerClamp.GetAddressOf());
    ID3D11SamplerState* smp2 = shadowCmp;
    m_ctx->PSSetSamplers(2, 1, &smp2);
    ID3D11Buffer* cbShadow = shadowCb ? shadowCb : ShadowRenderer::Get().CbShadow();
    if (cbShadow != nullptr) m_ctx->PSSetConstantBuffers(2, 1, &cbShadow);
    // E4 night30c (dev --native-ibl): glass uses t7 + s3 + b3 (its t5/t6, s1/s2,
    // b1/b2 are the night29 glass + shadow pair, so no slot clash).
    ID3D11ShaderResourceView* envSrv = EnvironmentIBL::Get().Srv();
    if (envSrv != nullptr) m_ctx->PSSetShaderResources(7, 1, &envSrv);
    ID3D11SamplerState* envSmp = EnvironmentIBL::Get().Sampler();
    if (envSmp != nullptr) m_ctx->PSSetSamplers(3, 1, &envSmp);
    ID3D11Buffer* iblCb = EnvironmentIBL::Get().Cb();
    if (iblCb != nullptr) m_ctx->PSSetConstantBuffers(3, 1, &iblCb);

    D3D11_MAPPED_SUBRESOURCE mp{};
    if (FAILED(m_ctx->Map(m_cbPbr.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mp))) return false;
    memcpy(mp.pData, &cb, sizeof(GR::CBDataPbr));
    m_ctx->Unmap(m_cbPbr.Get(), 0);
    if (FAILED(m_ctx->Map(m_cbGlass.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mp))) return false;
    memcpy(mp.pData, &gcb, sizeof(GR::CBGlass));
    m_ctx->Unmap(m_cbGlass.Get(), 0);

    UINT stride = (UINT)sizeof(GameMeshVert), offset = 0;
    m_ctx->IASetVertexBuffers(0, 1, md.vb.GetAddressOf(), &stride, &offset);
    m_ctx->IASetIndexBuffer(md.ib.Get(), DXGI_FORMAT_R32_UINT, 0);
    m_ctx->DrawIndexed(md.indexCount, 0, 0);
    return true;
}

// E4 night30 (dev flag --native-shadow): depth-only static draw. kVsCode reads
// mvp = model * lightViewProj only; OM state (DSV/DS/VP) is bound by
// ShadowRenderer::BeginPass and restored by the normal pass afterwards.
void GameRender::SetClipAbove(const float* height)
{
    if (m_ctx == nullptr || m_cbClip == nullptr) return;
    // distance = height - y, negative (cut) above the plane
    const XMFLOAT4 plane = height ? XMFLOAT4(0.0f, -1.0f, 0.0f, *height) : XMFLOAT4(0.0f, 0.0f, 0.0f, 0.0f);
    m_ctx->UpdateSubresource(m_cbClip.Get(), 0, nullptr, &plane, 0, 0);
}

void GameRender::BindClip()
{
    m_ctx->VSSetConstantBuffers(4, 1, m_cbClip.GetAddressOf());
}

void GameRender::DrawDepth(unsigned handle, const DirectX::XMMATRIX& model,
                           const DirectX::XMMATRIX& lightViewProj)
{
    if (!m_ready || m_psDepth == nullptr || handle == 0 || handle >= m_meshes.size()) return;
    MeshData& md = m_meshes[handle];

    GR::CBData cb{};
    XMStoreFloat4x4(&cb.mvp, XMMatrixTranspose(model * lightViewProj));
    XMStoreFloat4x4(&cb.model, XMMatrixTranspose(model));    // the clip plane needs the world position

    m_ctx->RSSetState(m_rs.Get());
    m_ctx->IASetInputLayout(m_layout.Get());
    m_ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    m_ctx->VSSetShader(m_vs.Get(), nullptr, 0);
    m_ctx->PSSetShader(m_psDepth.Get(), nullptr, 0);
    m_ctx->VSSetConstantBuffers(0, 1, m_cb.GetAddressOf());
    BindClip();

    D3D11_MAPPED_SUBRESOURCE mp{};
    if (FAILED(m_ctx->Map(m_cb.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mp))) return;
    memcpy(mp.pData, &cb, sizeof(GR::CBData));
    m_ctx->Unmap(m_cb.Get(), 0);

    UINT stride = (UINT)sizeof(GameMeshVert), offset = 0;
    m_ctx->IASetVertexBuffers(0, 1, md.vb.GetAddressOf(), &stride, &offset);
    m_ctx->IASetIndexBuffer(md.ib.Get(), DXGI_FORMAT_R32_UINT, 0);
    m_ctx->DrawIndexed(md.indexCount, 0, 0);
}

void GameRender::DrawScene(const std::vector<GameSceneObject>& objects,
                           const DirectX::XMMATRIX& view, const DirectX::XMMATRIX& proj)
{
    for (size_t i = 0; i < objects.size(); ++i) {
        const GameSceneObject& o = objects[i];
        if (!o.visible) continue;
        if (o.kind == EObjectKind::Skinned) {
            if (o.skinHandle == 0) continue;
            // Palette comes from the object's AnimationController (bind pose if none).
            static const std::vector<XMFLOAT4X4> kEmpty;
            const std::vector<XMFLOAT4X4>& pal = (o.anim != nullptr) ? o.anim->Palette() : kEmpty;
            SkinnedRenderer::Get().Draw(o.skinHandle, pal, o.transform.BuildMatrix(), o.color, view, proj);
        } else {
            if (o.meshHandle == 0) continue;
            Draw(o.meshHandle, o.WorldMatrix(), o.color, view, proj);
        }
    }
}
