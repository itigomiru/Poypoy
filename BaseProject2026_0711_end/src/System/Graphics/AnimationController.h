#pragma once
//---------------------------------------------------------------------------
//! @file   AnimationController.h
//! @brief  Skinned animation playback controller for the Stage4 DX11 path.
//!
//! Drives one clip of a SkinnedMesh: clip selection, playback speed, looping,
//! pause/resume, time seek and clip switching. Owns a cached bone palette so a
//! renderer can draw without recomputing every frame.
//---------------------------------------------------------------------------
#include <DirectXMath.h>
#include <vector>
#include "System/Graphics/SkinnedMesh.h"

class AnimationController {
public:
    AnimationController() = default;

    //! Bind the mesh to animate. Resets to clip 0 at time 0, playing.
    void SetMesh(const SkinnedMesh* mesh);
    const SkinnedMesh* Mesh() const { return mesh_; }

    // clip selection
    unsigned Clip() const { return clip_; }
    void SetClip(unsigned index, bool restart = true);
    //! E4-C-D: cross-fade to a clip over blendDur seconds of playback
    //! (0 = instant = SetClip). The outgoing clip keeps advancing (looped)
    //! until the fade completes; palettes blend per-joint in TRS space.
    void FadeTo(unsigned index, bool restart, double blendDur);
    bool     IsBlending() const { return blending_; }
    float    BlendWeight() const { return blendW_; }   // 0=old pose, 1=new
    unsigned PrevClip() const { return fromClip_; }
    unsigned NumClips() const { return mesh_ ? mesh_->NumClips() : 0u; }

    // playback state
    bool IsPlaying() const { return playing_; }
    void Play()  { playing_ = true;  }
    void Pause() { playing_ = false; }
    void Stop();                       // pause + rewind to 0

    // speed (multiplier; 1.0 = normal, 0.5 = half, >1 = faster)
    float Speed() const { return speed_; }
    void SetSpeed(float speed);

    // looping
    bool Loop() const { return loop_; }
    void SetLoop(bool loop) { loop_ = loop; }

    //! Hold a fixed pose over some joints, fading in over fadeSec.
    void SetLayer(unsigned clip, double time, const std::vector<unsigned char>& mask, float fadeSec);
    //! Fade the held pose out over fadeSec.
    void ClearLayer(float fadeSec);

    // time (seconds)
    double Time() const { return time_; }
    void SetTime(double t);
    double Duration() const { return (mesh_ && clip_ < mesh_->NumClips()) ? mesh_->ClipDuration(clip_) : 0.0; }

    //! Advance playback by dt (only if playing). Wraps when looping, clamps otherwise.
    void Advance(float dt);
    //! Advance + rebuild the bone palette cache.
    void Update(float dt);
    const std::vector<DirectX::XMFLOAT4X4>& Palette() const { return palette_; }

private:
    void RefreshPalette() const;

    const SkinnedMesh* mesh_ = nullptr;
    unsigned clip_ = 0;
    float    speed_ = 1.0f;
    double   time_ = 0.0;
    bool     loop_ = true;
    bool     playing_ = true;
    // E4-C-D cross-fade state (blend target is clip_/time_, source is from*)
    bool     blending_ = false;
    unsigned fromClip_ = 0;
    double   fromTime_ = 0.0;
    double   blendT_   = 0.0;
    double   blendDur_ = 0.0;
    float    blendW_   = 1.0f;
    PoseLayer layer_;
    float     layerTarget_ = 0.0f;     // weight the layer is moving to
    float     layerFade_   = 0.0f;     // seconds for a full 0 <-> 1 change
    mutable std::vector<DirectX::XMFLOAT4X4> palette_;
};
