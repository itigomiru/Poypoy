#pragma once

// ASCII-only.
// Stage4 E1: native DX11 effects (ParticleManager) wired into the normal game
// flow (DEFAULT since Stage4 promotion; opt out with --no-native-effects).
// This layer only bridges the existing ParticleManager to the game's HDR render pass and game camera; it
// creates no device/swapchain and leaves the DxLib draw/input/collision path
// untouched. E0 sandwich rule preserved (RenderVertex -> own OM -> draw ->
// RefreshDxLibDirect3DSetting) exactly like NativeModelRegistry / DebugDraw3D.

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

//! Drop all live particles/emitters (scene change / safety).
void Reset();

//! Disable the particle system at shutdown.
void Shutdown();

//! ComponentEffect native seam helpers (no .efk parsing):
int LoadPreset(const std::string& path);                                    // preset handle
int Play(int preset_handle, const DirectX::XMFLOAT3& pos, float scale);     // burst instance

}    // namespace NativeEffects
