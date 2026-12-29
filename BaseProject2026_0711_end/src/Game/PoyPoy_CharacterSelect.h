//---------------------------------------------------------------------------
//!	@file	PoyPoy_CharacterSelect.h
//! @brief	キャラクターセレクト
//---------------------------------------------------------------------------
#pragma once
#include <System/Scene.h>
#include "PoyPoy_MatchSetup.h"

namespace PoyPoy {

//! @brief キャラクターと必殺技を選ぶ画面。
//!        2Pは2Pの決定キーで参加し、参加しなければその枠にはNPCが入る。
class PoyPoy_CharacterSelect : public Scene::Base
{
public:
    BP_CLASS_DECL(PoyPoy_CharacterSelect, u8"PoyPoyキャラクターセレクト");
    //! @brief 初期化
    //! @return 初期化済み
    bool Init() override;

    void Update() override;

    void LateDraw() override;

private:
    //! @brief プレイヤー1人ぶんの選択操作
    //! @param index プレイヤー番号(0=1P)
    void UpdatePlayer(u32 index);

    //! @brief プレイヤー1人ぶんの選択欄の描画
    //! @param index プレイヤー番号(0=1P)
    void DrawPlayer(u32 index);

    std::array<bool, MatchSetup::LOCAL_PLAYERS> ready_{};    //!< 決定済みか
};

}    // namespace PoyPoy
