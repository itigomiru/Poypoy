//---------------------------------------------------------------------------
//!	@file	PoyPoy_GameOver.h
//! @brief	PoyPoy_GameOver
//---------------------------------------------------------------------------
#pragma once
#include <System/Scene.h>

namespace PoyPoy {

class PoyPoy_GameOver : public Scene::Base
{
public:
    BP_CLASS_DECL(PoyPoy_GameOver, u8"PoyPoyゲームオーバー");
    //! @brief 初期化
    //! @return 初期化済み
    bool Init() override;

    void Update() override;

    void LateDraw() override;

    void GUI() override;

private:
    int x_    = 640;    //!< 見出しの中央
    int y_    = 40;     //!< 見出しの上端
    int size_ = 180;    //!< 見出しの文字の高さ
};

}    // namespace PoyPoy
