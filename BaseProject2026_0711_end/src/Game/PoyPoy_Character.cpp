//---------------------------------------------------------------------------
//!	@file	PoyPoy_Character.cpp
//! @brief	PoyPoy_Character
//---------------------------------------------------------------------------

#include "PoyPoy_Character.h"
#include "PoyPoy_HitFeel.h"
#include "Component/ComponentBodyMotion.h"
#include "Component/ComponentKnockback.h"
#include <System/Scene.h>
#include <System/Component/ComponentModel.h>

namespace PoyPoy {
//! @brief 初期化
//! @return 初期化終了
bool Character::Init()
{
    hp_ = max_hp_;

    if(!Super::Init())
        return false;

    AddComponent<ComponentBodyMotion>();    // 溜める、投げる、倒れるときの体の反動
    return true;
}

//! @brief 最大HP設定
//! @param hp 新しい最大HP
//! @return 自分の共有ポインタ
CharacterPtr Character::SetMaxHP(float hp)
{
    max_hp_ = hp;

    if(hp_ > max_hp_)
        hp_ = max_hp_;

    return std::static_pointer_cast<Character>(SharedThis());
}

//! @brief 現在HP設定
//! @param hp 新しい現在HP
//! @return 自分の共有ポインタ
CharacterPtr Character::SetHP(float hp)
{
    // 倒れたあとに回復や効果切れでHPが戻って、生き返らないようにする
    if(hp < 0.0f || dying_)
        hp_ = 0.0f;
    else if(hp > max_hp_)
        hp_ = max_hp_;
    else
        hp_ = hp;

    return std::static_pointer_cast<Character>(SharedThis());
}

//! @brief パワー(攻撃力)設定
//! @param power 新しいパワー
//! @return 自分の共有ポインタ
CharacterPtr Character::SetPower(float power)
{
    power_ = power;

    return std::static_pointer_cast<Character>(SharedThis());
}

//! @brief 素早さ(移動速度)設定
//! @param speed 新しい移動速度
//! @return 自分の共有ポインタ
CharacterPtr Character::SetMoveSpeed(float speed)
{
    move_speed_ = speed;

    return std::static_pointer_cast<Character>(SharedThis());
}

//! @brief 服の色の設定
void Character::SetBodyColor(const float3& color)
{
    body_color_ = color;
    if(auto model = GetComponent<ComponentModel>())
        model->SetRecolor(color, 1.0f);
}

//! @brief 必殺技の追尾やNPCが狙ってよい相手か
bool Character::IsTargetable() const
{
    auto knock = GetComponent<ComponentKnockback>();
    return IsAlive() && (!knock || !knock->IsKnockingBack());
}

//! @brief ダメージ適用(HPが減って0以下になったら倒れる)
//! @param damage ダメージ量(0以下は無視)
void Character::ApplyDamage(float damage)
{
    if(damage <= 0.0f || dying_)
        return;

    SetHP(GetHP() - damage);
    HitFeel::OnDamage(damage, !IsAlive());

    if(!IsAlive()) {
        dying_ = true;
        OnDeath();
    }
}

//! @brief HP0での死亡処理(起き上がらないダウン体になって残る。倒れる仕組みを持たないものは消える)
void Character::OnDeath()
{
    if(auto knock = GetComponent<ComponentKnockback>()) {
        knock->KnockOut();
        return;
    }
    Scene::Object::Release(SharedThis());
}

}    // namespace PoyPoy
