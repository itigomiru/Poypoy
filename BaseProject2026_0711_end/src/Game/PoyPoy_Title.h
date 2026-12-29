//---------------------------------------------------------------------------
//!	@file	PoyPoy_Title.h
//! @brief	PoyPoy_Title
//---------------------------------------------------------------------------
#pragma once
#include <System/Scene.h>

namespace PoyPoy {

class PoyPoy_Title : public Scene::Base
{
public:
    BP_CLASS_DECL(PoyPoy_Title, u8"PoyPoyタイトル");
    //! @brief 初期化
    //! @return 初期化済み
    bool Init() override;

    void Update() override;

    void LateDraw() override;

    void GUI() override;

private:
    u32 select_     = 0;      //!< 選んでいる項目の番号
    int title_x_    = 640;    //!< 題名の中央
    int title_y_    = 40;     //!< 題名の上端
    int title_size_ = 215;    //!< 題名の文字の高さ
};

}    // namespace PoyPoy
