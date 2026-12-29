//---------------------------------------------------------------------------
//!	@file	PoyPoy_KeyConfig.h
//! @brief	操作キーを変える画面
//---------------------------------------------------------------------------
#pragma once
#include "PoyPoy_KeyBinds.h"
#include <System/Scene.h>

namespace PoyPoy {

//! @brief 操作キーを変える画面(タイトルから開く)。
//!        変えたキーに左右されず必ず操作できるよう、この画面の操作には最初の割り当てを使う
class PoyPoy_KeyConfig : public Scene::Base
{
public:
    BP_CLASS_DECL(PoyPoy_KeyConfig, u8"PoyPoyキー設定");

    //! @brief 最初に表示する機器の設定(画面を開く前に呼ぶ)
    static void SetDevice(u32 device);

    //! @brief 初期化
    //! @return 初期化済み
    bool Init() override;

    void Update() override;

    void LateDraw() override;

private:
    //! @brief 表示する機器を前後へ変える(つながっていないパッドは飛ばす)
    void ChangeDevice(int move);

    //! @brief 選んでいる行を実行する
    void Decide();

    u32  select_  = 0;        //!< 選んでいる行(操作の行の下に、元に戻す、戻るが並ぶ)
    bool waiting_ = false;    //!< 新しいキーが押されるのを待っているか
};

}    // namespace PoyPoy
