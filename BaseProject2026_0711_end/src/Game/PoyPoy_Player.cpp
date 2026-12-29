//---------------------------------------------------------------------------
//!	@file	PoyPoy_Player.cpp
//! @brief	PoyPoy_Player
//---------------------------------------------------------------------------

#include "PoyPoy_Player.h"
#include "InGame.h"
#include "Component/ComponentStateIdleWalk.h"
#include "Component/ComponentStatePickUp.h"
#include "Component/ComponentPlayerState.h"
#include "Component/ComponentThrowable.h"
#include "PoyPoy_ThrowableObject.h"
#include "Component/ComponentPickUp.h"
#include "Component/ComponentKnockback.h"
#include "Component/ComponentCrouch.h"
#include "Component/ComponentDodge.h"
#include "Component/ComponentPsycho.h"
#include <System/Component/ComponentModel.h>
#include <System/VectorMath.h>

namespace PoyPoy {
//! @brief 移動入力の方向反転設定(押した方向と逆に動く。反転アイテム等の操作混乱デバフ用)
void Player::SetInputReversed(bool reversed)
{
    if(auto walk = GetComponent<ComponentStateIdleWalk>())
        walk->SetMoveInputReversed(reversed);
}

//! @brief 移動入力の方向が反転中か
bool Player::IsInputReversed() const
{
    if(auto walk = GetComponent<ComponentStateIdleWalk>())
        return walk->IsMoveInputReversed();
    return false;
}

//! @brief 操作キーをプレイヤー単位で設定する(ローカル2P対応用。コンポーネント生成後に呼ぶ)
void Player::ConfigureControls(const PlayerKeys& keys)
{
    if(auto walk = GetComponent<ComponentStateIdleWalk>())
        walk->SetKeys(keys.up, keys.down, keys.left, keys.right);
    if(auto pick = GetComponent<ComponentPickUp>()) {
        pick->SetActionKey(keys.action);
        pick->SetSubKeys(keys.slam, keys.psycho);
    }
    if(auto dodge = GetComponent<ComponentDodge>())
        dodge->SetDodgeKey(keys.dodge);
    if(auto crouch = GetComponent<ComponentCrouch>())
        crouch->SetCrouchKey(keys.crouch);
}

//! @brief 選んだキャラクターの性能と必殺技を反映する
void Player::ApplySpec(const CharacterSpec& spec, PsychoType psycho)
{
    SetMaxHP(spec.MaxHP());
    SetHP(spec.MaxHP());
    SetPower(spec.Power());
    SetMoveSpeed(spec.MoveSpeed());
    SetBodyColor(float3(spec.color.x, spec.color.y, spec.color.z));

    if(auto component = GetComponent<ComponentPsycho>())
        component->SetType(psycho)->SetMaxEnergy(spec.PsychoMax())->SetRecover(spec.PsychoRecover());
}

//! @brief アニメーション一覧の取得
const std::vector<Animation::Desc>& Player::GetAnimations()
{
    static const std::vector<Animation::Desc> animations = {
        { "idle", "data/Game/Models/Player/Anims/Idle.mv1", 1, 1.0f}, // Idle
        { "walk", "data/Game/Models/Player/Anims/Walk.mv1", 1, 1.0f}, // Walk
        {"throw", "data/Game/Models/Player/Anims/Throw.mv1", 1, 1.0f}, // Throw
        {"PickUp", "data/Game/Models/Player/Anims/Lift.mv1", 1, 1.0f}, // Lift (StatePickUp plays this name)
    };
    return animations;
}

//! @brief 初期化
//! @return 初期化終了
bool Player::Init()
{
    Super::Init();

    SetName("Player");

    // キャラ別パラメータ(値は後から調整できる)
    SetMaxHP(100.0f);
    SetPower(10.0f);
    SetMoveSpeed(0.6f);

    //auto player = Scene::Object::Create<Object>("Player");
    AddComponent<ComponentModel>(MODEL_PATH)
        ->SetAnimation(GetAnimations())
        ->SetScaleAxisXYZ({0.1f, 0.1f, 0.1f});

    SetTranslate({0, 0, 0});

    AddComponent<ComponentPlayerState>();

    auto col = AddComponent<ComponentCollisionCapsule>()    //
                   ->SetRadius(5.0f)
                   ->SetHeight(21.0f)
                   ->SetTranslate(float3(0, 0, 0));

    col->UseGravity();
    col->SetCollisionGroup(ComponentCollision::CollisionGroup::PLAYER);

    AddComponent<ComponentCollisionSphere>()
        ->SetRadius(5.0f)
        ->SetOverlapCollisionGroup((u32)ComponentCollision::CollisionGroup::THROWABLE)
        ->SetHitCollisionGroup((u32)ComponentCollision::CollisionGroup::THROWABLE)
        ->SetCollisionGroup(ComponentCollision::CollisionGroup::PLAYER);

    AddComponent<ComponentPickUp>();

    // 持っている物を必殺技として放つ(種類とエネルギー量は ApplySpec で決まる)
    AddComponent<ComponentPsycho>();

    // Cキー長押しでしゃがみ(しゃがみ中はノックバック無効・ダメージ軽減)
    AddComponent<ComponentCrouch>();

    // 左Shift押下で前転回避(前転中は移動入力を無視して前転の移動に任せる)
    AddComponent<ComponentDodge>();

    // 投げ物を体躯で受けるとノックバックする(Dummyと同じ仕組み)
    AddComponent<ComponentKnockback>();

    return true;
}

void Player::Update()
{
    Super::Update();
    // モデルコンポーネントを取得
    if(auto mdl = GetComponent<ComponentModel>()) {
        // モデルのワールドマトリクスを取得
        matrix m = mdl->GetWorldMatrix();

        // モデルの前方ベクトルを取り出し、前方かつ足元に球衝突判定を配置する
        float3 forward = {-m._31, m._32, -m._33};
        if((float)length(forward) > 0.0f) {
            forward = normalize(forward);
        }

        // 前方へ 5.0f、足元へはカプセルの translate を基準に下方向へ配置
        float3 offsetPos = forward * 7.0f + float3(0.0f, 5.0f, 0.0f);

        if(auto colSphere = GetComponent<ComponentCollisionSphere>()) {
            colSphere->SetTranslate(offsetPos);
        }
    }
}

void Player::OnHit(const ComponentCollision::HitInfo& hitInfo)
{
    Super::OnHit(hitInfo);

    if(!hitInfo.hit_collision_ || hitInfo.hit_collision_->GetCollisionGroup() != ComponentCollision::CollisionGroup::THROWABLE)
        return;

    // 触れている投げ物を拾える候補として渡す(離れれば候補は自動で消える)
    if(auto pickUp = GetComponent<ComponentPickUp>())
        pickUp->SetThrowableObj(hitInfo.hit_collision_->GetOwner()->GetComponent<ComponentThrowable>());
}

}    // namespace PoyPoy
