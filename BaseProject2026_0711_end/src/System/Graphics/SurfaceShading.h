//---------------------------------------------------------------------------
//! @file   SurfaceShading.h
//! @brief  Procedural surface looks for the static PBR pass (HLSL library).
//!         ASCII only. The style travels in eyePos.w; Default changes nothing.
//---------------------------------------------------------------------------
#pragma once

namespace SurfaceShading {

//! Surface look of a static mesh.
enum class Style : unsigned {
    Default,    //!< textures as they are
    Crystal,    //!< cut gem: real facets, broken planes seen inside, no painted lines
    Ground,     //!< lunar soil: craters, bumps and grain on top of the texture
};

//! Returns to the plain textured look, for comparison.
inline constexpr const wchar_t* kFlagNoSurface = L"--no-native-surface";

//! HLSL functions. Emit after PbrShading::FragLib().
inline const char* Lib()
{
    return
        "float3 SfHash3(float3 p){ p=frac(p*float3(0.1031,0.1030,0.0973)); p+=dot(p,p.yxz+33.33); return frac((p.xxy+p.yxx)*p.zyx); }\n"
        "float3 SfHash2(float2 p){ return SfHash3(float3(p,7.0)); }\n"
        // Random value of the nearest cell: flat shards without any border line.
        "float SfShard(float3 p){\n"
        "  float3 id=floor(p); float best=9.0; float value=0.0;\n"
        "  [unroll] for(int z=-1;z<=1;++z) [unroll] for(int y=-1;y<=1;++y) [unroll] for(int x=-1;x<=1;++x){\n"
        "    float3 cell=id+float3(x,y,z); float3 h=SfHash3(cell); float3 d=cell+h-p; float l=dot(d,d);\n"
        "    if(l<best){ best=l; value=frac(h.x*7.3+h.y*3.1); }\n"
        "  }\n"
        "  return value;\n"
        "}\n"
        "float SfNoise(float2 p){ float2 i=floor(p); float2 f=frac(p); f=f*f*(3.0-2.0*f);\n"
        "  float a=SfHash2(i).x; float b=SfHash2(i+float2(1,0)).x; float c=SfHash2(i+float2(0,1)).x; float d=SfHash2(i+float2(1,1)).x;\n"
        "  return lerp(lerp(a,b,f.x),lerp(c,d,f.x),f.y); }\n"
        "float SfFbm(float2 p){ float s=0.0; float a=0.5; [unroll] for(int i=0;i<4;++i){ s+=a*SfNoise(p); p=float2(p.x*1.6-p.y*1.2,p.x*1.2+p.y*1.6)+17.3; a*=0.5; } return s; }\n"
        // One crater at most per cell, kept inside it. Returns the height; `lift` is 1 on the rim, negative in the bowl.
        "float SfCrater(float2 p,float cell,float turn,float share,inout float lift){\n"
        "  float s=sin(turn); float c=cos(turn); p=float2(p.x*c-p.y*s,p.x*s+p.y*c)/cell+turn*5.0;\n"
        "  float2 id=floor(p); float3 h=SfHash2(id); float3 k=SfHash2(id+91.7);\n"
        "  if(k.x>share) return 0.0;\n"
        "  float r=lerp(0.10,0.30,h.z*h.z); float2 center=lerp(float2(r,r)*1.6,1.0-float2(r,r)*1.6,h.xy);\n"
        "  float d=length(frac(p)-center)/r; float bowl=min(d*d-1.0,0.0); float rim=exp(-pow((d-1.0)/0.22,2.0));\n"
        "  lift+=(bowl*0.6+rim*0.7)*lerp(0.5,1.0,k.y);\n"
        "  return (bowl*0.7+rim*0.35)*r*cell*0.30*lerp(0.5,1.0,k.y);\n"
        "}\n"
        "float SfGroundHeight(float2 p,float fine,out float lift){\n"
        "  lift=0.0; float h=SfCrater(p,88.0,0.4,0.55,lift)+SfCrater(p,37.0,1.3,0.55,lift)+SfCrater(p,13.0,2.2,0.5,lift);\n"
        "  float unused=0.0; h+=SfCrater(p,4.5,0.9,0.4,unused)*fine;\n"
        "  return h+SfFbm(p/16.0)*2.4+(SfNoise(p/1.7)*0.16+SfNoise(p/0.7)*0.07)*fine;\n"
        "}\n"
        // `footprint` = world size of one pixel; the finest shapes fade out before they flicker.
        "void SfGround(float3 wpos,float footprint,inout float3 N,inout float3 baseCol){\n"
        "  if(N.y<0.5) return;\n"
        "  float2 p=wpos.xz; float fine=1.0-smoothstep(0.35,1.4,footprint); float e=max(0.22,footprint);\n"
        "  float lift; float u; float h=SfGroundHeight(p,fine,lift);\n"
        "  float hx=SfGroundHeight(p+float2(e,0),fine,u); float hz=SfGroundHeight(p+float2(0,e),fine,u);\n"
        "  N=normalize(float3(N.x-(hx-h)/e,N.y,N.z-(hz-h)/e));\n"
        "  float grain=lerp(1.0,0.82+0.36*SfHash2(floor(p*5.0)).x,fine*0.6);\n"
        "  float tone=fxInfo.y*(0.72+0.5*SfFbm(p/42.0+3.0))*(1.0+0.30*lift)*grain;\n"
        "  baseCol=lerp(dot(baseCol,float3(0.3,0.6,0.1)).xxx,baseCol,0.5)*tone*lerp(float3(0.74,0.86,1.26),float3(0.98,1.0,1.08),saturate(0.5+0.5*lift));\n"
        "}\n"
        // m = model matrix (row vector). facetN = normal of the real triangle, facing the eye.
        "float3 SfCrystal(float3 wpos,float4x4 m,float3 facetN,float3 V,float3 L,float shadow,float lightI,float3 envSpec,float3 envDiff){\n"
        "  float3 ax=m[0].xyz; float3 ay=m[1].xyz; float3 az=m[2].xyz; ax/=max(length(ax),1e-5); ay/=max(length(ay),1e-5); az/=max(length(az),1e-5);\n"
        "  float3 q=wpos-m[3].xyz; float3 T=refract(-V,facetN,0.70);\n"
        "  float3 p=float3(dot(q,ax),dot(q,ay),dot(q,az)); float3 t=float3(dot(T,ax),dot(T,ay),dot(T,az));\n"
        // One random brightness per real facet, then two faint broken planes deep inside.
        "  float3 fn=float3(dot(facetN,ax),dot(facetN,ay),dot(facetN,az)); float cut=SfHash3(floor(fn*9.0+0.5)+3.0).x;\n"
        "  float near=SfShard((p+t*2.5)*float3(1.0,0.55,1.0)/6.5+11.0); float far=SfShard((p+t*7.0)*float3(1.0,0.55,1.0)/9.0+37.0);\n"
        "  float inner=cut*0.50+near*0.22+far*0.28;\n"
        "  float3 body=lerp(float3(0.004,0.045,0.16),float3(0.04,0.30,0.48),smoothstep(0.15,0.85,inner));\n"
        "  body+=float3(0.25,0.75,0.95)*pow(cut,5.0)*0.35+float3(0.22,0.20,0.75)*pow(far,4.0)*0.18;\n"
        "  float NdotL=saturate(dot(facetN,L)); float NdotV=saturate(dot(facetN,V)); float3 H=normalize(L+V);\n"
        "  float through=pow(saturate(dot(T,L)*0.5+0.5),2.0);\n"
        "  float3 c=body*(0.40+envDiff*0.5+(NdotL*0.75+through*0.9)*lerp(0.35,1.0,shadow));\n"
        "  float F=0.05+0.95*pow(1.0-NdotV,4.0);\n"
        "  float spec=min(D_GGX(saturate(dot(facetN,H)),0.22)*V_Smith(max(NdotV,0.001),NdotL,0.22)*NdotL*lightI,6.0)*shadow;\n"
        "  return c+envSpec*F*0.9+float3(0.10,0.55,0.75)*pow(1.0-NdotV,3.0)*0.35+spec*(0.06+0.94*pow(1.0-saturate(dot(V,H)),5.0));\n"
        "}\n";
}

}    // namespace SurfaceShading
