//---------------------------------------------------------------------------
//!	@file	PoyPoy_Sound.h
//! @brief	効果音とBGM
//---------------------------------------------------------------------------
#pragma once

//! @brief 音を鳴らす。data/Game/Sounds に決まった名前のファイル(wav、ogg、mp3)を置くと鳴る。
//!        ファイルがない音は何も起きないので、素材は1つずつ足していける
namespace PoyPoy::Sound {

//! @brief 効果音の種類(ファイル名は PoyPoy_Sound.cpp の SE_NAMES)
enum class SE : u32 {
    Cursor,     //!< 選択を動かす
    Decide,     //!< 決定
    Count,      //!< 試合開始前の 3、2、1
    Go,         //!< 試合開始
    PickUp,     //!< 物や人を拾う
    Throw,      //!< 投げる
    Just,       //!< ジャスト溜めで投げた
    Psycho,     //!< 必殺技
    Hit,        //!< ダメージを受ける
    KnockOut,   //!< 倒れる
    Blast,      //!< 爆発
    Break,      //!< 物が砕ける
    Dodge,      //!< 前転回避
    Bounce,     //!< 投げた物が床や壁で跳ね返る
    Land,       //!< 重い物が落ちる
    Charge,     //!< 溜めきった
    Spawn,      //!< 魔法陣から物が出る
    Meteor,     //!< METEORが落ち始める
    Item,       //!< アイテムを取る
    Warning,    //!< 壁が狭まり始める
    Ready,      //!< 必殺技のゲージがたまった
    Finish,     //!< 試合が決まった
    Transition, //!< 画面が切り替わる
    Max,
};

//! @brief BGMの種類(ファイル名は PoyPoy_Sound.cpp の BGM_NAMES)
enum class BGM : u32 {
    Menu,      //!< タイトルと選択画面
    Battle,    //!< 試合中
    Result,    //!< 結果画面
    Max,
};

//! @brief 効果音を鳴らす
void Play(SE se);

//! @brief BGMを切り替える(同じ曲なら、そのまま続ける)
void PlayBgm(BGM bgm);

//! @brief BGMを止める
void StopBgm();

}    // namespace PoyPoy::Sound
