//---------------------------------------------------------------------------
//! @file   NativeSkinnedRegistry.h
//! @brief  Stage4 E4-B: native(skinned/animated model) draw registry for the
//!         DxLib path. ASCII only. DEFAULT since Stage4 promotion (opt out with
//!         `--no-native-skinned` = old MV1+MV1AttachAnim path). Companion of
//!         NativeModelRegistry (static); separate registry on purpose: skinned
//!         models own an AnimationController per instance, static ones do not.
//!
//! Asset source = the game's own assets: mesh = "<model>.fbx" sibling of the
//! .mv1 via SkinnedMesh; anim clips = "<Anims/X>.fbx" siblings of the
//! .mv1 files listed in ComponentModel's Animation::Desc, appended by
//! SkinnedMesh::LoadAnimation and matched to joints BY NODE NAME (no index
//! guessing; unmapped channels/bones are logged and abort registration).
//!
//! Update flow: ComponentModel::Update mirrors the DxLib animation state into
//! the per-instance AnimationController (DxLib animation remains the logic
//! source; game logic untouched). Draw only enqueues; the actual draw happens
//! inside NativeModelRegistry::DrawPass (E0 sandwich), after the static pass,
//! through SkinnedRenderer (CPU skinning, fixed chain raw*palette*fit*model).
//!
//! Per-asset calibration maps the SkinnedMesh fit space (~2 units centered)
//! into the MV1 local space (measured from the MV1 reference mesh), so the
//! native character occupies the same local volume as the MV1 one.
//---------------------------------------------------------------------------
#pragma once

#include <string>
#include <vector>
#include <utility>

#include <System/VectorMath.h>
#include <DirectXMath.h>

namespace NativeSkinnedRegistry {

//! @brief native skinned path enabled? (--native-skinned present)
bool Enabled();

//! @brief register an animated model instance for native draw.
//! @param mv1_path  engine model path (e.g. ".../Player1.mv1")
//! @param mv1_handle initialized DxLib MV1 handle (for size/position calibration);
//!                  <=0 = FBX-only (Phase 2-B): no MV1 asset, calibration from
//!                  the per-model measured config instead of an MV1 mesh
//! @param anims     (game name, mv1 anim path) pairs from Animation::Desc
//! @return instance id (0 = keep DxLib path; reason is logged)
unsigned TryRegister(const std::string& mv1_path, int mv1_handle,
                     const std::vector<std::pair<std::string, std::string>>& anims);

//! @brief E4-E lifetime: unregister an instance (called from ComponentModel
//!        dtor). CPU-only (no GPU resource owned per instance). Idempotent;
//!        stale/double/freed ids are ignored. Packed id = (gen<<16)|(slot+1):
//!        slot reuse never re-accepts an old id (generation mismatch).
void Release(unsigned id);

//! @brief live instance count (lifetime telemetry / before-after check).
unsigned ActiveCount();

//! @brief mirror: animation (re)start from the game (name from Desc).
//!        Unmapped names are logged once and ignored (last clip keeps playing).
//! Switch the instance's clip by GAME NAME (never by index guess).
//! blend_time (E4-C-D): cross-fade seconds; 0 = instant (SetClip).
void SetClip(unsigned id, const char* name, float start_time, float blend_time = 0.0f);
void SetLoop(unsigned id, bool loop);
void SetPlaying(unsigned id, bool playing);

//! @brief Hold a fixed pose (clip by GAME NAME at `time` seconds) over the named
//!        joints and everything below them while the current clip keeps playing.
//! @param fade seconds to blend the pose in
void HoldPose(unsigned id, const char* name, float time, const std::vector<std::string>& joints, float fade);
//! @brief Release the held pose, blending it out over `fade` seconds.
void ReleasePose(unsigned id, float fade);

//! @brief Phase 2-B (FBX-only): playback state from the native controller.
//!        With no DxLib Animation the controller IS the animation logic
//!        source, so ComponentModel queries these instead of Animation.
//!        Same meaning as Animation::isPlaying()/isPaused(). Stale id = false.
bool IsPlaying(unsigned id);
bool IsPaused(unsigned id);

//! @brief mirror: advance this instance's controller (called from Update).
void Update(unsigned id, float dt);

//! @brief replace the blue parts of the base texture with a linear color.
//! @param strength 0 = original look, 1 = fully replaced
void SetRecolor(unsigned id, const float3& color, float strength);

//! @brief queue one skinned draw for the current frame.
void Add(unsigned id, const matrix& world);

//! @brief anything queued this frame? (lets the static pass open its sandwich
//!        even when the static models pass is inert (--no-native-models)
//!        but skinned queued draws)
bool HasPending();

//! @brief E4 night28 (transparent queue): draw all queued OPAQUE skinned
//!        entries immediately, and report the queued semi-transparent ones in
//!        `out` (world + squared eye distance + opacity) for the caller to
//!        merge with the static transparent list and sort back-to-front as ONE
//!        queue. Fully transparent (opacity <= 0.001) entries are dropped.
//!        eye = current camera position (same convention as the static pass).
//!        Clears the queue. Called from NativeModelRegistry::DrawPass with
//!        HDR RTV/DSV/viewport + opaque blend already bound.
struct TransparentEntry {
    unsigned         id;      // live packed instance id (validated at collect)
    DirectX::XMMATRIX world;   // queued world matrix
    float            dist2;   // squared eye -> center distance
};
void DrawInto(const DirectX::XMMATRIX& view, const DirectX::XMMATRIX& proj,
              const DirectX::XMFLOAT3& eye,
              std::vector<TransparentEntry>& out);

//! @brief E4 night28: draw one transparent entry collected earlier. The caller
//!        must have bound alpha-blend + no-depth-write OM state before the
//!        loop; SkinnedRenderer selects its own no-write DS. opacity comes
//!        from the asset, so stale ids / opacity changes stay consistent.
void DrawTransEntry(unsigned id, const DirectX::XMMATRIX& world,
                    const DirectX::XMMATRIX& view, const DirectX::XMMATRIX& proj,
                    const DirectX::XMFLOAT3& eye);

//! @brief E4 night30 (dev flag --native-shadow): draw all queued OPAQUE
//!        skinned entries depth-only into the shadow map currently bound by
//!        ShadowRenderer::BeginPass, using each instance's live palette (so
//!        casts follow the same animation). The draw queue is NOT consumed -
//!        DrawInto runs afterwards exactly as before. Semi-transparent and
//!        fully transparent entries are not cast (documented scope).
void DrawDepthPass(const DirectX::XMMATRIX& lightViewProj);

}    // namespace NativeSkinnedRegistry
