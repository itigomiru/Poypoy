//---------------------------------------------------------------------------
//! @file   EnvironmentIBL.cpp
//! @brief  Stage4 E4 night30c: procedural sky IBL owner (see EnvironmentIBL.h).
//!         ASCII only. The sky is a Y-down world gradient (zenith/horizon/ground)
//!         plus a sun disc at the shading light direction normalize(0.35,-1,-0.4),
//!         so the environment agrees with the direct light. The full mip chain is
//!         precomputed on the CPU (box downsample per face) and handed to
//!         CreateTexture2D as a mip-major InitialData array (index = mip*6 + face),
//!         which sidesteps both the cubemap face-upload and the short-InitialData
//!         pitfalls; GenerateMips is therefore not needed.
//---------------------------------------------------------------------------
#include "System/Graphics/EnvironmentIBL.h"
#include "System/Graphics/PbrShading.h"

#include <vector>
#include <cmath>
#include <cstdarg>
#include <cstdio>

namespace {

//! @brief --dx11-logs gated diagnostic (append, ASCII), mirroring the other
//!        native-pass logs so normal runs create no files.
void logIbl(const char* fmt, ...)
{
    static FILE* f = nullptr;
    static const bool g_log = [] {
        const wchar_t* cl = GetCommandLineW();
        return cl != nullptr && wcsstr(cl, L"--dx11-logs") != nullptr;
    }();
    if (!g_log) return;
    if (f == nullptr) { if (fopen_s(&f, "e4_ibl.log", "at") != 0) return; }
    va_list ap; va_start(ap, fmt); vfprintf(f, fmt, ap); va_end(ap); fflush(f);
}

constexpr int         kFaceSize  = 64;                      // per-face mip0 (power of two)
// Phase2 FIX: UNORM cubemap. The FLOAT (R16G16B16A16) cubemap triggers an
// NVIDIA driver Access Violation (nvwgf2umx.dll + 0x1546799) when sampled via
// SampleLevel (isolated by clamping the radiance, still crashed 3/24) while
// UNORM with the same clamped radiance crashed 0/40. So the FLOAT cubemap
// format is the trigger, not the HDR values. UNORM is crash-free.
constexpr DXGI_FORMAT kCubeFmt   = DXGI_FORMAT_R8G8B8A8_UNORM;
constexpr int         kBytesPx   = 4;                       // RGBA8 bytes

//! Standard D3D11 cube face direction for texel (u,v) in [-1,1]. Y-down world:
//! up is -Y, so the +Y face looks DOWN and the -Y face looks UP (the sky shader
//! compensates with upness = -dy). Face order matches the cube array (0..5).
void FaceDir(int face, float u, float v, float& dx, float& dy, float& dz) {
    switch (face) {
    case 0:  dx =  1.0f; dy = -v;     dz = -u;    break;   // +X
    case 1:  dx = -1.0f; dy = -v;     dz =  u;    break;   // -X
    case 2:  dx =  u;    dy =  1.0f;  dz =  v;    break;   // +Y (looks down)
    case 3:  dx =  u;    dy = -1.0f;  dz = -v;    break;   // -Y (looks up / zenith)
    case 4:  dx =  u;    dy = -v;     dz =  1.0f; break;   // +Z
    default: dx = -u;    dy = -v;     dz = -1.0f; break;   // -Z
    }
}

//! Sky radiance for a unit direction. Tunable constants live here (Phase 4).
void SkyColor(float dx, float dy, float dz, float& r, float& g, float& b) {
    const float upness = -dy;                       // 1 zenith, 0 horizon, -1 nadir
    const float zenith[3]  = { 0.16f, 0.32f, 0.56f };
    const float horizon[3] = { 0.54f, 0.62f, 0.72f };
    const float ground[3]  = { 0.06f, 0.07f, 0.09f };
    float t;
    if (upness >= 0.0f) {
        t = upness > 1.0f ? 1.0f : upness;
        r = horizon[0] + (zenith[0]  - horizon[0]) * t;
        g = horizon[1] + (zenith[1]  - horizon[1]) * t;
        b = horizon[2] + (zenith[2]  - horizon[2]) * t;
    } else {
        t = -upness > 1.0f ? 1.0f : -upness;
        r = horizon[0] + (ground[0]  - horizon[0]) * t;
        g = horizon[1] + (ground[1]  - horizon[1]) * t;
        b = horizon[2] + (ground[2]  - horizon[2]) * t;
    }
    // Sun at the shading light direction (matches every native pass).
    const float sl = std::sqrt(0.35f*0.35f + 1.0f + 0.4f*0.4f);
    const float sx = 0.35f / sl, sy = -1.0f / sl, sz = -0.4f / sl;
    const float sd = dx*sx + dy*sy + dz*sz;
    if (sd > 0.0f) {
        const float glow = std::pow(sd, 16.0f) * 0.30f;    // soft halo
        const float core = std::pow(sd, 400.0f) * 4.0f;    // sun disc (kept modest: no tonemap pass)
        r += (glow + core) * 1.00f;
        g += (glow + core) * 0.95f;
        b += (glow + core) * 0.85f;
    }
    // UNORM fix: cap radiance to [0,1] before the mip downsample and the RGBA8
    // byte conversion. The FLOAT sun peak was 4.0; UNORM cannot store it, so the
    // sun is clipped here (this is the HDR-energy loss UNORM trades for stability).
    r = r < 0.0f ? 0.0f : (r > 1.0f ? 1.0f : r);
    g = g < 0.0f ? 0.0f : (g > 1.0f ? 1.0f : g);
    b = b < 0.0f ? 0.0f : (b > 1.0f ? 1.0f : b);
}

} // namespace

