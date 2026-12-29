//---------------------------------------------------------------------------
//!	@file	PoyPoy_MatchSetup.h
//! @brief	キャラクター性能表と試合の参加設定
//---------------------------------------------------------------------------
#pragma once
#include <Game/Component/ComponentPsycho.h>
#include <array>
#include <span>

namespace PoyPoy {

//! @brief キャラクターの性能(選択画面の1人ぶん)。能力は1～6の段階で持ち、実数値へは換算関数で変換する
struct CharacterSpec
{
    const char* name;           //!< 表示名(HUDフォントに合わせてASCIIのみ)
    s32         stamina;        //!< スタミナ(体力)
    s32         speed;          //!< スピード(足の速さ)
    s32         power;          //!< パワー(持ち上げる速さと、持っていられる長さ)
    s32         psycho_max;     //!< 必殺技エネルギーの最大値
    s32         psycho_recover; //!< 必殺技エネルギーの回復力

    static constexpr s32 STAT_MAX = 6;    //!< 能力の最大段階

    float MaxHP() const { return 55.0f + 15.0f * stamina; }
    float MoveSpeed() const { return 0.42f + 0.06f * speed; }
    float Power() const { return 4.0f + 2.0f * power; }
    float PsychoMax() const { return 40.0f + 20.0f * psycho_max; }
    float PsychoRecover() const { return 2.0f + 2.0f * psycho_recover; }
};

//! @brief 選べるキャラクターの一覧
std::span<const CharacterSpec> GetCharacterSpecs();

//! @brief プレイヤー1人ぶんの操作キー(DxLibのキーID)
struct PlayerKeys
{
    int up, down, left, right;    //!< 移動
    int action;                   //!< 拾う・投げる
    int dodge;                    //!< 前転回避
    int crouch;                   //!< しゃがみ
    int slam;                     //!< 叩きつけ
    int behind;                   //!< 背後投げ
    int psycho;                   //!< 必殺技
};

//! @brief 試合の参加設定。選択画面で書き換え、試合開始時に読む(シーンをまたぐため静的に保持する)
struct MatchSetup
{
    static constexpr u32 LOCAL_PLAYERS = 2;    //!< 1台で操作できる人数
    static constexpr u32 PARTICIPANTS  = 4;    //!< 試合の参加人数(足りないぶんはNPC)

    //! @brief 操作するプレイヤー1人ぶんの設定
    struct Entry
    {
        bool       joined    = true;                   //!< 参加するか(しなければNPCが入る)
        u32        character = 0;                      //!< キャラクター番号
        PsychoType psycho    = PsychoType::Thunder;    //!< 必殺技
    };

    std::array<Entry, LOCAL_PLAYERS> entries{};    //!< 1P・2Pの設定

    //! @brief 現在の設定の取得
    static MatchSetup& Get();

    //! @brief プレイヤーごとの操作キーの取得
    //! @param index プレイヤー番号(0=1P)
    static const PlayerKeys& GetKeys(u32 index);
};

}    // namespace PoyPoy
