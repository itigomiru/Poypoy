//---------------------------------------------------------------------------
//!	@file	PoyPoy_GoldHeartItem.h
//! @brief	ゴールドハート(得点アイテム)
//---------------------------------------------------------------------------
#pragma once
#include <Game/PoyPoy_BuffItem.h>

namespace PoyPoy {
USING_PTR(GoldHeartItem);

//! @brief ゴールドハート(一回限り)。
//!        プレイヤーに当たると、試合の得点にラッキーポイントが加わる。体力は回復しない。
class GoldHeartItem : public BuffItem
{
public:
    BP_OBJECT_DECL(GoldHeartItem, "PoyPoy::GoldHeartItem");

    //! @brief 効果名
    const char* EffectName() const override { return "GoldHeartItem"; }

protected:
    //! @brief 設計値の設定
    void InitSettings() override;

    //! @brief 効果の適用
    //! @param character 効果を適用するキャラクター
    //! @return 適用できたならtrue
    bool ApplyTo(const CharacterPtr& character) override;

    s32 lucky_points_ = 2;    //!< 加わる得点
};
}    // namespace PoyPoy