EnvironmentIBL& EnvironmentIBL::Get()
{
    static EnvironmentIBL s_inst;
    return s_inst;
}

void EnvironmentIBL::BuildSky(ID3D11Device* device)
{
    int numMips = 1;
    { int s = kFaceSize; while (s > 1) { s >>= 1; ++numMips; } }
    envMipMax_ = static_cast<float>(numMips - 1);
    logIbl("IBL sky: build start face=%d numMips=%d envMipMax=%.1f\n", kFaceSize, numMips, envMipMax_);

    // mip0 per face, then a per-face box-downsample chain.
    std::vector<std::vector<std::vector<float>>> mips(6, std::vector<std::vector<float>>(numMips));
    for (int f = 0; f < 6; ++f) {
        mips[f][0].resize(kFaceSize * kFaceSize * 4);
        for (int y = 0; y < kFaceSize; ++y) {
            for (int x = 0; x < kFaceSize; ++x) {
                const float u = (x + 0.5f) / kFaceSize * 2.0f - 1.0f;
                const float v = (y + 0.5f) / kFaceSize * 2.0f - 1.0f;
                float dx, dy, dz;
                FaceDir(f, u, v, dx, dy, dz);
                const float inv = 1.0f / std::sqrt(dx*dx + dy*dy + dz*dz);
                float r, g, b;
                SkyColor(dx*inv, dy*inv, dz*inv, r, g, b);
                float* px = &mips[f][0][(size_t)(y * kFaceSize + x) * 4];
                px[0] = r; px[1] = g; px[2] = b; px[3] = 1.0f;
            }
        }
    }
    for (int m = 1; m < numMips; ++m) {
        const int pw = kFaceSize >> (m - 1);   // previous face width
        const int cw = kFaceSize >> m;         // current face width
        for (int f = 0; f < 6; ++f) {
            mips[f][m].resize((size_t)cw * cw * 4);
            for (int y = 0; y < cw; ++y) {
                for (int x = 0; x < cw; ++x) {
                    const float* p0 = &mips[f][m-1][(size_t)((y*2)   * pw + (x*2))   * 4];
                    const float* p1 = &mips[f][m-1][(size_t)((y*2)   * pw + (x*2+1)) * 4];
                    const float* p2 = &mips[f][m-1][(size_t)((y*2+1) * pw + (x*2))   * 4];
                    const float* p3 = &mips[f][m-1][(size_t)((y*2+1) * pw + (x*2+1)) * 4];
                    float* px = &mips[f][m][(size_t)(y * cw + x) * 4];
                    px[0] = (p0[0]+p1[0]+p2[0]+p3[0]) * 0.25f;
                    px[1] = (p0[1]+p1[1]+p2[1]+p3[1]) * 0.25f;
                    px[2] = (p0[2]+p1[2]+p2[2]+p3[2]) * 0.25f;
                    px[3] = 1.0f;
                }
            }
        }
    }

    D3D11_TEXTURE2D_DESC td{};
    td.Width  = kFaceSize;
    td.Height = kFaceSize;
    td.MipLevels = numMips;
    td.ArraySize = 6;
    td.Format = kCubeFmt;
    td.SampleDesc.Count = 1;
    td.SampleDesc.Quality = 0;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    td.CPUAccessFlags = 0;
    td.MiscFlags = D3D11_RESOURCE_MISC_TEXTURECUBE;

    // Mip-major InitialData: index = mip*6 + face (all faces of mip0 first, ...).
    // UNORM (R8G8B8A8) InitialData expects 4-byte texels, so the float radiance
    // is converted to RGBA8 bytes (clamped 0..1) per face-mip.
    auto toByte = [](float v) -> unsigned char {
        if (v <= 0.0f) return 0;
        if (v >= 1.0f) return 255;
        return (unsigned char)(v * 255.0f + 0.5f);
    };
    std::vector<std::vector<unsigned char>> byteData((size_t)numMips * 6);
    for (int m = 0; m < numMips; ++m) {
        const int w = kFaceSize >> m;
        for (int f = 0; f < 6; ++f) {
            byteData[(size_t)m * 6 + f].resize((size_t)w * w * 4);
            const std::vector<float>& src = mips[f][m];
            for (size_t i = 0; i < (size_t)w * w; ++i) {
                unsigned char* dst = &byteData[(size_t)m * 6 + f][i * 4];
                dst[0] = toByte(src[i * 4 + 0]);
                dst[1] = toByte(src[i * 4 + 1]);
                dst[2] = toByte(src[i * 4 + 2]);
                dst[3] = 255;
            }
        }
    }
    std::vector<D3D11_SUBRESOURCE_DATA> initData((size_t)numMips * 6);
    for (int m = 0; m < numMips; ++m) {
        const int w = kFaceSize >> m;
        for (int f = 0; f < 6; ++f) {
            initData[(size_t)m * 6 + f].pSysMem = byteData[(size_t)m * 6 + f].data();
            initData[(size_t)m * 6 + f].SysMemPitch = (UINT)(w * kBytesPx);
            initData[(size_t)m * 6 + f].SysMemSlicePitch = (UINT)(w * w * kBytesPx);
        }
    }
    logIbl("IBL sky: cpu mip data ready, calling CreateTexture2D\n");
    HRESULT hrTex = device->CreateTexture2D(&td, initData.data(), &cube_);
    logIbl("IBL sky: CreateTexture2D hr=0x%08X cube=%p\n", (unsigned)hrTex, (void*)cube_.Get());
    if (FAILED(hrTex)) {
        cube_ = nullptr; srv_ = nullptr; envMipMax_ = 0.0f; return;
    }

    D3D11_SHADER_RESOURCE_VIEW_DESC sd{};
    sd.Format = kCubeFmt;
    sd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURECUBE;
    sd.Texture2D.MostDetailedMip = 0;
    sd.Texture2D.MipLevels = static_cast<UINT>(numMips);   // full chain (exact count; avoids the int->UINT -1 C4245)
    HRESULT hrSrv = device->CreateShaderResourceView(cube_.Get(), &sd, &srv_);
    logIbl("IBL sky: CreateShaderResourceView hr=0x%08X srv=%p\n", (unsigned)hrSrv, (void*)srv_.Get());
    if (FAILED(hrSrv)) {
        srv_ = nullptr; cube_ = nullptr; envMipMax_ = 0.0f; return;
    }

    D3D11_SAMPLER_DESC smd{};
    smd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    smd.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
    smd.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
    smd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    smd.MipLODBias = 0.0f;
    smd.MaxAnisotropy = 1;
    smd.ComparisonFunc = D3D11_COMPARISON_ALWAYS;
    smd.MinLOD = 0.0f;
    smd.MaxLOD = static_cast<float>(numMips);
    HRESULT hrSmp = device->CreateSamplerState(&smd, &smp_);
    logIbl("IBL sky: CreateSamplerState hr=0x%08X smp=%p (BuildSky done)\n", (unsigned)hrSmp, (void*)smp_.Get());
    if (FAILED(hrSmp)) {
        smp_ = nullptr; srv_ = nullptr; cube_ = nullptr; envMipMax_ = 0.0f;
    }
}

