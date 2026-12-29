//---------------------------------------------------------------------------
//!	@file	PoyPoy_PsychoItem.h
//! @brief	必殺技エネルギー回復アイテム
//---------------------------------------------------------------------------
#pragma once
#include <Game/PoyPoy_BuffItem.h>

namespace PoyPoy {
USING_PTR(PsychoItem);

//! @brief 必殺技エネルギー回復アイテム(一回限り)。
//!        プレイヤーに当たると必殺技のエネルギーが回復する。
class PsychoItem : public BuffItem
{
public:
    BP_OBJECT_DECL(PsychoItem, "PoyPoy::PsychoItem");

    //! @brief 効果名
    const char* EffectName() const override { return "PsychoItem"; }

protected:
    //! @brief 設計値の設定
    void InitSettings() override;

    //! @brief 効果の適用
    //! @param character 効果を適用するキャラクター
    //! @return 適用できたならtrue
    bool ApplyTo(const CharacterPtr& character) override;

    float recover_amount_ = 50.0f;    //!< 回復するエネルギー量
};
}    // namespace PoyPoy
