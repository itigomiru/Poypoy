//---------------------------------------------------------------------------
//!	@file	PoyPoy_CharacterSelect.h
//! @brief	キャラクターセレクト
//---------------------------------------------------------------------------
#pragma once
#include <System/Scene.h>
#include "PoyPoy_MatchSetup.h"

namespace PoyPoy {

//! @brief 1P～4Pの枠をPLAYERかNPCにして、キャラクターと必殺技を選ぶ画面。
//!        キーボード2人とパッド4つのどれかで決定キーを押すと、空いている枠がPLAYERになる。取り消しキーでNPCに戻る。
//!        PLAYER全員が決定したあと、もう一度誰かが決定キーを押すと試合を始める。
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
    //! @brief 機器1つぶんの操作
    //! @param device 機器の番号
    void UpdateDevice(u32 device);

    //! @brief PLAYER全員が決定したか(PLAYERが1人もいなければfalse)
    bool IsAllReady() const;

    //! @brief 枠1つぶんの描画
    //! @param index 枠の番号(0=1P)
    void DrawPlayer(u32 index);

    std::array<bool, MatchSetup::PARTICIPANTS> ready_{};    //!< 決定済みか
    std::array<float, MatchSetup::PARTICIPANTS> ready_time_{};    //!< 決定してからの時間(秒)
};

}    // namespace PoyPoy
