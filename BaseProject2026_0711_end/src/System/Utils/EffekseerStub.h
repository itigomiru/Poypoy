#pragma once

// ASCII-only.
// Minimal EffekseerForDXLib-compatible declarations.
// Stage 1: Effekseer is removed. These shims let every existing call site
// (WinMain init/loop, ComponentEffect, Sample scenes) keep compiling and
// running with visual effects disabled, without touching Game logic.
// The same seam is intended to host the custom particle system in a later stage.

int  Effekseer_Init(int max_instance);
void Effkseer_End();             // EffekseerForDXLib uses the typo'd name Effkseer_End
void Effekseer_SetGraphicsDeviceLostCallbackFunctions();
void Effekseer_Sync3DSetting();
void UpdateEffekseer3D();
void DrawEffekseer3D();

int  LoadEffekseerEffect(const char* path);
int  LoadEffekseerEffect(const wchar_t* path);
void DeleteEffekseerEffect(int handle);
int  PlayEffekseer3DEffect(int effect_handle);
void StopEffekseer3DEffect(int handle);
void SetPosPlayingEffekseer3DEffect(int handle, double x, double y, double z);
void SetScalePlayingEffekseer3DEffect(int handle, double x, double y, double z);
void SetRotationPlayingEffekseer3DEffect(int handle, double x, double y, double z);
void SetSpeedPlayingEffekseer3DEffect(int handle, double speed);
int  IsEffekseer3DEffectPlaying(int handle);
