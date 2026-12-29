//---------------------------------------------------------------------------
//!	@file	PoyPoy_BigRock.cpp
//! @brief	PoyPoy_BigRock
//---------------------------------------------------------------------------

#include "PoyPoy_BigRock.h"
#include "PoyPoy_Params.h"

namespace PoyPoy {
namespace {
const Param KNOCKBACK("BigRock", "Knockback", 1.5f);    //!< 吹き飛ばす強さの倍率
}    // namespace

//! @brief ノックバック倍率
float BigRock::GetKnockbackScale() const
{
    return KNOCKBACK;
}

//! @brief 名前と性能の設定
void BigRock::Setup()
{
    SetName("BigRock");

    radius_ = Params::Get("BigRock", "Radius", 8.0f, 1.0f, 15.0f);
    SetModelPath("data/Game/Models/Primitive/Rock.x");
    SetThrowSpeed(34.0f);
    SetWeight(80.0f);
    SetBounce(0.05f);
    SetFriction(26.0f);
    SetGravityAccel(98.0f);
    SetSpin(0.0f);
    SetDamage(28.0f);
    SetLiftTime(2.0f);
    SetMaxThrows(1);    // 大きい物は1回投げると砕ける
    SetMeteorRadius(26.0f);
    LoadParams("BigRock");    // Params.ini の値で上書きする
}

}    // namespace PoyPoy
