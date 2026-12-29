//---------------------------------------------------------------------------
//!	@file	PoyPoy_BigRock.h
//! @brief	PoyPoy_BigRock
//---------------------------------------------------------------------------
#pragma once
#include <Game/PoyPoy_Rock.h>

namespace PoyPoy {
USING_PTR(BigRock);

//! @brief 大きい岩。持ち上げに時間がかかり遠くへは飛ばないが、当たると痛く、大きく吹き飛ばす
class BigRock : public Rock
{
public:
    BP_OBJECT_DECL(BigRock, "PoyPoy::BigRock");

    //! @brief ノックバック倍率
    float GetKnockbackScale() const override;

protected:
    //! @brief 名前と性能の設定
    void Setup() override;
};
}    // namespace PoyPoy
