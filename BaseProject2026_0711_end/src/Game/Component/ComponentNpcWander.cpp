//---------------------------------------------------------------------------
//! @file   ComponentNpcWander.cpp
//! @brief  何もしかないNPCに勝手に歩き回らせるコンポーネント
//---------------------------------------------------------------------------
#include "ComponentNpcWander.h"
#include "ComponentKnockback.h"
#include <Game/PoyPoy_Character.h>
#include <System/Component/ComponentModel.h>
#include <random>
#include <cmath>

void ComponentNpcWander::Init()
{
    __super::Init();

    // 初期位置を拠点にする
    home_ = GetOwner()->GetWorldMatrix().translate().xyz;
    home_.y = 0.0f;
}

void ComponentNpcWander::Update()
{
    __super::Update();

    auto owner = GetOwner();

    // ノックバック中は歩行を止めてノックバックに任せる
    if(auto knock = owner->GetComponent<ComponentKnockback>()) {
        if(knock->IsKnockingBack())
            return;
    }

    static std::mt19937 rng{std::random_device{}()};
    std::uniform_real_distribution<float> u01(0.0f, 1.0f);

    // 歩行/停止を切り替えるタイマー
    timer_ -= 1.0f;
    if(timer_ <= 0.0f) {
        if(walking_) {
            // 歩行終わり → しばらく停止
            walking_ = false;
            timer_   = 30.0f + 90.0f * u01(rng);    // 0.5〜2秒
        }
        else {
            // 停止終わり → 新しい方向へ歩き出す
            walking_ = true;
            timer_   = 60.0f + 120.0f * u01(rng);   // 1〜3秒

            float3 pos     = owner->GetWorldMatrix().translate().xyz;
            float3 to_home = home_ - pos;
            to_home.y      = 0.0f;
            bool   is_far  = (float)length(to_home) > radius_;

            float  ang   = u01(rng) * 6.28318530718f;
            float3 rdir  = {cosf(ang), 0.0f, sinf(ang)};
            if(is_far)
                dir_ = normalize(normalize(to_home) + rdir * 0.4f);    // 拠点へ戻る方向主体
            else
                dir_ = rdir;    // ランダム方向
        }
    }

    // 移動速度はキャラクターの素早さに追随(1体もCharacterでない場合は既定値)
    float speed = 0.4f;
    if(auto character = std::dynamic_pointer_cast<PoyPoy::Character>(GetOwnerPtr()))
        speed = character->GetMoveSpeed();

    if(walking_) {
        owner->AddTranslate(dir_ * speed, true);

        // モデルを歩行方向へ向けて歩行アニメを再生する
        if(auto mdl = owner->GetComponent<ComponentModel>()) {
            auto rot = quaternion::rotation_axis({0, 1, 0}, 0.0f);
            mdl->SetRotationToVectorWithLimit(mul(dir_, rot), 20.0f);
            mdl->PlayAnimationNoSame("walk", true);
        }
    }
    else if(auto mdl = owner->GetComponent<ComponentModel>()) {
        mdl->PlayAnimationNoSame("idle", true);
    }
}

CEREAL_REGISTER_TYPE(ComponentNpcWander)
CEREAL_REGISTER_POLYMORPHIC_RELATION(Component, ComponentNpcWander)
