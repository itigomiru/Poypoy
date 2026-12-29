//---------------------------------------------------------------------------
//!	@file	PoyPoy_MenuStage.h
//! @brief	タイトル・選択・結果画面の背景
//---------------------------------------------------------------------------
#pragma once
#include <System/Component/ComponentModel.h>

namespace PoyPoy::MenuStage {

//! @brief 月のステージとカメラを作る(シーンの Init() で呼ぶ)
//! @param with_characters 選べるキャラクターを全員並べるか
void Create(bool with_characters);

//! @brief キャラクターを1人立たせる
//! @param position 位置
//! @param color    服の色(リニアの値)
//! @return モデル
ComponentModelPtr AddCharacter(const float3& position, const float3& color);

}    // namespace PoyPoy::MenuStage
