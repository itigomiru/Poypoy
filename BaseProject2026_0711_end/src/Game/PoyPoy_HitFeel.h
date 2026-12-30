//---------------------------------------------------------------------------
//!	@file	PoyPoy_HitFeel.h
//! @brief	攻撃が当たったときの手ごたえ(画面の揺れとヒットストップ)
//---------------------------------------------------------------------------
#pragma once
#include <System/VectorMath.h>

//! @brief 画面の揺れと、時間が一瞬止まる演出。強さと長さは Params.ini の [HitFeel] で調整する
namespace PoyPoy::HitFeel {

//! @brief 演出を全部止めて、時間の速さを元に戻す(試合の始めと終わりに呼ぶ)
void Reset();

//! @brief 時間を進める(試合中、毎フレーム呼ぶ)
void Update();

//! @brief キャラクターがダメージを受けたときの演出(ダメージの大きさで強さが決まる)
//! @param damage      ダメージ
//! @param knocked_out このダメージで倒れたか
void OnDamage(float damage, bool knocked_out);

//! @brief 爆発が起きたときの演出(誰にも当たらなくても軽く揺らす)
//! @param damage 爆風のダメージ
void OnBlast(float damage);

//! @brief 必殺技の爆発が起きたときの演出(誰にも当たらなくても強く揺らす)
void OnPsychoBlast();

//! @brief 重い物が地面に落ちたときの演出(軽く揺らす)
void OnHeavyLand();

//! @brief 試合が決まったときの演出(しばらくゆっくりになる)
void OnFinish();

//! @brief 今の画面のずれの取得
//! @return 右と上へのずれ(1280x720の画面でのピクセル数)
float2 GetShake();

}    // namespace PoyPoy::HitFeel
