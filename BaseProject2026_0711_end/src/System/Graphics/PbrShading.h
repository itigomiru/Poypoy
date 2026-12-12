#pragma once

// Shared PBR settings + HLSL fragment library for the native DX11 renderer.
// Both the static-mesh PBR shaders (GameRender) and the skinned-mesh PBR
// shader (SkinnedRenderer) build their PS bodies from FragLib() so the BRDF
// math is managed in exactly one place. The main() functions differ (different
// vertex inputs / texture slots), but every lighting term is identical.
#include <windows.h>
#include <cwchar>
#include <cstdlib>

namespace PbrShading {

// Unified light/material defaults. Phase2 raised ambient 0.35 -> 0.55: at
// 0.35 the PBR floor nearly crushes to black (meanLum ~55 vs Lambert ~104);
// 0.55 lands ~72 with the least black-clipping and no white clipping.
inline constexpr float kDefaultAmb   = 0.55f;
inline constexpr float kDefaultLight = 4.0f;
inline constexpr float kDefaultRough = 0.35f;
inline constexpr float kDefaultMetal = 0.0f;

inline float FlagFloat(const wchar_t* name, float def)
{
  const wchar_t* cl = GetCommandLineW();
  const wchar_t* p  = cl ? wcsstr(cl, name) : nullptr;
  return (p != nullptr) ? static_cast<float>(_wtof(p + wcslen(name))) : def;
}

inline bool FlagPresent(const wchar_t* name)
{
  const wchar_t* cl = GetCommandLineW();
  return cl != nullptr && wcsstr(cl, name) != nullptr;
}

// Shared CLI flag names (single source; NativeModelRegistry and
// NativeSkinnedRegistry resolve the same values so static and skinned PBR
// always shade under identical light settings).
inline constexpr const wchar_t* kFlagAmb   = L"--native-pbr-amb=";
inline constexpr const wchar_t* kFlagLight = L"--native-pbr-light=";
inline constexpr const wchar_t* kFlagRough = L"--native-pbr-rough=";
inline constexpr const wchar_t* kFlagMetal = L"--native-pbr-metal=";

// E4 night30c (dev flags): image-based lighting. --native-ibl turns environment
// lighting on (default OFF => byte-identical PBR); --ibl-intensity= scales the
// IBL energy; --ibl-amb= scales the scalar ambient when IBL is on (avoids the
// double-add of a flat ambient plus an environment diffuse).
inline constexpr const wchar_t* kFlagIbl          = L"--native-ibl";
inline constexpr const wchar_t* kFlagIblIntensity = L"--ibl-intensity=";
inline constexpr const wchar_t* kFlagIblAmb       = L"--ibl-amb=";

// PBR is the default draw path for BOTH native static and native skinned
// meshes. --no-native-pbr (single global opt-out) reverts BOTH to their
// legacy Lambert paths. It never affects the native draw substrate itself:
// use --no-native-models / --no-native-skinned for that. --native-pbr and
// --native-skin-pbr remain accepted as (redundant) no-ops for back-compat,
// and never override --no-native-pbr.
inline constexpr const wchar_t* kFlagNoPbr = L"--no-native-pbr";

inline bool PbrDefaultEnabled()
{
  return !FlagPresent(kFlagNoPbr);
}

// HLSL BRDF library. Must be emitted AFTER the cbuffer/texture/sampler
// declarations of each PS. The material layout is shared:
//   material = (roughness, metallic, ambient, lightIntensity)
// NOTE: D_GGX/V_Smith/FSchlick below are byte-identical to the original
// GameRender static PBR PS (E2), including the height-correlated Smith form
// and the rough clamp in main() - the skinned pass must stay math-identical.
inline const char* FragLib()
{
  return
    "static const float PI = 3.14159265;\n"
    "float D_GGX(float NdotH,float r){ float a=r*r; float a2=a*a; float d=NdotH*NdotH*(a2-1.0)+1.0; d=PI*d*d; return a2/max(d,1e-5); }\n"
    "float V_Smith(float NdotV,float NdotL,float r){ float a=r*r; float ggxl=NdotV*sqrt(NdotL*NdotL*(a*a-1.0)+1.0); float ggxv=NdotL*sqrt(NdotV*NdotV*(a*a-1.0)+1.0); return 0.5/max(ggxl+ggxv+1e-5,1e-5); }\n"
    "float3 FSchlick(float3 F0,float u){ return F0+(1.0-F0)*pow(1.0-u,5.0); }\n"
    // Direct shading term, identical to the static passes:
    //   (diffuse/PI + spec) * NdotL * lightI + base * amb
    // E4 night30: the shadowed variant multiplies ONLY the direct light term
    // by the shadow factor (ambient and emissive stay untouched, per design).
    // The original 8-arg signature delegates with shadow=1.0, so every PS
    // that does not opt into shadows compiles to the exact previous math.
    "float3 PbrShadeDirectS(float3 N,float3 V,float3 L,float3 baseCol,float rough,float metal,float amb,float lightI,float shadow){ float3 H=normalize(L+V); float3 F0=lerp(0.04,baseCol,metal); float3 diffuse=baseCol*(1.0-metal); float NdotL=max(dot(N,L),0.0); float NdotV=max(dot(N,V),0.001); float NdotH=max(dot(N,H),0.0); float VdotH=max(dot(V,H),0.0); float3 F=FSchlick(F0,VdotH); float3 spec=F*D_GGX(NdotH,rough)*V_Smith(NdotV,NdotL,rough); return (diffuse/PI+spec)*NdotL*lightI*shadow+baseCol*amb; }\n"
    "float3 PbrShadeDirect(float3 N,float3 V,float3 L,float3 baseCol,float rough,float metal,float amb,float lightI){ return PbrShadeDirectS(N,V,L,baseCol,rough,metal,amb,lightI,1.0); }\n"
    // E4 night30 shadow helpers: 3x3 PCF over a D32 map through a comparison
    // sampler (SampleCmpLevelZero). `texel` = 1/mapSize. Receivers compute
    // uvs/zc from the SHADOW cbuffer's lightVP themselves. Parameter typed
    // Texture2D<float> to match the tShadow declarations (no implicit
    // element-type conversion exists in HLSL).
    "float ShadowVis(Texture2D<float> shadowMap,SamplerComparisonState cmp,float2 uvs,float zc,float bias,float texel){ float vis=0.0; for(int y=-1;y<=1;++y){ for(int x=-1;x<=1;++x){ vis += shadowMap.SampleCmpLevelZero(cmp, uvs+float2(x,y)*texel, zc+bias); } } return 1.0 - vis*(1.0/9.0); }\n"
    // E4 night30c IBL combine: diffuse (albedo & metallic aware) + specular
    // (Fresnel through the shared FSchlick/F0). The caller samples the env
    // cube-map (diffuse at N, specular at reflect(-V,N) by roughness mip) and
    // passes the two radiance colours in; this keeps the BRDF math shared.
    "float3 IblCombine(float3 N,float3 V,float3 baseCol,float metal,float3 diffCol,float3 specCol,float intensity){ float3 F0=lerp(0.04,baseCol,metal); float3 F=FSchlick(F0,max(dot(N,V),0.001)); float3 diff=diffCol*baseCol*(1.0-metal); return (diff+specCol*F)*intensity; }\n";
}

// E4 night30c (dev flag --native-ibl): shared IBL tail injected into every PBR
// PS body AFTER the shadow tail. Computes the scaled ambient (ambEff) and the
// IBL contribution (ibl), both flag-gated: with the IBL CB flag off, ambEff ==
// material.z and ibl == 0, so the caller's shade line reduces to the exact old
// math (byte-identical). Requires the caller to have declared tEnv (TextureCube)
// + sEnv (SamplerState) + the IBL cbuffer fields; the register numbers differ
// per path (static/skinned t6/s2/b2, glass t7/s3/b3). N/V/baseCol/rough/metal
// must already be in scope when this is spliced in.
inline const char* IblTail()
{
  return
    "  float ambEff = material.z * iblAmbScale;\n"
    "  float3 ibl = float3(0.0,0.0,0.0);\n"
    "  if(iblOn > 0.5) {\n"
    "    float3 R = reflect(-V, N);\n"
    "    float3 specCol = tEnv.SampleLevel(sEnv, R, rough * envMipMax).rgb;\n"
    "    float3 diffCol = tEnv.SampleLevel(sEnv, N, max(envMipMax - 2.0, 0.0)).rgb;\n"
    "    ibl = IblCombine(N, V, baseCol, metal, diffCol, specCol, iblIntensity);\n"
    "  }\n";
}

}  // namespace PbrShading