void EnvironmentIBL::Init(ID3D11Device* device, ID3D11DeviceContext* ctx)
{
    logIbl("IBL Init: entered device=%p cb_=%p\n", (void*)device, (void*)cb_.Get());
    if (device == nullptr || cb_ != nullptr) return;   // already initialized
    device_ = device;
    ctx_    = ctx;

    const bool iblOn = PbrShading::FlagPresent(PbrShading::kFlagIbl) &&
                       PbrShading::PbrDefaultEnabled();
    const float intensity = PbrShading::FlagFloat(PbrShading::kFlagIblIntensity, 0.85f);
    const float ambScale  = PbrShading::FlagFloat(PbrShading::kFlagIblAmb, 0.45f);
    logIbl("IBL Init: iblOn=%d intensity=%.2f ambScale=%.2f\n", (int)iblOn, intensity, ambScale);

    if (iblOn) BuildSky(device);   // sets envMipMax_, builds cube_/srv_/smp_
    logIbl("IBL Init: post-BuildSky srv=%p envMipMax=%.1f\n", (void*)srv_.Get(), envMipMax_);

    // The sky build must succeed for IBL to be active: a null SRV with flag=1
    // would make the PS sample an unbound cube-map. If BuildSky failed, force
    // the whole IBL off (flag=0, ambScale=1) so the math stays byte-identical.
    const bool iblActive = iblOn && srv_ != nullptr;
    IblCB cb{};
    cb.iblOn        = iblActive ? 1.0f : 0.0f;
    cb.iblIntensity = iblActive ? intensity : 1.0f;
    cb.iblAmbScale  = iblActive ? ambScale  : 1.0f;
    cb.envMipMax    = envMipMax_;

    D3D11_BUFFER_DESC bd{};
    bd.ByteWidth = sizeof(IblCB);
    bd.Usage = D3D11_USAGE_DEFAULT;
    bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    bd.CPUAccessFlags = 0;
    D3D11_SUBRESOURCE_DATA sd{ &cb, sizeof(IblCB), 0 };
    if (FAILED(device->CreateBuffer(&bd, &sd, &cb_))) cb_ = nullptr;
    logIbl("IBL Init: DONE active=%d cb=%p envMipMax=%.1f\n", (int)iblActive, (void*)cb_.Get(), envMipMax_);
}

void EnvironmentIBL::Shutdown()
{
    srv_ = nullptr;
    cube_ = nullptr;
    smp_ = nullptr;
    cb_ = nullptr;
    device_ = nullptr;
    ctx_ = nullptr;
    envMipMax_ = 0.0f;
}