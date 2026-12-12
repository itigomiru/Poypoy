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
#include "Component/ComponentInput.h"
#include "Component/ComponentKnockback.h"
#include "Component/ComponentCrouch.h"
#include "Component/ComponentDodge.h"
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

//! @brief 移動キーと拾得・投擲キーをプレイヤー単位で設定する(ローカル2P対応用。コンポーネント生成後に呼ぶ)
void Player::ConfigureControls(int up, int down, int left, int right, int action)
{
    if(auto walk = GetComponent<ComponentStateIdleWalk>())
        walk->SetKeys(up, down, left, right);
    if(auto pick = GetComponent<ComponentPickUp>())
        pick->SetActionKey(action);
    // アクションキーは入力ソースにも設定する(Player/AIとも ComponentInput::GetActionKey() 経由で読むため)
    if(auto input = ComponentInput::Get(this))
        input->SetActionKey(action);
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
    AddComponent<ComponentModel>("data/Game/Models/Player/Player1.mv1")
        ->SetAnimation({
            { "idle", "data/Game/Models/Player/Anims/Idle.mv1", 1, 1.0f}, // Idle
            { "walk", "data/Game/Models/Player/Anims/Walk.mv1", 1, 1.0f}, // Walk
            {"throw", "data/Game/Models/Player/Anims/Lift.mv1", 1, 1.0f}, // Lift
            {"PickUp", "data/Game/Models/Player/Anims/Lift.mv1", 1, 1.0f}, // Lift (StatePickUp plays this name)
    })
        ->SetScaleAxisXYZ({0.1f, 0.1f, 0.1f});

    SetTranslate({0, 0, 0});

    AddComponent<ComponentPlayerState>();

    auto col = AddComponent<ComponentCollisionCapsule>()    //
                   ->SetRadius(5.0f)
                   ->SetHeight(21.0f)
                   ->SetTranslate(float3(0, 0, 0));

    col->UseGravity();
    col->SetCollisionGroup(ComponentCollision::CollisionGroup::PLAYER);

    // キャラ同士(自機とAI機)は当たりをすり抜ける
    // すり抜けないとカプセル分までしか近づけず、AIが攻撃距離に入れなくなる
    col->SetOverlapCollisionGroup((u32)ComponentCollision::CollisionGroup::PLAYER);

    AddComponent<ComponentCollisionSphere>()
        ->SetRadius(5.0f)
        ->SetOverlapCollisionGroup((u32)ComponentCollision::CollisionGroup::THROWABLE)
        ->SetHitCollisionGroup((u32)ComponentCollision::CollisionGroup::THROWABLE)
        ->SetCollisionGroup(ComponentCollision::CollisionGroup::PLAYER);

    AddComponent<ComponentPickUp>();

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

//---------------------------------------------------------------------------
//! @name 操作タイプ
//---------------------------------------------------------------------------
//! @brief 操作タイプを設定します(入力ソースを切り替えます)
//! @param type 操作タイプ
//! @return 自分のSharedPtr
PlayerPtr Player::SetControlType(ControlType type)
{
    ComponentInput::Create(this, type);
    return std::dynamic_pointer_cast<Player>(shared_from_this());
}

//! @brief 現在の操作タイプを取得します
//! @return 操作タイプ
ControlType Player::GetControlType() const
{
    if(auto input = GetInput())
        return input->GetControlType();

    return ControlType::Player;
}

//! @brief 入力ソースを取得します
//! @return 入力ソース(未設定時は既定の物理入力)
ComponentInputPtr Player::GetInput() const
{
    return GetComponent<ComponentInput>();
}

void Player::OnHit(const ComponentCollision::HitInfo& hitInfo)
{
    Super::OnHit(hitInfo);

    // 保持中は保持対象を維持する(地面との衝突でクリアしない)
    if(auto pickUp = GetComponent<ComponentPickUp>()) {
        if(pickUp->GetState() == ComponentPickUp::PickUpState::Holding)
            return;
    }

    auto group = hitInfo.hit_collision_->GetCollisionGroup();

    if(group == ComponentCollision::CollisionGroup::THROWABLE) {
        if(auto pickUp = GetComponent<ComponentPickUp>()) {
            pickUp->SetCanPickUp(true);
            pickUp->SetThrowableObj(hitInfo.hit_collision_->GetOwner()->GetComponent<ComponentThrowable>());
        }
    }
    // キャラ同士は当たりをすり抜ける設定にしても当たり自体は毎フレーム届く。
    // すり抜けた当たりで拾得状態を消すと、is_pickup_ のまま手持ちの投げ物が外せなくなる
    else if(group != ComponentCollision::CollisionGroup::PLAYER) {
        if(auto pickUp = GetComponent<ComponentPickUp>()) {
            pickUp->SetCanPickUp(false);
            pickUp->SetThrowableObj(nullptr);
        }
    }
}

}    // namespace PoyPoy
