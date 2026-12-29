//---------------------------------------------------------------------------
//!	@file	PoyPoy_Transition.h
//! @brief	画面を切り替えるときの演出
//---------------------------------------------------------------------------
#pragma once
#include <System/Scene.h>

//! @brief 画面を切り替えるときの演出。今の画面を閉じてから切り替え、次の画面を開く。
//!        長さは Params.ini の [Transition] で調整する
namespace PoyPoy::Transition {

//! @brief 演出の種類
enum class Type : u32 {
    Circle,     //!< 魔法陣が縮んで閉じ、広がって開く
    Loading,    //!< Circleと同じで、閉じている間に試合で使うモデルを読む
    Fade,       //!< 短く暗くして戻す(何度も行き来する画面用)
};

//! @brief 演出を付けて、次のシーンへ切り替える(閉じている途中に呼ばれたものは無視する)
//! @param scene 次のシーン
//! @param type  演出の種類
void To(const Scene::BasePtr& scene, Type type = Type::Circle);

//! @brief 閉じ始めてから次のシーンに切り替わるまでの間か(この間はメニューの操作を受け付けない)
bool IsClosing();

//! @brief 演出の途中か
bool IsPlaying();

//! @brief 時間を進める(毎フレーム呼ぶ)
void Update();

//! @brief 描画(毎フレーム呼ぶ)
void Draw();

}    // namespace PoyPoy::Transition
