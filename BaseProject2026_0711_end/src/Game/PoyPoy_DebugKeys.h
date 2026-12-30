//---------------------------------------------------------------------------
//!	@file	PoyPoy_DebugKeys.h
//! @brief	試合中に使う開発用のキー
//---------------------------------------------------------------------------
#pragma once
#include <Game/PoyPoy_Player.h>
#include <Game/PoyPoy_Throwable.h>
#include <System/Scene.h>

namespace PoyPoy {
USING_PTR(DebugKeys);

//! @brief 試合中に使う開発用のキー。Game.ini の DebugKeys が True のときだけ作る
//!        1～4: その必殺技を放つ(押している間は狙い、離すと放つ。ゲージは満タンにし、何も持っていなければ物も出す)
//!        5:    物を取り出して持つ(持っているときは、次の種類に持ち替える)
class DebugKeys : public Object
{
public:
    BP_OBJECT_DECL(DebugKeys, "PoyPoy::DebugKeys");

    //! @brief 操作する人の設定
    //! @param player 操作する人
    void SetPlayer(const PlayerPtr& player) { player_ = player; }

    //! @brief 更新(キーを調べる)
    void Update() override;

    //! @brief キーの説明を画面に出す
    void LateDraw() override;

private:
    //! @brief 今の種類の物を作って持たせる
    void TakeItem();

    std::weak_ptr<Player>    player_;       //!< 操作する人
    std::weak_ptr<Throwable> item_;         //!< 最後に取り出した物
    size_t                   kind_ = 0;     //!< 取り出す物の種類
};
}    // namespace PoyPoy
