#pragma once

// ASCII-only.
// Stage4 E1: native DX11 effects (ParticleManager) wired into the normal game
// flow (DEFAULT since Stage4 promotion; opt out with --no-native-effects).
// This layer only bridges the existing ParticleManager to the game's HDR render pass and game camera; it
// creates no device/swapchain and leaves the DxLib draw/input/collision path
// untouched. E0 sandwich rule preserved (RenderVertex -> own OM -> draw ->
// RefreshDxLibDirect3DSetting) exactly like NativeModelRegistry / DebugDraw3D.

#include "NativeCircle.h"
#include "NativeLights.h"
#include "NativeRibbon.h"
#include "NativeSky.h"
#include "NativeSphere.h"
#include "NativeWall.h"

#include <DirectXMath.h>
#include <string>

class Texture;

namespace NativeEffects {

//! flag state (default ON since Stage4 promotion; --no-native-effects = OFF).
bool Enabled();

//! One-time safe init on the shared (borrowed) DxLib device.
void Init();

//! Advance the simulation with the game delta (skips while the scene is paused).
void Update(float dt);

//! Draw live billboards into the HDR target using the game camera.
void DrawPass(Texture* hdr_rt);

//! Light up the surroundings this frame only (call every frame while visible).
void DrawLight(const PointLight& light);

//! Lights cast on the scene by the effects of this frame (call before DrawPass).
std::vector<PointLight> CollectLights();

//! Drop all live particles/emitters (scene change / safety).
void Reset();

//! Disable the particle system at shutdown.
void Shutdown();

//! ComponentEffect native seam helpers (no .efk parsing):
int LoadPreset(const std::string& path);                                    // preset handle
int Play(int preset_handle, const DirectX::XMFLOAT3& pos, float scale);     // burst instance
void SetPosition(int instance, const DirectX::XMFLOAT3& pos);               // move a looping instance
void SetAxis(int instance, const DirectX::XMFLOAT3& axis);                  // turn a looping instance (unit vector, default up)
void Stop(int instance);                                                    // stop emitting (live particles fade out)
bool IsPlaying(int instance);                                               // false once stopped, expired or reset by a scene change

//! Draw a translucent sphere this frame only (call every frame while visible).
void DrawSphere(const SphereLook& look);

//! Draw a flat magic circle this frame only (call every frame while visible).
void DrawCircle(const CircleLook& look);

//! Draw a round energy wall this frame only (call every frame while visible).
void DrawWall(const WallLook& look);

//! Draw a glowing or dark ribbon this frame only (call every frame while visible).
void DrawRibbon(const RibbonLook& look);

//! Start a translucent dome that swells from the center to `radius` and fades,
//! with a bright ring where it meets the ground (shows a blast range).
void PlayDome(const DirectX::XMFLOAT3& center, float radius, float ground_y,
              const DirectX::XMFLOAT3& color = { 1.0f, 0.62f, 0.25f });

//! Start a thin bubble that snaps out from the center to `radius` and vanishes (shows a hard hit).
void PlayShock(const DirectX::XMFLOAT3& center, float radius);

//! Draw the night sky behind this frame (call every frame while visible).
void DrawSky(const SkyLook& look);

}    // namespace NativeEffects
