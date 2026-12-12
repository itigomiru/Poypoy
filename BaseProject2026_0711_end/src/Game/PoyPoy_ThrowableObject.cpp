//---------------------------------------------------------------------------
//!	@file	PoyPoy_ThrowableObject.cpp
//! @brief	PoyPoy_ThrowableObject
//---------------------------------------------------------------------------
#include "Component/ComponentThrowable.h"
#include "PoyPoy_ThrowableObject.h"
#include "InGame.h"
#include <System/Scene.h>
#include <System/VectorMath.h>
#ifdef DEBUG
#include <fstream>
namespace {
//! @brief 破壊デバッグログ(一時的。原因調査用にのみ残す)
void BreakDebugLog(const std::string& line)
{
    static std::ofstream log("D:/2502SG0011/Poypoy/crystal_break.log", std::ios::trunc);
    if(log.is_open())
        log << line << '\n', log.flush();
}
}    // namespace
#endif

namespace PoyPoy {
//int randomRange(int start, int end)
//{
//	return start + rand() % ((end - start) + 1);
//}

//! @brief 初期化
//! @return 初期化終了
bool ThrowableObject::Init()
{
    Super::Init();

    SetName("ThrowableObject");

    // ベースクラス(Throwable)の設定値から見た目とコリジョンを作る(モデルパスが空なら見た目は作らない)
    if(!GetModelPath().empty())
        AddComponent<ComponentModel>(GetModelPath())->SetScaleAxisXYZ(GetModelScale());

    AddComponent<ComponentCollisionCapsule>()
        ->SetRadius(GetRadius())
        ->SetHeight(GetHeight())
        ->SetMass(10.0f)
        ->SetRotationAxisXYZ({0.0f, 0.0f, 0.0f})
        ->SetTranslate({0.0f, 0.0f, 0.0f})
        ->SetCollisionGroup(ComponentCollision::CollisionGroup::THROWABLE)
        ->SetHitCollisionGroup((u32)ComponentCollision::CollisionGroup::GROUND | (u32)ComponentCollision::CollisionGroup::WALL |
                               (u32)ComponentCollision::CollisionGroup::PLAYER |
                               (u32)ComponentCollision::CollisionGroup::ENEMY |
                               (u32)ComponentCollision::CollisionGroup::THROWABLE |
                               // ETC(爆風)にも当たりを設定し、Blast側のオーバーラップで爆風がボムに当たる誘爆を検出できるようにする
                               (u32)ComponentCollision::CollisionGroup::ETC);

    SetRotationAxisXYZ({90.0f, 0.0f, 0.0f});
    // 重力・投げる挙動(初速度・重さ・バウンド・摩擦)は ComponentThrowable がベースの設定値を受けて扱う
    AddComponent<ComponentThrowable>();
    return true;
}

void ThrowableObject::Update()
{
    Super::Update();
}

//! @brief 当たり処理(投げ物からの実ヒットを数え、回数が尽いたら Break する)
void ThrowableObject::OnHit(const ComponentCollision::HitInfo& hitInfo)
{
    __super::OnHit(hitInfo);

    // 破壊しない物・すでに壊れた物は当たりだけ受ける
    if(break_hits_ <= 0 || broken_)
        return;

    if(!hitInfo.hit_ || !hitInfo.hit_collision_)
        return;

    // ほかの投げ物からの当たりだけを破壊対象にする
    if(hitInfo.hit_collision_->GetCollisionGroup() != ComponentCollision::CollisionGroup::THROWABLE)
        return;

    // ただ押し合っているだけの当たりは無視する
    if((float)length(hitInfo.push_) <= 0.01f)
        return;

    // 投げて攻撃判定ONの相手からの当たりだけ数える(設置物の接触や手持ち中の衝突は数えない)
    auto attacker = hitInfo.hit_collision_->GetOwner()->GetComponent<ComponentThrowable>();
    if(!attacker || !attacker->IsArmed())
        return;

#ifdef DEBUG
    BreakDebugLog(std::string("ARMED-HIT target=") + GetName().data() + " attacker=" + hitInfo.hit_collision_->GetOwner()->GetName().data() + " push_len=" + std::to_string((float)length(hitInfo.push_)));
#endif

    if(auto self_throwable = GetComponent<ComponentThrowable>(); self_throwable && self_throwable->IsHeld())
        return;

    if(--break_hits_ <= 0)
        Break();
}

//! @brief 破壊処理(既定は削除のみ。派生クラスでオーバーライドして見た目などを足せる)
void ThrowableObject::Break()
{
    // 当たり多重で複数回呼ばれても一回だけ壊れる
    if(broken_)
        return;
    broken_ = true;

#ifdef DEBUG
    BreakDebugLog(std::string("BREAK ") + GetName().data());
#endif

    // いったん削除のみ(破片やエフェクトは見た目用意後にBreakをオーバーライドして追加)
    Scene::Object::Release(SharedThis());
}

}    // namespace PoyPoy
