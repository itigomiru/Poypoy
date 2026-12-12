// ASCII-only.
// EffekseerForDXLib-compatible shims (Stage 1/2) routed to ParticleManager.
// Effekseer is removed. The seam's Load/Play/Stop/Set* calls drive ParticleManager.
// ParticleManager is DISABLED by default, so the working DxLib game is unchanged:
// Play spawns nothing and returns an inert instance id. When Stage 4 enables it and
// the DX11 loop calls ParticleManager::Update(dt)/Render(...), effects run.
// The legacy Update/Draw hooks stay no-ops: real-time advance and drawing use the
// ParticleManager API called by the Stage 4 DX11 renderer (needs device/context/camera).

#include "System/Graphics/ParticleManager.h"
#include "System/Utils/DxCoexistLayer.h"

int  Effekseer_Init(int max_instance) { (void)max_instance; return 0; }
void Effkseer_End() {}
void Effekseer_SetGraphicsDeviceLostCallbackFunctions() {}
void Effekseer_Sync3DSetting() {}
// Stage4 E0: the coexistence layer (native DX11 on the DxLib device) ticks its
// simulation here and draws in the legacy Draw hook position. Inert unless
// --dx11-coexist initialized it. Everything else stays a no-op.
void UpdateEffekseer3D() { DxCoexistLayer::Update(); }
void DrawEffekseer3D()   { DxCoexistLayer::Draw(); }

int  LoadEffekseerEffect(const char* path) { return ParticleManager::Get().Load(path); }
int  LoadEffekseerEffect(const wchar_t* path) { return ParticleManager::Get().Load(path); }
void DeleteEffekseerEffect(int handle) { ParticleManager::Get().Delete(handle); }
int  PlayEffekseer3DEffect(int effect_handle) { return ParticleManager::Get().Play(effect_handle, 0.0, 0.0, 0.0, 1.0); }
void StopEffekseer3DEffect(int handle) { ParticleManager::Get().Stop(handle); }
void SetPosPlayingEffekseer3DEffect(int handle, double x, double y, double z) { ParticleManager::Get().SetPos(handle, x, y, z); }
void SetScalePlayingEffekseer3DEffect(int handle, double x, double y, double z) { ParticleManager::Get().SetScale(handle, x, y, z); }
void SetRotationPlayingEffekseer3DEffect(int handle, double x, double y, double z) { ParticleManager::Get().SetRotation(handle, x, y, z); }
void SetSpeedPlayingEffekseer3DEffect(int handle, double speed) { ParticleManager::Get().SetSpeed(handle, speed); }
int  IsEffekseer3DEffectPlaying(int handle) { return ParticleManager::Get().IsPlaying(handle); }
