//---------------------------------------------------------------------------
//! @file   NativeSkinnedRegistry.cpp
//! @brief  Stage4 E4-B implementation. ASCII-only. See NativeSkinnedRegistry.h
//!         for design. Bone mapping is name-based; incomplete mapping ABORTS
//!         registration (DxLib path kept) and is logged - never guessed.
//---------------------------------------------------------------------------
#include "System/Graphics/NativeSkinnedRegistry.h"

#include "System/Graphics/SkinnedMesh.h"
#include "System/Graphics/AnimationController.h"
#include "System/Graphics/SkinnedRenderer.h"
#include "System/Graphics/Render.h"
#include "System/Graphics/NativeTextureCache.h"
#include "System/Graphics/PbrShading.h"
#include "System/Graphics/ShadowRenderer.h"
#include "System/Component/ComponentCamera.h"

#include <map>
#include <set>
#include <string>
#include <vector>
#include <cstring>
#include <cmath>
#include <cstdio>
#include <cstdarg>
#include <memory>
#include <algorithm>

using Microsoft::WRL::ComPtr;
using namespace DirectX;

namespace NativeSkinnedRegistry {

namespace {

// Stage4 promotion: native skinned draw is now the DEFAULT path for animated
// models (unmapped rigs still fall back to the DxLib path per model). Opt out
// with --no-native-skinned.
bool g_flag = [] {
    const wchar_t* cl = GetCommandLineW();
    return cl == nullptr || wcsstr(cl, L"--no-native-skinned") == nullptr;
}();

// Dev verification log gate. Default OFF; enable with --dx11-logs.
bool g_log = [] {
    const wchar_t* cl = GetCommandLineW();
    return cl != nullptr && wcsstr(cl, L"--dx11-logs") != nullptr;
}();

// PBR promotion: skinned PBR draw is now the DEFAULT path (matches static
// PBR). Opt out with --no-native-pbr (also disables static PBR) to restore
// the E4-C Lambert look. --native-skin-pbr is kept as a no-op for
// back-compat. The native-substrate opt-out --no-native-skinned still wins.
bool g_pbr = g_flag && PbrShading::PbrDefaultEnabled();
// A/B: --native-skin-pbr-nonormal forces flat normals (skips the CPU tangent
// frame + normal map bind) so skinned normal-map ON/OFF can be compared with
// the SAME build. Only meaningful together with --native-skin-pbr.
bool g_pbrNormal = [] {
    const wchar_t* cl = GetCommandLineW();
    return cl == nullptr || wcsstr(cl, L"--native-skin-pbr-nonormal") == nullptr;
}();
// E4 night28 dev verification: --dev-trans-alpha=<0..1> forces opacity on the
// transparent-test assets (skinned applies to mv1 path containing "Player1";
// NativeModelRegistry applies it to the "Crystal*" materials). Default OFF:
// absent flag = -1 = no override. Runtime-only, never touches asset files.
const float g_devAlpha = PbrShading::FlagFloat(L"--dev-trans-alpha=", -1.0f);

//! @brief Log-gated verification log (E4-B). Append, ASCII.
void slog(const char* fmt, ...)
{
    static FILE* f = nullptr;
    if(!g_log)
        return;
    if(f == nullptr) {
        if(fopen_s(&f, "e4_native_skinned.log", "at") != 0)
            return;
    }
    va_list ap;
    va_start(ap, fmt);
    vfprintf(f, fmt, ap);
    va_end(ap);
    fflush(f);
}

//! @brief Row-major engine matrix -> XMMATRIX (same pattern as DebugDraw3D).
XMMATRIX loadXM(const matrix& m)
{
    const XMFLOAT4X4& f = *reinterpret_cast<const XMFLOAT4X4*>(&m);
    return XMLoadFloat4x4(&f);
}

//! @brief ".ext" sibling path with the extension replaced by ".fbx".
std::string FbxSibling(const std::string& path)
{
    size_t dot = path.find_last_of(".\\");
    if(dot == std::string::npos || path[dot] != '.')
        return std::string();
    return path.substr(0, dot) + ".fbx";
}

//! @brief AABB of the MV1 reference mesh (model space, node-transformed).
//!        Same extraction as NativeModelRegistry (ModelCache.cpp pattern).
bool mv1AABB(int mv1_handle, XMFLOAT3& mn, XMFLOAT3& mx)
{
    const float kBig = 1e30f;
    mn = XMFLOAT3(kBig, kBig, kBig);
    mx = XMFLOAT3(-kBig, -kBig, -kBig);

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

//! @brief Per-model FBX-only calibration (Phase 2-B). Measured from the MV1
//!        path (Phase 2-A): the exact values the MV1 reference-mesh calibration
//!        would produce for this model. scale = uniform fit->MV1 scale,
//!        center = MV1-space AABB center. Keyed by the engine model path (the
//!        .mv1 path the game requests). Models without an entry cannot
//!        register FBX-only (clear failure log; never a guess, never another
//!        model's values).
struct FbxCalib {
    float scale;
    float cx, cy, cz;
};

const FbxCalib* FindFbxCalibration(const std::string& mv1_path)
{
    static const std::map<std::string, FbxCalib> table = {
        // Player1 (shared by Player/NPC/Dummy): Phase 2-A measured values.
        { "data/Game/Models/Player/Player1.mv1", { 115.2493f, 0.000f, 98.529f, 7.214f } },
    };
    auto it = table.find(mv1_path);
    return it != table.end() ? &it->second : nullptr;
}

struct Asset {
    SkinnedMesh mesh;
    std::map<std::string, unsigned> clipByName;    // game anim name -> clip idx
    unsigned skinHandle = 0;
    XMMATRIX cal = XMMatrixIdentity();             // fit space -> MV1 local space
    ID3D11ShaderResourceView* baseTex = nullptr;   // E4-C material maps (cache-owned)
    ID3D11ShaderResourceView* emisTex = nullptr;
    // Phase3 PBR maps (cache-owned, may be null). Scalars follow the SAME
    // precedence as the static PBR path: CLI override > FBX factor > default.
    // Characters are dielectric by default (metal 0) - never made metallic
    // without an FBX factor.
    ID3D11ShaderResourceView* roughTex = nullptr;
    ID3D11ShaderResourceView* metalTex = nullptr;
    ID3D11ShaderResourceView* normalTex = nullptr;
    float rough = PbrShading::kDefaultRough;
    float metal = PbrShading::kDefaultMetal;
    // E4 night28 (transparent queue): material #0 opacity scalar
    // (AI_MATKEY_OPACITY via the shared NativeTextureCache reader).
    // >=0.995 opaque, <=0.001 skipped, else alpha-blend in the merged
    // back-to-front transparent queue. Same meaning as the static path.
    float opacity = 1.0f;
};

std::map<std::string, std::unique_ptr<Asset>> g_assets;    // mv1 path -> asset (stable ptrs)

struct Instance {
    Asset* asset = nullptr;            // nullptr = free slot
    AnimationController ctl;
    XMFLOAT4 recolor{ 0.0f, 0.0f, 0.0f, 0.0f };    // see SetRecolor()
    unsigned gen = 0;                  // bumped on release/reuse (E4-E lifetime)
};
std::vector<Instance> g_insts;         // slots; id = (gen<<16)|(slot+1), 1-origin
std::vector<unsigned> g_freeSlots;     // reusable slot indices

struct DrawEntry {
    unsigned id;
    XMMATRIX world;
};
std::vector<DrawEntry> g_draws;

std::set<std::string> g_loggedMissingClip;    // avoid log spam for bad names

//! @brief E4-E: resolve packed id -> live instance (nullptr on stale/free id).
//!        Generation bits reject a reused slot referenced by an old owner.
Instance* lookup(unsigned id)
{
    if(id == 0)
        return nullptr;
    unsigned slot = (id & 0xFFFFu);
    unsigned gen  = (id >> 16);
    if(slot == 0 || slot > g_insts.size())
        return nullptr;
    Instance& inst = g_insts[slot - 1];
    if(inst.asset == nullptr || inst.gen != gen)
        return nullptr;
    return &inst;
}

//! @brief live instance count (for lifetime telemetry).
unsigned activeCount()
{
    unsigned n = 0;
    for(const Instance& i : g_insts)
        n += (i.asset != nullptr) ? 1u : 0u;
    return n;
}

bool g_renderer_init_logged = false;

bool ensureRendererInit()
{
    ID3D11Device*        dev = GetD3DDevice();
    ID3D11DeviceContext* ctx = GetD3DDeviceContext();
    bool ok = (dev != nullptr && ctx != nullptr) && SkinnedRenderer::Get().Init(dev, ctx);
    if(!g_renderer_init_logged) {
        g_renderer_init_logged = true;
        slog("SkinnedRenderer init=%d\n", (int)ok);
    }
    return ok;
}

// E4 night28: light/material constants shared with the static PBR pass
// (resolved from the same CLI flags once; PbrShading single source).
const float g_skAmb   = PbrShading::FlagFloat(PbrShading::kFlagAmb,   PbrShading::kDefaultAmb);
const float g_skLight = PbrShading::FlagFloat(PbrShading::kFlagLight, PbrShading::kDefaultLight);

//! @brief single draw dispatch (PBR if available, else E4-C Lambert), with
//!        explicit alpha (baseColor.a feeds PS output alpha for SRC_ALPHA
//!        blending) and depth-write choice (night28 transparent pass).
void drawInstance(Asset& asset, const XMFLOAT4& recolor, const std::vector<XMFLOAT4X4>& palette,
                  const XMMATRIX& world, float alpha,
                  const XMMATRIX& view, const XMMATRIX& proj,
                  const XMFLOAT3& eye, bool depthWrite)
{
    XMMATRIX model = XMMatrixMultiply(asset.cal, world);
    XMFLOAT4 tint{ 1.0f, 1.0f, 1.0f, alpha };
    if(g_pbr && SkinnedRenderer::Get().PbrAvailable()) {
        // E4 night30: shadow lookup args ride the PBR path; with the SHADOW CB
        // flag at 0 (no BeginPass ran) the skinned math is unchanged.
        ShadowRenderer& sh = ShadowRenderer::Get();
        SkinnedRenderer::Get().SetRecolor(recolor);
        SkinnedRenderer::Get().DrawPbr(asset.skinHandle, palette, model, tint, eye, view, proj,
                                       asset.baseTex, asset.emisTex, asset.roughTex,
                                       asset.metalTex, g_pbrNormal ? asset.normalTex : nullptr,
                                       asset.rough, asset.metal, g_skAmb, g_skLight, depthWrite,
                                       sh.Srv(), sh.CbShadow(), sh.CmpSampler());
    }
    else {
        SkinnedRenderer::Get().Draw(asset.skinHandle, palette, model, tint, view, proj,
                                    asset.baseTex, asset.emisTex, depthWrite);
    }
}

}    // namespace

bool Enabled()
{
    return g_flag;
}

unsigned ActiveCount()
{
    return activeCount();
}

unsigned TryRegister(const std::string& mv1_path, int mv1_handle,
                     const std::vector<std::pair<std::string, std::string>>& anims)
{
    if(!g_flag || anims.empty())
        return 0;
    // Phase 2-B (FBX-only): mv1_handle <= 0 = no MV1 asset. Mesh + clips come
    // from the .fbx siblings as before; calibration comes from the per-model
    // measured config (FindFbxCalibration) instead of an MV1 reference mesh.
    // The MV1-present path (mv1_handle > 0) is unchanged.
    const bool fbx_only = (mv1_handle <= 0);

    Asset* asset = nullptr;
    bool   fresh = false;
    auto   it    = g_assets.find(mv1_path);
    if(it != g_assets.end())
        asset = it->second.get();
    else {
        fresh  = true;
        asset  = new Asset;
        std::string fbx = FbxSibling(mv1_path);
        if(fbx.empty() || !asset->mesh.Load(fbx.c_str())) {
            slog("skip %s: mesh load fail (%s) err=%s\n", mv1_path.c_str(), fbx.c_str(),
                 asset->mesh.LastError().c_str());
            delete asset;
            return 0;
        }
        // Game path: bind space = MV1/raw vertex space (rest pose), not the
        // legacy probe's clip0@t0 normalization.
        asset->mesh.UseRestCorrection();

        // E4-C: material #0 texture maps through the shared cache (absent or
        // missing textures stay nullptr -> flat fallback; nothing substituted).
        NativeTextureCache::MaterialTextures tex = NativeTextureCache::LoadFromMaterial(fbx);
        asset->baseTex = tex.diffuseSrv;
        asset->emisTex = tex.emissiveSrv;
        // Phase3: rough/metal/normal maps + FBX scalar factors (same cache,
        // same precedence as NativeModelRegistry: CLI override > factor > default).
        asset->roughTex  = tex.roughnessSrv;
        asset->metalTex  = tex.metallicSrv;
        asset->normalTex = tex.normalSrv;
        asset->rough = PbrShading::FlagFloat(PbrShading::kFlagRough, PbrShading::kDefaultRough);
        asset->metal = PbrShading::FlagFloat(PbrShading::kFlagMetal, PbrShading::kDefaultMetal);
        if(PbrShading::FlagPresent(PbrShading::kFlagRough) == false && tex.hasRoughnessFactor)
            asset->rough = tex.roughnessFactor;
        if(PbrShading::FlagPresent(PbrShading::kFlagMetal) == false && tex.hasMetallicFactor)
            asset->metal = tex.metallicFactor;
        // E4 night28: opacity + dev test override (Player1 characters only).
        if(tex.hasOpacityFactor)
            asset->opacity = tex.opacity;
        if(g_devAlpha >= 0.0f && g_devAlpha < 1.0f &&
           mv1_path.find("Player1") != std::string::npos) {
            asset->opacity = g_devAlpha;
            slog("DEV --dev-trans-alpha=%.3f forced on %s (transparent test)\n", g_devAlpha, mv1_path.c_str());
        }
        slog("tex %s base='%s'->%d emis='%s'->%d rough='%s'->%d metal='%s'->%d normal='%s'->%d (r=%.3f m=%.3f op=%.3f)\n", mv1_path.c_str(),
             tex.diffuseKey.c_str(), (int)(asset->baseTex != nullptr),
             tex.emissiveKey.c_str(), (int)(asset->emisTex != nullptr),
             tex.roughnessKey.c_str(), (int)(asset->roughTex != nullptr),
             tex.metallicKey.c_str(), (int)(asset->metalTex != nullptr),
             tex.normalKey.c_str(), (int)(asset->normalTex != nullptr),
             asset->rough, asset->metal, asset->opacity);

        bool mappingOk = true;
        std::map<std::string, unsigned> fileToClip;    // E4-E: same anim file -> same clip (alias)
        for(const auto& a : anims) {
            std::string afbx = FbxSibling(a.second);
            if(afbx.empty()) {
                slog("anim file FAIL '%s' (%s)\n", a.first.c_str(), afbx.c_str());
                mappingOk = false;
                continue;
            }
            auto fa = fileToClip.find(afbx);
            if(fa != fileToClip.end()) {
                asset->clipByName[a.first] = fa->second;
                slog("anim map '%s' -> clip %u (alias of '%s')\n", a.first.c_str(), fa->second,
                     afbx.c_str());
                continue;
            }
            unsigned before = asset->mesh.NumClips();
            if(!asset->mesh.LoadAnimation(afbx.c_str())) {
                slog("anim file FAIL '%s' (%s): %s\n", a.first.c_str(), afbx.c_str(),
                     asset->mesh.LastError().c_str());
                mappingOk = false;
                continue;
            }
            unsigned after = asset->mesh.NumClips();
            if(after == before) {
                slog("anim file EMPTY '%s' (%s)\n", a.first.c_str(), afbx.c_str());
                mappingOk = false;
                continue;
            }
            // first appended clip = this game anim's clip (one clip per file)
            asset->clipByName[a.first] = before;
            fileToClip[afbx]           = before;
            slog("anim map '%s' -> clip %u (file=%s assimp='%s' unmappedCh=%u sample=[%s])\n",
                 a.first.c_str(), before, afbx.c_str(), asset->mesh.ClipName(before).c_str(),
                 asset->mesh.LastUnmappedChannels(), asset->mesh.LastUnmappedNameSample().c_str());
        }
        if(!mappingOk) {
            slog("MAPPING INCOMPLETE for %s -> keep DxLib path\n", mv1_path.c_str());
            delete asset;
            return 0;
        }
        if(asset->mesh.BoneNodeMissing() > 0)
            slog("WARNING %s: %u bones unmapped to nodes (palette=identity for them)\n",
                 mv1_path.c_str(), asset->mesh.BoneNodeMissing());

        // Calibration: fitted space (~2u centered) -> MV1 local space.
        float raw[6];
        asset->mesh.GetRawBounds(raw);
        XMMATRIX fit = asset->mesh.Fit();
        XMFLOAT3 fmn(1e30f, 1e30f, 1e30f), fmx(-1e30f, -1e30f, -1e30f);
        for(int i = 0; i < 8; ++i) {
            XMVECTOR p = XMVectorSet((i & 1) ? raw[3] : raw[0], (i & 2) ? raw[4] : raw[1],
                                     (i & 4) ? raw[5] : raw[2], 1.0f);
            p = XMVector3Transform(p, fit);
            XMFLOAT3 q;
            XMStoreFloat3(&q, p);
            fmn.x = (std::min)(fmn.x, q.x); fmn.y = (std::min)(fmn.y, q.y); fmn.z = (std::min)(fmn.z, q.z);
            fmx.x = (std::max)(fmx.x, q.x); fmx.y = (std::max)(fmx.y, q.y); fmx.z = (std::max)(fmx.z, q.z);
        }
        XMFLOAT3 fs(fmx.x - fmn.x, fmx.y - fmn.y, fmx.z - fmn.z);
        // MV1 space is engine space. Assimp hands over mesh vertices in the
        // FBX exporter's up-axis convention (these Mixamo rigs export Z-up:
        // raw y/z sizes are swapped w.r.t. MV1; the static path got MV1 space
        // for free because GameRender bakes the node hierarchy transform).
        // Fold the same swap into calibration ONLY (probe chain untouched).
        // (x,y,z) -> (x,z,-y): Blender "-90deg X" axis conversion.
        XMFLOAT3 fs2(fs.x, fs.z, fs.y);
        XMFLOAT3 ms, mc;
        float r[3] = { 1.0f, 1.0f, 1.0f };
        if(fbx_only) {
            // Phase 2-B (FBX-only): calibration from the per-model measured
            // config (Phase 2-A values), NOT from an MV1 reference mesh. Same
            // formula and matrix order as the MV1 path below; the config is
            // per-model. Missing/invalid = clear failure, never a guess.
            const FbxCalib* cfg = FindFbxCalibration(mv1_path);
            if(cfg == nullptr) {
                slog("FBX-ONLY FAIL %s: no calibration config -> registration failed\n", mv1_path.c_str());
                delete asset;
                return 0;
            }
            if(!(cfg->scale > 0.0f) || !std::isfinite(cfg->scale) ||
               !std::isfinite(cfg->cx) || !std::isfinite(cfg->cy) || !std::isfinite(cfg->cz)) {
                slog("FBX-ONLY FAIL %s: invalid calibration config scale=%.4f center=(%.3f,%.3f,%.3f)\n",
                     mv1_path.c_str(), cfg->scale, cfg->cx, cfg->cy, cfg->cz);
                delete asset;
                return 0;
            }
            r[0] = r[1] = r[2] = cfg->scale;
            mc = XMFLOAT3(cfg->cx, cfg->cy, cfg->cz);
            ms = XMFLOAT3(r[0] * fs2.x, r[1] * fs2.y, r[2] * fs2.z);    // implied MV1 size (log only)
        }
        else {
            XMFLOAT3 mmn, mmx;
            if(!mv1AABB(mv1_handle, mmn, mmx)) {
                slog("skip %s: mv1 reference mesh unavailable (calibration)\n", mv1_path.c_str());
                delete asset;
                return 0;
            }
            ms = XMFLOAT3(mmx.x - mmn.x, mmx.y - mmn.y, mmx.z - mmn.z);
            mc = XMFLOAT3((mmn.x + mmx.x) * 0.5f, (mmn.y + mmx.y) * 0.5f, (mmn.z + mmx.z) * 0.5f);
            if(std::abs(fs2.x) > 1e-3f && std::abs(ms.x) > 1e-3f) r[0] = ms.x / fs2.x;
            if(std::abs(fs2.y) > 1e-3f && std::abs(ms.y) > 1e-3f) r[1] = ms.y / fs2.y;
            if(std::abs(fs2.z) > 1e-3f && std::abs(ms.z) > 1e-3f) r[2] = ms.z / fs2.z;
        }
        // Aspect check only: uniform fit + target mismatch >2% = asset question.
        // (FBX-only uses a uniform config scale, so dev is always 0 here.)
        float rmean = (r[0] + r[1] + r[2]) * (1.0f / 3.0f);
        if(rmean > 1e-6f) {
            float dev = (std::max)({std::abs(r[0] - rmean), std::abs(r[1] - rmean), std::abs(r[2] - rmean)}) / rmean;
            if(dev > 0.02f)
                slog("WARNING %s: per-axis fit ratio deviates %.1f%% (%.4f/%.4f/%.4f)\n",
                      mv1_path.c_str(), dev * 100.0f, r[0], r[1], r[2]);
        }
        static const XMFLOAT4X4 g_swapYz(1.0f, 0.0f, 0.0f, 0.0f,
                                         0.0f, 0.0f, -1.0f, 0.0f,
                                         0.0f, 1.0f, 0.0f, 0.0f,
                                         0.0f, 0.0f, 0.0f, 1.0f);
        // Front axis: the raw FBX mesh front (raw +Y) maps opposite to the
        // MV1-baked engine front. AABB-based calibration cannot detect a
        // Y-axis 180deg turn (AABB invariant), so fold it here. Row-vector
        // order v*swap*Ry180*scale*trans: fit already centers the geometry
        // box at the origin, so Ry pivots on the character's own vertical
        // axis; scale (uniform per the aspect gate above) and the MV1-center
        // translation are unchanged.
        asset->cal = XMLoadFloat4x4(&g_swapYz) *
                     XMMatrixRotationY(XM_PI) *
                     XMMatrixScaling(r[0], r[1], r[2]) *
                     XMMatrixTranslation(mc.x, mc.y, mc.z);
        slog("cal %s fitted=(%.2f,%.2f,%.2f) swapped=(%.2f,%.2f,%.2f) mv1=(%.2f,%.2f,%.2f) r=(%.4f,%.4f,%.4f) center=(%.3f,%.3f,%.3f)\n",
             mv1_path.c_str(), fs.x, fs.y, fs.z, fs2.x, fs2.y, fs2.z, ms.x, ms.y, ms.z, r[0], r[1], r[2], mc.x, mc.y, mc.z);


        if(!ensureRendererInit()) {
            slog("skip %s: SkinnedRenderer init failed\n", mv1_path.c_str());
            delete asset;
            return 0;
        }
        asset->skinHandle = SkinnedRenderer::Get().LoadMesh(&asset->mesh);
        if(asset->skinHandle == 0) {
            slog("skip %s: SkinnedRenderer LoadMesh failed\n", mv1_path.c_str());
            delete asset;
            return 0;
        }
        g_assets[mv1_path].reset(asset);
        slog("asset registered: %s (skinHandle=%u clips=%u bones=%u unmappedBones=%u verts=%u)\n",
             mv1_path.c_str(), asset->skinHandle, asset->mesh.NumClips(), asset->mesh.BoneCount(),
             asset->mesh.BoneNodeMissing(), asset->mesh.VertexCount());
    }

    unsigned slot;
    if(!g_freeSlots.empty()) {
        slot = g_freeSlots.back();
        g_freeSlots.pop_back();
        g_insts[slot].gen += 1;    // invalidate any stale packed id
    }
    else {
        g_insts.emplace_back();
        slot = (unsigned)g_insts.size() - 1;
    }
    Instance& inst = g_insts[slot];
    inst.asset = asset;
    inst.recolor = XMFLOAT4(0.0f, 0.0f, 0.0f, 0.0f);
    inst.ctl.SetMesh(&asset->mesh);
    unsigned id = (inst.gen << 16) | (slot + 1);    // packed generation+slot
    slog("instance %u -> %s (live=%u slots=%u free=%u)\n", id, mv1_path.c_str(),
         activeCount(), (unsigned)g_insts.size(), (unsigned)g_freeSlots.size());
    return id;
}

void Release(unsigned id)
{
    Instance* inst = lookup(id);
    if(inst == nullptr)
        return;    // invalid/stale/double release = no-op (safe)
    inst->asset = nullptr;    // lookup() now fails; ctl keeps nothing GPU-owned
    inst->gen += 1;           // also invalidates this very id for re-release
    g_freeSlots.push_back((id & 0xFFFFu) - 1u);
    slog("release inst=%u (live=%u slots=%u free=%u)\n", id, activeCount(),
         (unsigned)g_insts.size(), (unsigned)g_freeSlots.size());
}

void SetClip(unsigned id, const char* name, float start_time, float blend_time)
{
    if(name == nullptr || name[0] == '\0')
        return;
    Instance* inst = lookup(id);
    if(inst == nullptr)
        return;
    auto it = inst->asset->clipByName.find(std::string(name));
    if(it == inst->asset->clipByName.end()) {
        if(g_loggedMissingClip.insert(std::string(name)).second)
            slog("UNMAPPED anim name '%s' (instance %u) -> last clip keeps playing\n", name, id);
        return;
    }
    inst->ctl.FadeTo(it->second, true, (double)blend_time);    // blend_time 0 = instant
    if(blend_time > 0.0f)
        slog("fade inst=%u clip='%s' blend=%.2fs\n", id, name, blend_time);
    if(start_time > 0.0f)
        inst->ctl.SetTime((double)start_time);
    inst->ctl.Play();
}

void SetLoop(unsigned id, bool loop)
{
    Instance* inst = lookup(id);
    if(inst != nullptr)
        inst->ctl.SetLoop(loop);
}

void SetPlaying(unsigned id, bool playing)
{
    Instance* inst = lookup(id);
    if(inst == nullptr)
        return;
    if(playing)
        inst->ctl.Play();
    else
        inst->ctl.Pause();
}

void HoldPose(unsigned id, const char* name, float time, const std::vector<std::string>& joints, float fade)
{
    Instance* inst = lookup(id);
    if(inst == nullptr)
        return;
    auto                       it = inst->asset->clipByName.find(std::string(name));
    std::vector<unsigned char> mask;
    if(it == inst->asset->clipByName.end() || !inst->asset->mesh.BuildSubtreeMask(joints, mask)) {
        if(g_loggedMissingClip.insert("pose:" + std::string(name)).second)
            slog("HoldPose '%s' ignored (instance %u): unknown clip or joint\n", name, id);
        return;
    }
    inst->ctl.SetLayer(it->second, (double)time, mask, fade);
}

void ReleasePose(unsigned id, float fade)
{
    Instance* inst = lookup(id);
    if(inst != nullptr)
        inst->ctl.ClearLayer(fade);
}

void Update(unsigned id, float dt)
{
    Instance* inst = lookup(id);
    if(inst != nullptr)
        inst->ctl.Update(dt);
}

//! @brief Phase 2-B (FBX-only): playback state from the native controller.
//!        With no DxLib Animation the controller IS the animation logic
//!        source, so ComponentModel queries these instead of Animation.
//!        Same meaning as Animation::isPlaying()/isPaused(). Stale id = false.
bool IsPlaying(unsigned id)
{
    Instance* inst = lookup(id);
    return inst != nullptr && inst->ctl.IsPlaying();
}

bool IsPaused(unsigned id)
{
    Instance* inst = lookup(id);
    return inst != nullptr && !inst->ctl.IsPlaying();
}

void SetRecolor(unsigned id, const float3& color, float strength)
{
    Instance* inst = lookup(id);
    if(inst != nullptr)
        inst->recolor = XMFLOAT4(color.x, color.y, color.z, strength);
}

void Add(unsigned id, const matrix& world)
{
    if(!g_flag || lookup(id) == nullptr)
        return;
    g_draws.push_back({ id, loadXM(world) });
}

bool HasPending()
{
    return !g_draws.empty();
}

void DrawInto(const XMMATRIX& view, const XMMATRIX& proj, const XMFLOAT3& eye,
              std::vector<TransparentEntry>& out)
{
    if(g_draws.empty())
        return;

    // E4 night28 (transparent queue): opaque entries draw NOW (all opaque must
    // complete before any blended pixel); semi-transparent ones are collected
    // for the caller's merged back-to-front sort (static + skinned together).
    for(const DrawEntry& d : g_draws) {
        Instance* inst = lookup(d.id);    // stale entry (destroyed in-frame) skips
        if(inst == nullptr || inst->asset->skinHandle == 0)
            continue;
        Asset& asset = *inst->asset;
        const float op = asset.opacity;
        if(op <= 0.001f)
            continue;    // fully transparent: skipped entirely (night28)
        if(op >= 0.995f) {
            const std::vector<XMFLOAT4X4>& pal = inst->ctl.Palette();
            if(pal.empty())
                continue;
            drawInstance(asset, inst->recolor, pal, d.world, 1.0f, view, proj, eye, true);
            continue;
        }
        XMFLOAT4X4 wm;
        XMStoreFloat4x4(&wm, d.world);    // row-vector: row 4 = world translation
        const float dx = wm._41 - eye.x, dy = wm._42 - eye.y, dz = wm._43 - eye.z;
        out.push_back({ d.id, d.world, dx * dx + dy * dy + dz * dz });
    }
    g_draws.clear();
}

void DrawTransEntry(unsigned id, const XMMATRIX& world, const XMMATRIX& view,
                    const XMMATRIX& proj, const XMFLOAT3& eye)
{
    // Caller has bound alpha blend; SkinnedRenderer picks its no-write DS.
    Instance* inst = lookup(id);
    if(inst == nullptr || inst->asset->skinHandle == 0)
        return;
    const std::vector<XMFLOAT4X4>& pal = inst->ctl.Palette();
    if(pal.empty())
        return;
    Asset& asset = *inst->asset;
    if(asset.opacity <= 0.001f)
        return;
    drawInstance(asset, inst->recolor, pal, world, asset.opacity, view, proj, eye, false);
}

void DrawDepthPass(const XMMATRIX& lightViewProj)
{
    // E4 night30: same queue/palette selection as DrawInto's opaque branch,
    // but depth-only and WITHOUT consuming the queue (DrawInto still runs).
    for(const DrawEntry& d : g_draws) {
        Instance* inst = lookup(d.id);
        if(inst == nullptr || inst->asset->skinHandle == 0)
            continue;
        Asset& asset = *inst->asset;
        if(asset.opacity < 0.995f)
            continue;    // semi/fully transparent entries do not cast (scope)
        const std::vector<XMFLOAT4X4>& pal = inst->ctl.Palette();
        if(pal.empty())
            continue;
        SkinnedRenderer::Get().DrawDepth(asset.skinHandle, pal,
                                         XMMatrixMultiply(asset.cal, d.world), lightViewProj);
    }
}

}    // namespace NativeSkinnedRegistry
