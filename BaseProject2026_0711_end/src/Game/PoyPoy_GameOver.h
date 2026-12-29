//---------------------------------------------------------------------------
//!	@file	PoyPoy_GameOver.h
//! @brief	PoyPoy_GameOver
//---------------------------------------------------------------------------
#pragma once
#include <System/Scene.h>
#include <System/Component/ComponentModel.h>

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
    ComponentModelWeakPtr winner_;             //!< 立たせた勝者のモデル(引き分けなら空)
    bool                  cheered_ = false;    //!< 勝者が両腕を挙げたか

    int x_    = 640;    //!< 見出しの中央
    int y_    = 40;     //!< 見出しの上端
    int size_ = 180;    //!< 見出しの文字の高さ
};

}    // namespace PoyPoy
