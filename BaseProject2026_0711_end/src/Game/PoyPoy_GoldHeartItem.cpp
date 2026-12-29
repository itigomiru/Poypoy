//---------------------------------------------------------------------------
//!	@file	PoyPoy_GoldHeartItem.cpp
//! @brief	ゴールドハート(得点アイテム)
//---------------------------------------------------------------------------
#include "PoyPoy_GoldHeartItem.h"
#include "PoyPoy_Params.h"

namespace PoyPoy {
//! @brief 設計値の設定
void GoldHeartItem::InitSettings()
{
    Super::InitSettings();

    SetModelPath("data/Game/Models/Primitive/HeartGold.x");
    duration_ = 0.0f;    // 一回限りの効果
    LoadBuffParams("GoldHeartItem");    // Params.ini の値で上書きする
    lucky_points_ = static_cast<s32>(Params::Get("GoldHeartItem", "Points", static_cast<float>(lucky_points_), 0.0f));
}

//! @brief 効果の適用(ラッキーポイントを加える)
bool GoldHeartItem::ApplyTo(const CharacterPtr& character)
{
    if(!character || !character->IsAlive())
        return false;

    character->AddLuckyPoints(lucky_points_);
    return true;
}

}    // namespace PoyPoy
