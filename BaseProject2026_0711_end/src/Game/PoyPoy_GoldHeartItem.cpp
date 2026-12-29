//---------------------------------------------------------------------------
//!	@file	PoyPoy_GoldHeartItem.cpp
//! @brief	ゴールドハート(得点アイテム)
//---------------------------------------------------------------------------
#include "PoyPoy_GoldHeartItem.h"

namespace PoyPoy {
//! @brief 設計値の設定
void GoldHeartItem::InitSettings()
{
    Super::InitSettings();

    SetModelPath("data/Game/Models/Primitive/HeartGold.x");
    duration_ = 0.0f;    // 一回限りの効果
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
