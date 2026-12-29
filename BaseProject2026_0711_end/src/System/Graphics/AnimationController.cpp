//---------------------------------------------------------------------------
//! @file   AnimationController.cpp
//! @brief  Skinned animation playback controller (see AnimationController.h).
//!         ASCII comments only.
//---------------------------------------------------------------------------
#include "System/Graphics/AnimationController.h"
#include "System/Graphics/SkinnedMesh.h"

#include <algorithm>
#include <cmath>

void AnimationController::SetMesh(const SkinnedMesh* mesh)
{
    mesh_ = mesh;
    clip_ = 0;
    speed_ = 1.0f;
    time_ = 0.0;
    loop_ = true;
    playing_ = true;
    palette_.clear();
    blending_ = false;
    fromClip_ = 0;
    fromTime_ = 0.0;
    blendT_ = 0.0;
    blendDur_ = 0.0;
    blendW_ = 1.0f;
    layer_ = PoseLayer();
    layerTarget_ = 0.0f;
    layerFade_ = 0.0f;
}

void AnimationController::SetLayer(unsigned clip, double time, const std::vector<unsigned char>& mask, float fadeSec)
{
    layer_.clip = clip;
    layer_.time = time;
    layer_.mask = mask;
    layerTarget_ = 1.0f;
    layerFade_ = fadeSec;
}

void AnimationController::ClearLayer(float fadeSec)
{
    layerTarget_ = 0.0f;
    layerFade_ = fadeSec;
}

void AnimationController::SetClip(unsigned index, bool restart)
{
    FadeTo(index, restart, 0.0);
}

void AnimationController::FadeTo(unsigned index, bool restart, double blendDur)
{
    if (!mesh_ || mesh_->NumClips() == 0) return;
    if (index >= mesh_->NumClips()) index = mesh_->NumClips() - 1;
    if (blendDur <= 1e-6) {
        clip_ = index;
        if (restart) time_ = 0.0;
        blending_ = false;
        RefreshPalette();
        return;
    }
    // If a fade is already running, its current target becomes the new source.
    fromClip_ = clip_;
    fromTime_ = time_;
    clip_ = index;
    if (restart) time_ = 0.0;
    blendT_    = 0.0;
    blendDur_  = blendDur;
    blendW_    = 0.0f;
    blending_  = true;
    playing_   = true;    // a fade implies playback
    RefreshPalette();
}

void AnimationController::Stop()
{
    playing_ = false;
    time_ = 0.0;
    blending_ = false;
    RefreshPalette();
}

void AnimationController::SetSpeed(float speed)
{
    if (speed < 0.0f) speed = 0.0f;
    speed_ = speed;
}

void AnimationController::SetTime(double t)
{
    if (t < 0.0) t = 0.0;
    double dur = Duration();
    if (dur > 1e-9) {
        if (loop_) { t = fmod(t, dur); }
        else if (t > dur) t = dur;
    }
    time_ = t;
    RefreshPalette();
}

void AnimationController::Advance(float dt)
{
    if (!mesh_ || !playing_) return;
    time_ += (double)dt * (double)speed_;
    double dur = Duration();
    if (dur > 1e-9) {
        if (loop_) {
            while (time_ >= dur) time_ -= dur;
            while (time_ < 0.0)  time_ += dur;
        } else if (time_ >= dur) {
            time_ = dur;
            playing_ = false;
        }
    } else {
        time_ = 0.0;
    }
    // E4-C-D: keep the outgoing clip advancing while the fade runs, then end.
    if (blending_) {
        double durA = mesh_->ClipDuration(fromClip_);
        fromTime_ += (double)dt * (double)speed_;
        if (durA > 1e-9) {
            if (loop_) {
                while (fromTime_ >= durA) fromTime_ -= durA;
                while (fromTime_ < 0.0)   fromTime_ += durA;
            } else if (fromTime_ > durA) {
                fromTime_ = durA;
            }
        }
        blendT_ += (double)dt;
        float w = (blendDur_ > 1e-6) ? (float)(blendT_ / blendDur_) : 1.0f;
        if (w >= 1.0f) {
            w = 1.0f;
            blending_ = false;
            fromClip_ = clip_;
            if (!playing_) time_ = dur;    // non-loop target finished during fade
        }
        blendW_ = w;
    }
}

void AnimationController::Update(float dt)
{
    Advance(dt);
    const float step = (layerFade_ > 1e-6f) ? dt / layerFade_ : 1.0f;
    if (layer_.weight < layerTarget_) layer_.weight = (std::min)(layer_.weight + step, layerTarget_);
    else                              layer_.weight = (std::max)(layer_.weight - step, layerTarget_);
    RefreshPalette();
}

void AnimationController::RefreshPalette() const
{
    if (!mesh_) { palette_.clear(); return; }
    if (blending_)
        mesh_->BuildPaletteBlend(fromClip_, fromTime_, clip_, time_, blendW_, palette_, &layer_);
    else if (layer_.weight > 0.0f)
        mesh_->BuildPaletteBlend(clip_, time_, clip_, time_, 1.0f, palette_, &layer_);
    else
        mesh_->BuildPalette(clip_, time_, palette_);
}
