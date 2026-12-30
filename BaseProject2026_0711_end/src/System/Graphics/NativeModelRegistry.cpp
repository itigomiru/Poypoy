//---------------------------------------------------------------------------
//! @file   NativeModelRegistry.cpp
//! @brief  Stage4 E4 implementation. ASCII-only.
//!         E0 rule mirrors DebugDraw3D/Tonemap: DxLib::RenderVertex() ->
//!         own OM state -> GameRender draws -> RefreshDxLibDirect3DSetting().
//!         Meshes are GameRender::LoadMesh on the .fbx sibling of the .mv1.
//!         Size/position fit is computed once at registration from the MV1
//!         reference mesh so the native geometry lands where the DxLib mesh
//!         does (asset calibration, RENDER_NOTES.md gate).
//!         Shading is the current GameRender Lambert+rim (planned stage 1);
//!         MV1-internal textures are NOT reproduced yet - geometry/occlusion
//!         agreement is the E4-A acceptance criterion.
//---------------------------------------------------------------------------
#include "System/Graphics/NativeModelRegistry.h"

#include "System/Graphics/GameRender.h"
#include "System/Graphics/Render.h"
#include "System/Graphics/Texture.h"
#include "System/Graphics/NativeSkinnedRegistry.h"
#include "System/Graphics/NativeEffects.h"
#include "System/Graphics/NativeTextureCache.h"
#include "System/Graphics/PbrShading.h"
#include "System/Graphics/ShadowRenderer.h"
#include "System/Component/ComponentCamera.h"


#include <DirectXCollision.h>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include <cstring>
#include <cmath>
#include <cstdio>
#include <cstdarg>
#include <algorithm>

#include "System/Graphics/FbxSceneFile.h"
#include <assimp/Importer.hpp>
#include <assimp/scene.h>
#include <assimp/postprocess.h>


using Microsoft::WRL::ComPtr;
using namespace DirectX;

