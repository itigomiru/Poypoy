//---------------------------------------------------------------------------
//!	@file	PoyPoy_PsychoItem.cpp
//! @brief	必殺技エネルギー回復アイテム
//---------------------------------------------------------------------------
#include "PoyPoy_PsychoItem.h"
#include "PoyPoy_Params.h"
#include "Component/ComponentPsycho.h"

namespace PoyPoy {
//! @brief 設計値の設定
void PsychoItem::InitSettings()
{
    Super::InitSettings();

    SetModelPath("data/Game/Models/Primitive/BallYellow.x");
    duration_ = 0.0f;    // 一回限りの効果
    LoadBuffParams("PsychoItem");    // Params.ini の値で上書きする
    recover_amount_ = Params::Get("PsychoItem", "Energy", recover_amount_, 0.0f);
}

//! @brief 効果の適用(必殺技のエネルギーを回復する)
bool PsychoItem::ApplyTo(const CharacterPtr& character)
{
    if(!character || !character->IsAlive())
        return false;

    auto psycho = character->GetComponent<ComponentPsycho>();
    if(!psycho)
        return false;

    psycho->Recover(recover_amount_);
    return true;
}

}    // namespace PoyPoy
