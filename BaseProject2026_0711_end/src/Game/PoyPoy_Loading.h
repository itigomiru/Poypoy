//---------------------------------------------------------------------------
//!	@file	PoyPoy_Loading.h
//! @brief	試合前のロード画面
//---------------------------------------------------------------------------
#pragma once
#include <System/Scene.h>

namespace PoyPoy {

//! @brief 試合で使うモデルを先に読んでおく画面。読み終わったら試合を始める。
//!        画面が止まって見えないように、重い読み込みは裏で行い、モデルは1フレームに1つずつ読む。
//!        読んだ物は残るので、2試合目からはすぐに終わる
class PoyPoy_Loading : public Scene::Base
{
public:
    BP_CLASS_DECL(PoyPoy_Loading, u8"PoyPoyロード画面");

    //! @brief 初期化
    //! @return 初期化済み
    bool Init() override;

    void Update() override;

    void LateDraw() override;

    void Exit() override;

private:
    //! @brief 読み込みの進み具合の取得
    //! @return 0.0～1.0
    float GetProgress() const;

    size_t loaded_   = 0;       //!< 読み終わったモデルの数
    u32    tasks_    = 0;       //!< 裏で処理する物(モデル、画像、FBX)の数
    float  time_     = 0.0f;    //!< この画面を出してからの時間(秒)
    float  bar_      = 0.0f;    //!< 表示中のゲージの長さ(0.0～1.0)
    bool   drawn_    = false;   //!< 1回でも画面に描いたか
    bool   changing_ = false;   //!< 試合への切り替えを頼んだか
};

}    // namespace PoyPoy