namespace NativeModelRegistry {

namespace {

// Stage4 promotion: native DX11 static-mesh pass is now the DEFAULT draw path.
// DxLib stays the substrate (device/window/present/collision). Opt out with
// --no-native-models to restore the legacy DxLib MV1 draw path.
bool g_flag = [] {
    const wchar_t* cl = GetCommandLineW();
    return cl == nullptr || wcsstr(cl, L"--no-native-models") == nullptr;
}();

// Dev verification log gate. Default OFF so normal game runs create no files;
// enable with --dx11-logs.
bool g_log = [] {
    const wchar_t* cl = GetCommandLineW();
    return cl != nullptr && wcsstr(cl, L"--dx11-logs") != nullptr;
}();

//! @brief Row-major engine matrix -> XMMATRIX (same pattern as DebugDraw3D).
XMMATRIX loadXM(const matrix& m)
{
    const XMFLOAT4X4& f = *reinterpret_cast<const XMFLOAT4X4*>(&m);
    return XMLoadFloat4x4(&f);
}

struct MeshEntry {
    unsigned handle = 0;
    XMMATRIX fit    = XMMatrixIdentity();
};

//! @brief Per-mesh material from the FBX material #0 (E4-B-B). Read from the
//!        asset only (diffuse/emissive/opacity); defaults are white opaque so
//!        meshes without an opacity key keep the opaque path (no blanket
//!        transparency). alpha < 1 routes the mesh to the transparent queue.
//!        E4-C: SRVs (from NativeTextureCache, process-lifetime) carry the
//!        asset's baseColor/emissive maps; nullptr = flat material fallback.
struct MatData {
    XMFLOAT4 base{ 1.0f, 1.0f, 1.0f, 1.0f };    // w = alpha (opacity)
    XMFLOAT4 emissive{ 0.0f, 0.0f, 0.0f, 1.0f };
    ID3D11ShaderResourceView* baseTex  = nullptr;
    ID3D11ShaderResourceView* emisTex  = nullptr;
    ID3D11ShaderResourceView* roughTex = nullptr;    // E4 Phase2 (nullable)
    ID3D11ShaderResourceView* metalTex = nullptr;    // E4 Phase2 (nullable)
    ID3D11ShaderResourceView* normalTex = nullptr;   // E4 night26 tangent-space normal map (nullable)
    float rough = 0.35f;    // PBR scalar used when roughTex == nullptr
    float metal = 0.00f;    // PBR scalar used when metalTex == nullptr
    SurfaceShading::Style style = SurfaceShading::Style::Default;
};
static const MatData g_matDefault;

//! @brief E4-D: per-material emissive intensity calibration (MV1 ground truth).
//!        MV1 crystal med=(86,124,147) p95=(117,146,168); raw HDR emissive
//!        1.498*map clips to (130,230,250) under the plain-copy blit (no tone
//!        curve, R16F->R8G8B8A8). Scale applied to emissive COLOR only; the
//!        color*map composition is unchanged. Table value * global
//!        --native-emis-scale (calibration override, default 1.0).
static const std::unordered_map<std::string, float> g_emissiveScaleByMaterial = {
    { "Crystal_1", 0.15f },    // calibrated vs MV1 screenshot (see e4d_* shots)
};
static float g_emisScaleGlobal = [] {
    const wchar_t* cl = GetCommandLineW();
    const wchar_t* p  = cl ? wcsstr(cl, L"--native-emis-scale=") : nullptr;
    return (p != nullptr) ? (float)_wtof(p + wcslen(L"--native-emis-scale=")) : 1.0f;
}();

// PBR promotion: PBR is now the DEFAULT sub-mode of the native models pass.
// Opt out with --no-native-pbr (also disables skinned PBR) to restore the
// existing Lambert path. --native-pbr is kept as a no-op for back-compat.
// Optional dielectric-fallback overrides used only when the FBX
// carries no rough/metal map or factor: --native-pbr-rough=, --native-pbr-metal=,
// --native-pbr-amb= (defaults from PbrShading.h, shared with skinned PBR).
static const bool  g_pbr           = g_flag && PbrShading::PbrDefaultEnabled();
static const bool  g_pbrRoughCli   = PbrShading::FlagPresent(PbrShading::kFlagRough);
static const bool  g_pbrMetalCli   = PbrShading::FlagPresent(PbrShading::kFlagMetal);
static const float g_pbrRoughDef   = PbrShading::FlagFloat(PbrShading::kFlagRough, PbrShading::kDefaultRough);
static const float g_pbrMetalDef   = PbrShading::FlagFloat(PbrShading::kFlagMetal, PbrShading::kDefaultMetal);
// Calibrated to keep diffuse readability vs the legacy Lambert floor (0.32+0.60*NdL).
// A stricter physical floor (e.g. --native-pbr-amb=0.15) gives a darker, more
// contrasted look. Phase2 (PBR unification): default raised 0.35 -> 0.55 after
// the 0.35/0.55/0.65 sweep - at 0.35 the floor texture nearly crushes to black
// (meanLum ~49 vs Lambert 105); 0.55 lands ~75 with no clipping and is the
// baseline for skinned PBR too. Explicit --native-pbr-amb= still overrides.
static const float g_pbrAmb        = PbrShading::FlagFloat(PbrShading::kFlagAmb,   PbrShading::kDefaultAmb);
// Direct-light irradiance. The --pbr-probe folded its light brightness into a
// Reinhard+gamma tonemap that is deliberately NOT ported to the HDR path, so the
// physically-normalized (/PI) diffuse needs an explicit irradiance scalar to land
// in the game's exposure. 4.0 ~= verified readable. Overridable:
static const float g_pbrLight      = PbrShading::FlagFloat(PbrShading::kFlagLight, PbrShading::kDefaultLight);
// E4 night26: tangent-space normal map presence is ON by default (uses the asset's
// Crystal_1_Normal.png when present). The verification-only flag --native-pbr-nonormal
// forces the flat-normal PBR path so the normal-map OFF/ON A/B can be captured with
// the SAME build; it never changes the default behaviour.
static const bool  g_pbrNormal     = [] {
    const wchar_t* cl = GetCommandLineW();
    return cl == nullptr || wcsstr(cl, L"--native-pbr-nonormal") == nullptr;
}();
// E4 night28 dev verification: --dev-trans-alpha=<0..1> forces the opacity of
// the transparent-test static materials (name contains "Crystal" = both
// Crystal.fbx and SmallCrystal.fbx use 'Crystal_1'). Skinned side applies it
// to Player1 characters (NativeSkinnedRegistry). Default OFF: absent = -1.
// Runtime-only override; never touches asset files or opaque defaults.
static const float g_devAlpha = PbrShading::FlagFloat(L"--dev-trans-alpha=", -1.0f);

// E4 night29 (dev flag): Crystal-only screen-space glass over the opaque PBR
// path. --native-crystal-glass enables it (default OFF = identical to before).
// Only mesh handles whose material #0 name contains "Crystal" (both Crystal
// .fbx and SmallCrystal.fbx share material 'Crystal_1'; recorded in
// loadMatData) use the glass variant. Shading constants live in GameRender,
// startup-tunable here: --glass-refr= / --glass-mix= / --glass-fres= /
// --glass-emis=. Glass draws AFTER all opaque geometry (so the refracted
// background copy holds the full opaque scene) and BEFORE the transparent
// queue, with the same depth-write/opaque-blend states as the opaque pass.
static const bool  g_glass      = g_flag && PbrShading::FlagPresent(L"--native-crystal-glass");
static const float g_glassRefr  = PbrShading::FlagFloat(L"--glass-refr=",  0.10f);
static const float g_glassMix   = PbrShading::FlagFloat(L"--glass-mix=",   0.65f);
static const float g_glassFres  = PbrShading::FlagFloat(L"--glass-fres=",  0.45f);
static const float g_glassEmis  = PbrShading::FlagFloat(L"--glass-emis=",  0.8f);
std::unordered_set<unsigned> g_glassHandles;   // handles with 'Crystal'-family material #0

// E4 night30 (dev flag): single directional shadow map. --native-shadow
// enables it (default OFF = identical rendering; receivers keep the exact
// pre-night30 math through the flag-gated SHADOW CB). One ortho map from the
// EXISTING light direction normalize(0.35,-1,-0.4) centered on the origin;
// casters = static opaque meshes + opaque skinned instances, receivers = the
// static/skinned PBR passes. Cascades/spot/point/contact shadows are out of
// scope; geometry outside the ortho extent draws unshadowed (documented).
static const bool    g_shadow       = g_flag && !PbrShading::FlagPresent(L"--no-native-shadow");   // --native-shadow = accepted no-op
static const float   g_shadowExtent = PbrShading::FlagFloat(L"--shadow-extent=", 150.0f);
// Depth bias (fraction of kShadowRange, moves the receiver TOWARD the light) plus
// an offset along the normal in world units; together they stop self-shadowing.
static const float   kShadowRange        = 600.0f;
// The map grows with the camera distance, in steps so that zooming does not make shadow edges crawl.
static const float   kShadowExtentStep   = 50.0f;
static const float   kShadowNormalOffset = 0.25f;
static const float   g_shadowBias   = PbrShading::FlagFloat(L"--shadow-bias=",  0.0004f);
static const unsigned g_shadowSize  = (unsigned)(PbrShading::FlagFloat(L"--shadow-size=", 4096.0f) + 0.5f);

std::unordered_map<std::string, MeshEntry> g_meshes;             // mv1 path -> entry
std::unordered_map<unsigned, XMMATRIX>     g_fits;               // handle   -> fit
std::unordered_map<unsigned, MatData>      g_mats;               // handle   -> material
std::unordered_map<unsigned, std::vector<unsigned>> g_parts;     // handle   -> other materials of the same file

std::unordered_map<unsigned, BoundingBox> g_bounds;              // handle   -> raw box of the whole file

struct DrawEntry {
    unsigned handle;
    XMMATRIX world;
    XMFLOAT3 outline{ 0.0f, 0.0f, 0.0f };    // linear RGB
    bool     outlined = false;
    float    clip     = 0.0f;     // world height, used when clipped
    bool     clipped  = false;
};

// Outline thickness in world units.
constexpr float OUTLINE_WIDTH = 0.8f;
std::vector<DrawEntry> g_draws;

ComPtr<ID3D11DepthStencilState> g_ds;
ComPtr<ID3D11BlendState>       g_bs;
ComPtr<ID3D11DepthStencilState> g_dsNoWrite;   // E4-B-B transparent queue
ComPtr<ID3D11BlendState>        g_bsAlpha;     // E4-B-B transparent queue
bool g_states_ready = false;
bool g_gr_inited    = false;

void regLog(const char* fmt, ...);


//! @brief Lazy one-time GameRender init on the shared DxLib device (E0 rule:
//!        borrowed, never created here). Needed before LoadMesh (m_ready).
void ensureGameRender()
{
    if(g_gr_inited || !g_flag)
        return;
    g_gr_inited = true;    // retry once is fine: failures also recorded in log
    ID3D11Device*        dev = GetD3DDevice();
    ID3D11DeviceContext* ctx = GetD3DDeviceContext();
    bool ok = (dev != nullptr && ctx != nullptr) && GameRender::Get().Init(dev, ctx);
    regLog("GameRender init=%d\n", (int)ok);
}

//! @brief Our own OM states for the pass (explicit, not inherited): opaque,
//!        depth test LESS_EQUAL + write TRUE so occlusion with MV1-drawn
//!        characters (drawn earlier into the same HDR + engine DSV) matches.
bool ensureStates(ID3D11Device* dev)
{
    if(g_states_ready)
        return true;

    D3D11_DEPTH_STENCIL_DESC dsd{};
    dsd.DepthEnable                  = TRUE;
    dsd.DepthWriteMask               = D3D11_DEPTH_WRITE_MASK_ALL;
    dsd.DepthFunc                    = D3D11_COMPARISON_LESS_EQUAL;
    dsd.StencilEnable                = FALSE;
    if(FAILED(dev->CreateDepthStencilState(&dsd, &g_ds)))
        return false;

    D3D11_BLEND_DESC bsd{};
    bsd.RenderTarget[0].BlendEnable           = FALSE;
    bsd.RenderTarget[0].SrcBlend              = D3D11_BLEND_ONE;
    bsd.RenderTarget[0].DestBlend             = D3D11_BLEND_ZERO;
    bsd.RenderTarget[0].BlendOp               = D3D11_BLEND_OP_ADD;
    bsd.RenderTarget[0].SrcBlendAlpha         = D3D11_BLEND_ONE;
    bsd.RenderTarget[0].DestBlendAlpha        = D3D11_BLEND_ZERO;
    bsd.RenderTarget[0].BlendOpAlpha          = D3D11_BLEND_OP_ADD;
    bsd.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    if(FAILED(dev->CreateBlendState(&bsd, &g_bs)))
        return false;

    // E4-B-B transparent queue: depth TEST stays on, write goes off, and the
    // blend factors premultiply by the shader-supplied material alpha.
    D3D11_DEPTH_STENCIL_DESC dsdw{};
    dsdw.DepthEnable    = TRUE;
    dsdw.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    dsdw.DepthFunc      = D3D11_COMPARISON_LESS_EQUAL;
    dsdw.StencilEnable  = FALSE;
    if(FAILED(dev->CreateDepthStencilState(&dsdw, &g_dsNoWrite)))
        return false;

    D3D11_BLEND_DESC bsa{};
    bsa.RenderTarget[0].BlendEnable           = TRUE;
    bsa.RenderTarget[0].SrcBlend              = D3D11_BLEND_SRC_ALPHA;
    bsa.RenderTarget[0].DestBlend             = D3D11_BLEND_INV_SRC_ALPHA;
    bsa.RenderTarget[0].BlendOp               = D3D11_BLEND_OP_ADD;
    bsa.RenderTarget[0].SrcBlendAlpha         = D3D11_BLEND_ONE;
    bsa.RenderTarget[0].DestBlendAlpha        = D3D11_BLEND_ZERO;
    bsa.RenderTarget[0].BlendOpAlpha          = D3D11_BLEND_OP_ADD;
    bsa.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    if(FAILED(dev->CreateBlendState(&bsa, &g_bsAlpha)))
        return false;

    g_states_ready = true;
    return true;
}

//! @brief Read material #0 from the FBX (E4-B-B). Missing keys keep defaults;
//!        only an explicit opacity < 1 makes the mesh transparent.
void loadMatData(const std::string& fbx, unsigned handle, unsigned mi = 0)
{
    MatData            md;
    const auto         im = FbxSceneFile::Read(fbx, FbxSceneFile::Purpose::Material);
    const aiScene*     s  = im->GetScene();
    if(s != nullptr && mi < s->mNumMaterials) {
        aiString nm;
        if(s->mMaterials[mi]->Get(AI_MATKEY_NAME, nm) != AI_SUCCESS)
            nm = aiString();
        aiColor3D c(1.0f, 1.0f, 1.0f);
        aiColor3D e(0.0f, 0.0f, 0.0f);
        float     op = 1.0f;
        if(s->mMaterials[mi]->Get(AI_MATKEY_COLOR_DIFFUSE, c) == AI_SUCCESS) {
            md.base.x = c.r; md.base.y = c.g; md.base.z = c.b;
        }
        if(s->mMaterials[mi]->Get(AI_MATKEY_COLOR_EMISSIVE, e) == AI_SUCCESS) {
            md.emissive.x = e.r; md.emissive.y = e.g; md.emissive.z = e.b;
        }
        if(s->mMaterials[mi]->Get(AI_MATKEY_OPACITY, op) == AI_SUCCESS && op >= 0.0f) {
            md.base.w = (std::min)(1.0f, op);
        }
        // E4 night28 dev test override (see g_devAlpha; default OFF).
        if(g_devAlpha >= 0.0f && g_devAlpha < 1.0f &&
           std::string(nm.C_Str()).find("Crystal") != std::string::npos) {
            md.base.w = g_devAlpha;
            regLog("DEV --dev-trans-alpha=%.3f forced on material '%s' (transparent test)\n",
                   g_devAlpha, nm.C_Str());
        }
        // E4-D: per-material emissive calibration scale (see table).
        float k = g_emisScaleGlobal;
        auto  ks = g_emissiveScaleByMaterial.find(std::string(nm.C_Str()));
        if(ks != g_emissiveScaleByMaterial.end())
            k *= ks->second;
        md.emissive.x *= k; md.emissive.y *= k; md.emissive.z *= k;
        regLog("mat %s handle=%u name='%s' diff=(%.3f,%.3f,%.3f) emiss=(%.3f,%.3f,%.3f) opacity=%.3f mats=%u emisScale=%.3f\n",
               fbx.c_str(), handle, nm.C_Str(), md.base.x, md.base.y, md.base.z,
               md.emissive.x, md.emissive.y, md.emissive.z, md.base.w, s->mNumMaterials, k);
        // Procedural look, chosen by material name / folder.
        if(!PbrShading::FlagPresent(SurfaceShading::kFlagNoSurface)) {
            if(std::string(nm.C_Str()).find("Crystal") != std::string::npos)
                md.style = SurfaceShading::Style::Crystal;
            else if(fbx.find("/Terrain/") != std::string::npos)
                md.style = SurfaceShading::Style::Ground;
        }
        // E4 night29: 'Crystal'-family material #0 marks this handle as a
        // glass candidate (used only when --native-crystal-glass is on).
        if(g_glass && std::string(nm.C_Str()).find("Crystal") != std::string::npos) {
            g_glassHandles.insert(handle);
            regLog("glass-candidate %s handle=%u name='%s'\n", fbx.c_str(), handle, nm.C_Str());
        }

        // E4-C: resolve/load the material's texture maps through the shared
        // cache. Absent or missing textures stay nullptr (flat fallback);
        // nothing is substituted.
        NativeTextureCache::MaterialTextures tex = NativeTextureCache::LoadFromMaterial(fbx, mi);
        md.baseTex  = tex.diffuseSrv;
        md.emisTex  = tex.emissiveSrv;
        md.roughTex = tex.roughnessSrv;   // E4 Phase2 (null for assets w/o map)
        md.metalTex = tex.metallicSrv;    // E4 Phase2 (null for assets w/o map)
        md.normalTex = tex.normalSrv;     // E4 night26 (null for assets w/o normal map)
        // PBR scalar precedence: CLI override > FBX material factor > default.
        // Absent maps keep these scalars (Crystal has no rough/metal maps).
        md.rough = g_pbrRoughDef;
        md.metal = g_pbrMetalDef;
        if(!g_pbrRoughCli && tex.hasRoughnessFactor) md.rough = tex.roughnessFactor;
        if(!g_pbrMetalCli && tex.hasMetallicFactor)  md.metal = tex.metallicFactor;
        regLog("mat %s handle=%u texBase='%s'->%d texEmis='%s'->%d texRough='%s'->%d texMetal='%s'->%d texNormal='%s'->%d rough=%.3f metal=%.3f amb=%.3f\n",
               fbx.c_str(), handle, tex.diffuseKey.c_str(), (int)(md.baseTex != nullptr),
               tex.emissiveKey.c_str(), (int)(md.emisTex != nullptr),
               tex.roughnessKey.c_str(), (int)(md.roughTex != nullptr),
               tex.metallicKey.c_str(), (int)(md.metalTex != nullptr),
               tex.normalKey.c_str(), (int)(md.normalTex != nullptr),
               md.rough, md.metal, g_pbrAmb);
    }
    else {
        regLog("mat %s handle=%u NONE -> white opaque\n", fbx.c_str(), handle);
    }
    g_mats[handle] = md;
}


//! @brief Load a file as one handle per used material and read each material.
//!        Returns the primary handle (0 = failure); the others go to g_parts.
unsigned loadParts(const std::string& fbx, float* box)
{
    const unsigned count = GameRender::CountMaterials(fbx.c_str());
    if(count <= 1) {
        const unsigned h = GameRender::Get().LoadMesh(fbx.c_str(), box);
        if(h != 0)
            loadMatData(fbx, h);
        return h;
    }
    unsigned primary = 0;
    for(unsigned i = 0; i < count; ++i) {
        const unsigned h = GameRender::Get().LoadMesh(fbx.c_str(), box, (int)i);
        if(h == 0)
            continue;    // no geometry uses this material
        loadMatData(fbx, h, i);
        if(primary == 0)
            primary = h;
        else
            g_parts[primary].push_back(h);
    }
    return primary;
}

//! @brief Remember the raw box of a file for all of its parts.
void setBounds(unsigned handle, const float* box)
{
    BoundingBox bounds;
    BoundingBox::CreateFromPoints(bounds, XMVectorSet(box[0], box[1], box[2], 0.0f), XMVectorSet(box[3], box[4], box[5], 0.0f));
    g_bounds[handle] = bounds;
    for(unsigned part : g_parts[handle])
        g_bounds[part] = bounds;
}

//! @brief Model matrix that grows the mesh by OUTLINE_WIDTH on every side.
XMMATRIX outlineMatrix(unsigned handle, const XMMATRIX& model)
{
    const BoundingBox& b = g_bounds[handle];
    auto scale = [&](int axis, float half) {
        const float length = half * XMVectorGetX(XMVector3Length(model.r[axis]));    // half size in the world
        return length > 1e-3f ? (length + OUTLINE_WIDTH) / length : 1.0f;
    };
    return XMMatrixTranslation(-b.Center.x, -b.Center.y, -b.Center.z) *
           XMMatrixScaling(scale(0, b.Extents.x), scale(1, b.Extents.y), scale(2, b.Extents.z)) *
           XMMatrixTranslation(b.Center.x, b.Center.y, b.Center.z) * model;
}

//! @brief AABB of the MV1 reference mesh (model space, node-transformed).
bool mv1AABB(int mv1_handle, XMFLOAT3& mn, XMFLOAT3& mx)
{
    const float kBig = 1e30f;
    mn = XMFLOAT3(kBig, kBig, kBig);
    mx = XMFLOAT3(-kBig, -kBig, -kBig);

    // IsTransform=TRUE, IsPositionOnly=TRUE (ModelCache.cpp pattern)
    if(FAILED(DxLib::MV1SetupReferenceMesh(mv1_handle, -1, TRUE, TRUE)))
        return false;

    auto poly = DxLib::MV1GetReferenceMesh(mv1_handle, -1, TRUE, TRUE);
    bool found = false;
    for(s32 i = 0; i < poly.VertexNum; ++i) {
        auto p = poly.Vertexs[i].Position;
        mn.x = (std::min)(mn.x, p.x); mn.y = (std::min)(mn.y, p.y); mn.z = (std::min)(mn.z, p.z);
        mx.x = (std::max)(mx.x, p.x); mx.y = (std::max)(mx.y, p.y); mx.z = (std::max)(mx.z, p.z);
        found = true;
    }

    DxLib::MV1TerminateReferenceMesh(mv1_handle, -1, FALSE, TRUE);
    return found;
}

//! @brief Log-gated verification log (E4). Small, append, ASCII.
void regLog(const char* fmt, ...)
{
    static FILE* f = nullptr;
    if(!g_log)
        return;
    if(f == nullptr) {
        if(fopen_s(&f, "e4_native_models.log", "at") != 0)
            return;
    }
    va_list ap;
    va_start(ap, fmt);
    vfprintf(f, fmt, ap);
    va_end(ap);
    fflush(f);
}

}    // namespace

bool Enabled()
{
    return g_flag;
}

unsigned TryRegister(const std::string& mv1_path, int mv1_handle)

{
    if(!g_flag || mv1_handle <= 0)
        return 0;

    ensureGameRender();

    auto it = g_meshes.find(mv1_path);
    if(it != g_meshes.end())
        return it->second.handle;

    // .fbx sibling of the .mv1 (RENDER_NOTES.md asset gate)
    size_t dot = mv1_path.find_last_of(".\\");
    if(dot == std::string::npos || mv1_path[dot] != '.')
        return 0;
    std::string fbx = mv1_path.substr(0, dot) + ".fbx";

    // A .x model has no .fbx sibling; Assimp reads the .x itself.
    if(mv1_path.substr(dot) == ".x")
        fbx = mv1_path;

    float box[6];
    unsigned handle = loadParts(fbx, box);
    if(handle == 0) {
        regLog("skip %s (no fbx/load) err=%s\n", mv1_path.c_str(), GameRender::LastLoadError().c_str());
        return 0;
    }


    // Raw loaded-space AABB of the FBX (box is [minx..maxz])
    float fsx = box[3] - box[0], fsy = box[4] - box[1], fsz = box[5] - box[2];
    float fcx = (box[0] + box[3]) * 0.5f, fcy = (box[1] + box[4]) * 0.5f, fcz = (box[2] + box[5]) * 0.5f;

    MeshEntry m;
    m.handle = handle;

    // Fit the FBX into the MV1's own size/center (per-axis scale + offset)
    XMFLOAT3 mmn, mmx;
    if(mv1AABB(mv1_handle, mmn, mmx)) {
        float msx = mmx.x - mmn.x, msy = mmx.y - mmn.y, msz = mmx.z - mmn.z;
        float mcx = (mmn.x + mmx.x) * 0.5f, mcy = (mmn.y + mmx.y) * 0.5f, mcz = (mmn.z + mmx.z) * 0.5f;
        float sx = 1.0f, sy = 1.0f, sz = 1.0f;
        if(std::abs(fsx) > 1e-3f && std::abs(msx) > 1e-3f) sx = msx / fsx;
        if(std::abs(fsy) > 1e-3f && std::abs(msy) > 1e-3f) sy = msy / fsy;
        if(std::abs(fsz) > 1e-3f && std::abs(msz) > 1e-3f) sz = msz / fsz;
        float offx = mcx - fcx * sx, offy = mcy - fcy * sy, offz = mcz - fcz * sz;
        m.fit = XMMatrixScaling(sx, sy, sz) * XMMatrixTranslation(offx, offy, offz);
        regLog("reg %s handle=%u fitS=(%.4f,%.4f,%.4f) off=(%.3f,%.3f,%.3f)\n", mv1_path.c_str(), handle, sx, sy, sz, offx, offy, offz);
    }
    else {
        regLog("reg %s handle=%u fit=IDENTITY (no mv1 aabb)\n", mv1_path.c_str(), handle);
    }

    g_meshes[mv1_path]    = m;
    g_fits[m.handle]      = m.fit;
    setBounds(m.handle, box);
    for(unsigned part : g_parts[m.handle])
        g_fits[part] = m.fit;
    return m.handle;
}

//! @brief E4 Phase1: FBX-first registration (no .mv1 asset, static meshes only).
//!        Same sibling derivation as TryRegister, but with fit = IDENTITY: there
//!        is no MV1 to calibrate size/position against, so the raw loaded FBX
//!        lands in engine space (GameRender bakes the FBX node-hierarchy
//!        transform, the same reason the MV1-fit meshes came out at ~1.0 scale)
//!        and the component's own world matrix (which carries the object's
//!        SetScaleAxisXYZ) sizes/positions it. Textures come only from the FBX
//!        material #0 (loadMatData); nothing is invented.
unsigned TryRegisterFbxOnly(const std::string& model_path)
{
    if(!g_flag)
        return 0;

    ensureGameRender();

    auto it = g_meshes.find(model_path);
    if(it != g_meshes.end())
        return it->second.handle;

    size_t dot = model_path.find_last_of(".\\");
    if(dot == std::string::npos || model_path[dot] != '.')
        return 0;
    std::string fbx = model_path.substr(0, dot) + ".fbx";

    float box[6];
    unsigned handle = loadParts(fbx, box);
    if(handle == 0) {
        regLog("skip-fbxonly %s (no fbx/load) err=%s\n", model_path.c_str(), GameRender::LastLoadError().c_str());
        return 0;
    }
    MeshEntry m;
    m.handle = handle;
    m.fit    = XMMatrixIdentity();    // raw FBX space; object scale supplies size

    g_meshes[model_path] = m;
    g_fits[m.handle]     = m.fit;
    setBounds(m.handle, box);
    for(unsigned part : g_parts[m.handle])
        g_fits[part] = m.fit;
    regLog("reg-fbxonly %s handle=%u box=(%.3f,%.3f,%.3f)-(%.3f,%.3f,%.3f) fit=IDENTITY\n",
           model_path.c_str(), handle, box[0], box[1], box[2], box[3], box[4], box[5]);
    return m.handle;
}

void Add(unsigned mesh_handle, const matrix& world, const float* outline, const float* clip_above)
{
    if(!g_flag || mesh_handle == 0 || g_fits.find(mesh_handle) == g_fits.end())
        return;

    DrawEntry entry{ mesh_handle, loadXM(world) };
    if(outline != nullptr) {
        entry.outlined = true;
        entry.outline  = XMFLOAT3(std::pow(outline[0], 2.2f), std::pow(outline[1], 2.2f), std::pow(outline[2], 2.2f));
    }
    if(clip_above != nullptr) {
        entry.clipped = true;
        entry.clip    = *clip_above;
    }
    g_draws.push_back(entry);
    auto parts = g_parts.find(mesh_handle);
    if(parts != g_parts.end()) {
        for(unsigned part : parts->second) {
            entry.handle = part;
            g_draws.push_back(entry);
        }
    }
}

bool HasPending()
{
    return !g_draws.empty() || NativeSkinnedRegistry::HasPending();
}

void DrawPass(Texture* hdr_rt)
{
    if((!g_flag || g_draws.empty()) && !NativeSkinnedRegistry::HasPending())
        return;


    ID3D11RenderTargetView*  rtv = hdr_rt != nullptr ? hdr_rt->rtv() : nullptr;
    ID3D11DepthStencilView*  dsv = GetDepthStencil() != nullptr ? GetDepthStencil()->dsv() : nullptr;
    u32 w = hdr_rt != nullptr ? hdr_rt->width() : 0;
    u32 h = hdr_rt != nullptr ? hdr_rt->height() : 0;

    auto cam = ComponentCamera::GetCurrentCamera().lock();
    // Skinned pass is independent of the static-model opt-out: with
    // --no-native-models the queue is still drained/drawn here (before this
    // change ok required g_flag, so --no-native-models silently dropped ALL
    // native skinned draws = characters invisible). Static entries are absent
    // in that mode anyway (components skip Add when g_flag is off).
    bool ok = (g_flag || NativeSkinnedRegistry::HasPending()) && rtv != nullptr && dsv != nullptr && w > 0 && h > 0 && cam;
    static bool logged = false;
    if(!logged) {
        logged = true;
        regLog("first pass entries=%zu cam=%d rt=%d dsv=%d %ux%u\n", g_draws.size(), (int)(bool)cam, (int)(rtv != nullptr), (int)(dsv != nullptr), w, h);
    }
    if(ok) {
        ID3D11Device*         dev = GetD3DDevice();
        ID3D11DeviceContext*  ctx = GetD3DDeviceContext();
        if(dev == nullptr || ctx == nullptr || !ensureStates(dev))
            ok = false;
        if(ok && !GameRender::Get().Initialized())
            ok = GameRender::Get().Init(dev, ctx);

        if(ok) {
            DxLib::RenderVertex();    // E0: flush pending DxLib geometry first

            // E4 night30 (dev flag --native-shadow): cast the opaque scene into
            // the shadow map BEFORE any color draw. BeginPass binds the shadow
            // DSV/viewport/DS; the normal pass right below rebinds rtv/dsv/vp
            // exactly as before, so the sandwich exit needs no extra restore.
            bool shadowsOn = false;
            if(g_shadow && g_pbr && GameRender::Get().HasPbrPS()) {
                // Center the map where the camera looks at the ground (y=0).
                XMFLOAT4X4 vm;
                XMStoreFloat4x4(&vm, loadXM(cam->GetViewMatrix()));
                const float3 ep = cam->GetPosition();
                XMFLOAT3     focus(ep.x, 0.0f, ep.z);
                float        extent = g_shadowExtent;    // the flag is the smallest size
                if(vm._23 < -0.05f) {    // looking down
                    const float t = (std::min)(-(float)ep.y / vm._23, 400.0f);
                    if(t > 0.0f) { focus.x += vm._13 * t; focus.z += vm._33 * t; }
                    extent = (std::max)(extent, ceilf(t / kShadowExtentStep) * kShadowExtentStep);
                }
                XMMATRIX lightVP = ShadowRenderer::BuildLightVP(PbrShading::kLightTravel, focus, extent, kShadowRange, g_shadowSize);
                bool beginOk = ShadowRenderer::Get().BeginPass(g_shadowSize, g_shadowBias, kShadowNormalOffset, lightVP);
                static bool slog = false;
                if(!slog) {
                    slog = true;
                    regLog("shadow pass flag on: map=%u extent=%.1f bias=%.3f begin=%d\n",
                           g_shadowSize, extent, g_shadowBias, (int)beginOk);
                }
                if(beginOk) {
                    shadowsOn = true;
                    for(const DrawEntry& d : g_draws) {
                        auto           it = g_mats.find(d.handle);
                        const MatData& md = (it != g_mats.end()) ? it->second : g_matDefault;
                        if(md.base.w >= 0.995f) {    // opaque casters only (scope)
                            if(d.clipped)
                                GameRender::Get().SetClipAbove(&d.clip);
                            GameRender::Get().DrawDepth(d.handle,
                                XMMatrixMultiply(g_fits[d.handle], d.world), lightVP);
                            if(d.clipped)
                                GameRender::Get().SetClipAbove(nullptr);
                        }
                    }
                    NativeSkinnedRegistry::DrawDepthPass(lightVP);   // queue NOT consumed
                }
            }

            // Effects light up the models drawn below.
            std::vector<PointLight> lights = NativeEffects::CollectLights();
            NativeLights::Bind(dev, ctx, lights);

            ctx->OMSetRenderTargets(1, &rtv, dsv);
            D3D11_VIEWPORT vp{ 0.0f, 0.0f, (FLOAT)w, (FLOAT)h, 0.0f, 1.0f };
            ctx->RSSetViewports(1, &vp);
            D3D11_RECT sc{ 0, 0, (LONG)w, (LONG)h };
            ctx->RSSetScissorRects(1, &sc);
            ctx->OMSetDepthStencilState(g_ds.Get(), 0);
            ctx->OMSetBlendState(g_bs.Get(), nullptr, 0xFFFFFFFF);

            XMMATRIX view = loadXM(cam->GetViewMatrix());
            XMMATRIX proj = loadXM(cam->GetProjectionMatrix());

            // E4-B-B: split opaque / transparent by ASSET opacity only.
            // E4 night28: the transparent list is now a MERGED queue - static
            // entries plus skinned entries collected from
            // NativeSkinnedRegistry::DrawInto (which draws its opaque entries
            // immediately), sorted back-to-front and drawn together.
            struct TransEntry {
                unsigned handle;
                XMMATRIX model;
                float    dist2;
                XMFLOAT4 base;
                XMFLOAT4 emissive;
                ID3D11ShaderResourceView* baseTex = nullptr;    // E4-C
                ID3D11ShaderResourceView* emisTex = nullptr;    // E4-C
                ID3D11ShaderResourceView* roughTex = nullptr;   // E4 Phase2
                ID3D11ShaderResourceView* metalTex  = nullptr;   // E4 Phase2
                ID3D11ShaderResourceView* normalTex = nullptr;   // E4 night26 (nullable)
                float rough = 0.35f;   // E4 Phase2 fallback scalar
                float metal = 0.00f;   // E4 Phase2 fallback scalar
                // E4 night28: skin=true -> NativeSkinnedRegistry::DrawTransEntry
                // (model holds the RAW queued world; cal is applied internally).
                bool     skin   = false;
                unsigned instId = 0;
            };
            // E4 night29: opaque Crystal handles deferred to the glass pass
            // (drawn after ALL opaque geometry, before the transparent queue).
            struct GlassEntry {
                unsigned handle;
                XMMATRIX model;
            };
            std::vector<TransEntry> trans;
            std::vector<GlassEntry> glass;
            float3 cp = cam->GetPosition();
            const bool usePbr = g_pbr && GameRender::Get().HasPbrPS();
            const bool useGlass = g_glass && g_pbrNormal && usePbr &&
                                  GameRender::Get().CrystalGlassReady();
            auto drawOpaque = [&](unsigned handle, const XMMATRIX& mdl, const MatData& md) {
                if(usePbr)
                    GameRender::Get().DrawPbr(handle, mdl, md.base, md.emissive,
                        XMFLOAT3(cp.x, cp.y, cp.z), md.rough, md.metal, g_pbrAmb, g_pbrLight,
                        view, proj, md.baseTex, md.emisTex, md.roughTex, md.metalTex,
                        (g_pbrNormal ? md.normalTex : nullptr),
                        ShadowRenderer::Get().Srv(), ShadowRenderer::Get().CbShadow(), ShadowRenderer::Get().CmpSampler(), md.style);
                else
                    GameRender::Get().DrawMaterial(handle, mdl, md.base, md.emissive, view, proj,
                                                   md.baseTex, md.emisTex);    // E4-C maps
            };
            std::vector<DrawEntry> outlined;    // drawn after every other opaque mesh
            for(const DrawEntry& d : g_draws) {
                const XMMATRIX& fit = g_fits[d.handle];
                XMMATRIX        mdl = XMMatrixMultiply(fit, d.world);
                auto            it  = g_mats.find(d.handle);
                const MatData&  md  = (it != g_mats.end()) ? it->second : g_matDefault;
                if(md.base.w >= 0.995f) {
                    if(d.outlined) {
                        outlined.push_back(d);
                        continue;
                    }
                    // E4 night29: glass candidates wait for the background copy.
                    if(useGlass && !d.clipped && g_glassHandles.count(d.handle)) {    // glass cannot be cut
                        glass.push_back({ d.handle, mdl });
                        continue;
                    }
                    if(d.clipped)
                        GameRender::Get().SetClipAbove(&d.clip);
                    drawOpaque(d.handle, mdl, md);
                    if(d.clipped)
                        GameRender::Get().SetClipAbove(nullptr);
                    continue;
                }
                if(md.base.w <= 0.001f)
                    continue;    // E4 night28: fully transparent = skip entirely
                XMFLOAT4X4 wm;
                XMStoreFloat4x4(&wm, d.world);    // row-vector: row 4 = world translation
                float dx = wm._41 - cp.x, dy = wm._42 - cp.y, dz = wm._43 - cp.z;
                trans.push_back({ d.handle, mdl, dx * dx + dy * dy + dz * dz, md.base, md.emissive,
                                  md.baseTex, md.emisTex, md.roughTex, md.metalTex, md.normalTex, md.rough, md.metal });
            }

            // E4-B + night28: skinned OPAQUE entries draw before any blended
            // pixel; semi-transparent ones come back for the merged sort.
            XMFLOAT3 eye3(cp.x, cp.y, cp.z);
            std::vector<NativeSkinnedRegistry::TransparentEntry> skTrans;
            NativeSkinnedRegistry::DrawInto(view, proj, eye3, skTrans);
            for(const NativeSkinnedRegistry::TransparentEntry& s : skTrans) {
                TransEntry t{};
                t.skin   = true;
                t.instId = s.id;
                t.model  = s.world;
                t.dist2  = s.dist2;
                trans.push_back(t);
            }

            // Outlined meshes: a grown flat-colored copy that writes no depth,
            // then the mesh itself on top, so only the border stays visible.
            if(!outlined.empty()) {
                ctx->OMSetDepthStencilState(g_dsNoWrite.Get(), 0);
                for(const DrawEntry& d : outlined)
                    GameRender::Get().DrawMaterial(d.handle, outlineMatrix(d.handle, XMMatrixMultiply(g_fits[d.handle], d.world)),
                                                   XMFLOAT4(0.0f, 0.0f, 0.0f, 1.0f), XMFLOAT4(d.outline.x, d.outline.y, d.outline.z, 1.0f),
                                                   view, proj, nullptr, nullptr, true);
                ctx->OMSetDepthStencilState(g_ds.Get(), 0);
                for(const DrawEntry& d : outlined) {
                    auto it = g_mats.find(d.handle);
                    drawOpaque(d.handle, XMMatrixMultiply(g_fits[d.handle], d.world), (it != g_mats.end()) ? it->second : g_matDefault);
                }
            }

            // E4 night29 Crystal glass pass: the opaque scene (static +
            // skinned) is now fully in the HDR RT, so one GPU copy of it
            // becomes the refraction source. Depth/blend states are still
            // g_ds/g_bs (opaque): glass pixels write depth and do NOT blend.
            // The transparent queue below runs exactly as before and depth-
            // tests against the crystal. Any failure falls back to DrawPbr
            // (pixel-identical to the pre-night29 look).
            if(!glass.empty()) {
                GameRender::Get().SetGlassParams(g_glassRefr, g_glassMix, g_glassFres, g_glassEmis);
                bool prep = GameRender::Get().PrepareGlass(hdr_rt != nullptr ? hdr_rt->d3dResource() : nullptr, w, h);
                static bool glogged = false;
                if(!glogged) {
                    glogged = true;
                    regLog("glass pass entries=%zu prep=%d refr=%.3f mix=%.3f fres=%.3f emis=%.3f\n",
                           glass.size(), (int)prep, g_glassRefr, g_glassMix, g_glassFres, g_glassEmis);
                }
                for(const GlassEntry& ge : glass) {
                    auto       it = g_mats.find(ge.handle);
                    const MatData& md = (it != g_mats.end()) ? it->second : g_matDefault;
                    if(prep && GameRender::Get().DrawPbrGlass(ge.handle, ge.model, md.base, md.emissive,
                            XMFLOAT3(cp.x, cp.y, cp.z), md.rough, md.metal, g_pbrAmb, g_pbrLight,
                            view, proj, md.baseTex, md.emisTex, md.roughTex, md.metalTex, md.normalTex,
                            ShadowRenderer::Get().Srv(), ShadowRenderer::Get().CbShadow(), ShadowRenderer::Get().CmpSampler()))
                        continue;
                    GameRender::Get().DrawPbr(ge.handle, ge.model, md.base, md.emissive,
                        XMFLOAT3(cp.x, cp.y, cp.z), md.rough, md.metal, g_pbrAmb, g_pbrLight,
                        view, proj, md.baseTex, md.emisTex, md.roughTex, md.metalTex,
                        (g_pbrNormal ? md.normalTex : nullptr),
                        ShadowRenderer::Get().Srv(), ShadowRenderer::Get().CbShadow(), ShadowRenderer::Get().CmpSampler());
                }
            }
            if(!trans.empty()) {
                std::sort(trans.begin(), trans.end(),
                          [](const TransEntry& a, const TransEntry& b) {
                              if(a.dist2 != b.dist2) return a.dist2 > b.dist2;
                              // deterministic tie-break: static first, then id
                              unsigned ka = (a.skin ? (1u << 31) | a.instId : a.handle);
                              unsigned kb = (b.skin ? (1u << 31) | b.instId : b.handle);
                              return ka < kb;
                          });
                ctx->OMSetDepthStencilState(g_dsNoWrite.Get(), 0);
                ctx->OMSetBlendState(g_bsAlpha.Get(), nullptr, 0xFFFFFFFF);
                for(const TransEntry& t : trans) {
                    if(t.skin)
                        NativeSkinnedRegistry::DrawTransEntry(t.instId, t.model, view, proj, eye3);
                    else if(usePbr)
                        GameRender::Get().DrawPbr(t.handle, t.model, t.base, t.emissive,
                            XMFLOAT3(cp.x, cp.y, cp.z), t.rough, t.metal, g_pbrAmb, g_pbrLight,
                            view, proj, t.baseTex, t.emisTex, t.roughTex, t.metalTex,
                            (g_pbrNormal ? t.normalTex : nullptr),
                            ShadowRenderer::Get().Srv(), ShadowRenderer::Get().CbShadow(), ShadowRenderer::Get().CmpSampler());
                    else
                        GameRender::Get().DrawMaterial(t.handle, t.model, t.base, t.emissive, view, proj,
                                                       t.baseTex, t.emisTex);    // E4-C maps
                }
                // restore the pass defaults before the sandwich exit
                ctx->OMSetDepthStencilState(g_ds.Get(), 0);
                ctx->OMSetBlendState(g_bs.Get(), nullptr, 0xFFFFFFFF);
            }
        }



        DxLib::RefreshDxLibDirect3DSetting();    // E0: restore DxLib state
    }

    g_draws.clear();
}

}    // namespace NativeModelRegistry

