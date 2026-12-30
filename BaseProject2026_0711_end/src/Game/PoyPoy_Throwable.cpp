//---------------------------------------------------------------------------
//!	@file	PoyPoy_Throwable.cpp
//! @brief	PoyPoy_Throwable
//---------------------------------------------------------------------------

#include "PoyPoy_Throwable.h"
#include "Component/ComponentPsycho.h"
#include "PoyPoy_Shards.h"
#include "PoyPoy_Sound.h"
#include "PoyPoy_Params.h"
#include <System/Component/ComponentCollisionCapsule.h>
#include <System/Component/ComponentCollisionSphere.h>
#include <System/Component/ComponentModel.h>
#include <algorithm>

namespace PoyPoy {
//! @brief 初期化
//! @return 初期化終了
bool Throwable::Init()
{
    return Super::Init();
}

//! @brief Params.ini の値の読み込み(書かれていない項目は今の値のまま)
void Throwable::LoadParams(const char* section)
{
    throw_speed_   = Params::Get(section, "ThrowSpeed", throw_speed_, 0.1f);
    weight_        = Params::Get(section, "Weight", weight_, 0.1f);
    bounce_        = Params::Get(section, "Bounce", bounce_, 0.0f, 1.0f);
    friction_      = Params::Get(section, "Friction", friction_, 0.0f);
    gravity_accel_ = Params::Get(section, "Gravity", gravity_accel_, 0.1f);
    spin_          = Params::Get(section, "Spin", spin_, 0.0f);
    damage_        = Params::Get(section, "Damage", damage_, 0.0f);
    lift_time_     = Params::Get(section, "LiftTime", lift_time_, -1.0f);
    meteor_radius_ = Params::Get(section, "MeteorRadius", meteor_radius_, 0.1f);
    max_throws_    = static_cast<int>(Params::Get(section, "MaxThrows", static_cast<float>(max_throws_), 0.0f));
}

//! @brief 破壊処理(破片を散らして消える)
void Throwable::Break()
{
    // 当たり多重で複数回呼ばれても一回だけ壊れる
    if(broken_)
        return;
    broken_ = true;

    FinishPsychoShot();
    Shards::Spawn(*this);
    Sound::Play(Sound::SE::Break);
    Scene::Object::Release(SharedThis());
}

void Throwable::FinishPsychoShot()
{
    if(auto shot = GetComponent<ComponentPsychoShot>())
        shot->OnOwnerBroken();
}

//! @brief 場所を取る範囲の取得
Throwable::Footprint Throwable::GetFootprint() const
{
    const matrix world = GetWorldMatrix();
    Footprint    foot;
    foot.start = foot.end = world.translate();

    // カプセルは原点が端にあり、長さに両端の丸みを含む
    if(auto capsule = GetComponent<ComponentCollisionCapsule>()) {
        const float3 axis = normalize(float3(world._21, world._22, world._23));
        foot.radius       = capsule->GetRadius();
        foot.end          = foot.start + axis * (std::max)(capsule->GetHeight() - foot.radius, foot.radius);
        foot.start       += axis * foot.radius;
    }
    else if(auto sphere = GetComponent<ComponentCollisionSphere>())
        foot.radius = sphere->GetRadius();

    foot.radius *= footprint_rate_;
    return foot;
}

//! @brief 拾えることが分かるように目立たせる(モデルを縁取る)
void Throwable::Highlight(const float3& color)
{
    if(auto mdl = GetComponent<ComponentModel>())
        mdl->OutlineOnce(color);
}

//! @brief 魔法陣から抜け出してくる途中の見た目にする
void Throwable::SetEmerging(float height, bool visible)
{
    if(auto mdl = GetComponent<ComponentModel>()) {
        mdl->SetClipAbove(height);
        mdl->SetStatus(Component::StatusBit::NoDraw, !visible);
    }
}

//! @brief 魔法陣から抜け出し終わって、いつもの見た目に戻す
void Throwable::FinishEmerging()
{
    if(auto mdl = GetComponent<ComponentModel>()) {
        mdl->ClearClipAbove();
        mdl->SetStatus(Component::StatusBit::NoDraw, false);
    }
}

}    // namespace PoyPoy
