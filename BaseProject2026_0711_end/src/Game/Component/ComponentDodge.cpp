//---------------------------------------------------------------------------
//! @file   ComponentDodge.cpp
//! @brief  前転回避コンポーネント
//---------------------------------------------------------------------------
#pragma once
#include <Game/Component/ComponentDodge.h>
#include <Game/Component/ComponentKnockback.h>
#include <Game/Component/ComponentCrouch.h>
#include <Game/Component/ComponentPickUp.h>
#include <Game/Component/ComponentStateIdleWalk.h>
#include <Game/PoyPoy_Sound.h>
#include <System/Input/InputKey.h>

namespace {
constexpr float ROLL_START = 1.5f;    //!< 前転の始めの速さ(平均の速さに対する倍率)
constexpr float ROLL_END   = 0.5f;    //!< 前転の終わりの速さ(同上)
}    // namespace

void ComponentDodge::Init()
{
    __super::Init();

    SetName<Component>("Dodge");

    // 前転開始時の正面取得用のモデルを覚えておく
    if(auto mdl = GetOwner()->GetComponent<ComponentModel>())
        mdl_ = mdl;
}

void ComponentDodge::Update()
{
    __super::Update();

    auto owner = GetOwner();

    if(!GetStatus(StatusBit::Enable)) {
        dodging_ = false;
        return;
    }

    if(!dodging_) {
        cooldown_left_ = (std::max)(cooldown_left_ - GetDeltaTime(), 0.0f);
        if(Input::IsKeyDown(key_dodge_) && CanDodge())
            StartDodge();
        return;
    }

    // ノックバックを食らうか、しゃがみが入ったら、前転を中止して移動を譲る(自分で付与した無敵時間では中止しない)
    auto knock  = owner->GetComponent<ComponentKnockback>();
    auto crouch = owner->GetComponent<ComponentCrouch>();
    if((knock && knock->IsKnockingBack()) || (crouch && crouch->IsCrouching())) {
        dodging_ = false;
        return;
    }

    roll_left_ -= GetDeltaTime();
    if(roll_left_ <= 0.0f) {
        dodging_ = false;
        return;
    }

    // 飛び出しを速く、終わりを遅くする(平均すると roll_speed_ になる)
    const float rate = ROLL_START + (ROLL_END - ROLL_START) * (1.0f - roll_left_ / roll_time_);
    owner->AddTranslate(roll_dir_ * (roll_speed_ * rate), true);

    // 前転中は前進の見た目に歩いてもらう
    if(auto mdl = mdl_.lock())
        mdl->PlayAnimationNoSame("walk", true);
}

bool ComponentDodge::CanDodge() const
{
    if(dodging_ || cooldown_left_ > 0.0f)
        return false;

    auto knock  = GetOwner()->GetComponent<ComponentKnockback>();
    auto crouch = GetOwner()->GetComponent<ComponentCrouch>();
    if((knock && knock->IsKnockingBack()) || (crouch && crouch->IsCrouching()))
        return false;

    // 物や相手を持っている間と、投げた直後の硬直中は使えない
    auto pick_up = GetOwner()->GetComponent<ComponentPickUp>();
    return !pick_up || !(pick_up->GetHeld() || pick_up->GetHeldCharacter() || pick_up->IsStunned());
}

float ComponentDodge::GetReadyRate() const
{
    if(dodging_)
        return 0.0f;
    return cooldown_ > 0.0f ? 1.0f - cooldown_left_ / cooldown_ : 1.0f;
}

void ComponentDodge::StartDodge()
{
    // 移動キーを押していればその方向へ、押していなければ体の向いている方向へ転がる
    roll_dir_ = {0.0f, 0.0f, 0.0f};
    if(auto walk = GetOwner()->GetComponent<ComponentStateIdleWalk>())
        roll_dir_ = walk->GetInputDirection();
    auto mdl = mdl_.lock();
    if((float)length(roll_dir_) <= 0.0f && mdl) {
        roll_dir_   = -mdl->GetWorldVectorAxisZ();
        roll_dir_.y = 0.0f;
    }
    roll_dir_ = (float)length(roll_dir_) > 0.0f ? normalize(roll_dir_) : float3(0.0f, 0.0f, -1.0f);
    if(auto walk = GetOwner()->GetComponent<ComponentStateIdleWalk>())
        walk->FaceTo(roll_dir_);

    PoyPoy::Sound::Play(PoyPoy::Sound::SE::Dodge);
    dodging_       = true;
    roll_left_     = roll_time_;
    cooldown_left_ = cooldown_;

    // 押してから無敵時間を与える(点滅なし。無敵時間が切れた後に当たれば通常通りノックバックする)
    if(auto knock = GetOwner()->GetComponent<ComponentKnockback>())
        knock->StartSilentInvincible(invincible_time_);
}

void ComponentDodge::GUI()
{
    __super::GUI();

    // GUI内に出現させる
    ImGui::Begin(GetOwner()->GetName().data());
    {
        ImGui::Separator();
        if(ImGui::TreeNode("Dodge")) {
            // 有効/無効
            bool enable = GetStatus(StatusBit::Enable);
            if(ImGui::Checkbox(u8"有効", &enable))
                SetStatus(StatusBit::Enable, enable);

            ImGui::Text(u8"前転中: %s", dodging_ ? u8"はい" : u8"いいえ");
            ImGui::SliderFloat(u8"前転速度", &roll_speed_, 0.0f, 2.0f);
            ImGui::SliderFloat(u8"前転時間", &roll_time_, 0.05f, 1.0f);
            ImGui::SliderFloat(u8"無敵時間", &invincible_time_, 0.0f, 1.0f);
            ImGui::SliderFloat(u8"待ち時間", &cooldown_, 0.0f, 3.0f);

            // GUI上でオーナーから自分を削除します
            if(ImGui::Button(u8"削除"))
                GetOwner()->RemoveComponent(shared_from_this());

            ImGui::TreePop();
        }
    }
    ImGui::End();
}

CEREAL_REGISTER_TYPE(ComponentDodge)
CEREAL_REGISTER_POLYMORPHIC_RELATION(Component, ComponentDodge)
