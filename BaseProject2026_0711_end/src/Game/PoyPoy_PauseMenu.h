//---------------------------------------------------------------------------
//!	@file	PoyPoy_PauseMenu.h
//! @brief	試合中のポーズ画面
//---------------------------------------------------------------------------
#pragma once
#include <System/Scene.h>

namespace PoyPoy {
USING_PTR(PauseMenu);

//! @brief 試合中のポーズ画面(Pキーか、パッドのSTARTで開く。誰でも操作できる)
class PauseMenu : public Object
{
public:
    BP_OBJECT_DECL(PauseMenu, "PoyPoy::PauseMenu");

    //! @brief 初期化
    //! @return 初期化終了
    bool Init() override;

    void Update() override;

    void LateDraw() override;

private:
    //! @brief 開く、または閉じる
    void SetOpen(bool open);

    //! @brief 選んでいる項目を実行する
    void Decide();

    bool open_   = false;    //!< 開いているか
    u32  select_ = 0;        //!< 選んでいる項目の番号
};
}    // namespace PoyPoy
