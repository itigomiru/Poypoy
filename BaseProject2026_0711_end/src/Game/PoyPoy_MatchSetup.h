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
    s32         power;          //!< パワー(持ち上げる速さと、溜めていられる長さ)
    s32         psycho_recover; //!< 必殺技エネルギーの回復力
    DirectX::XMFLOAT3 color;    //!< 服の色(リニアの値。元の布が暗いので、明るい色は1を超えてよい)

    static constexpr s32 STAT_MAX = 6;    //!< 能力の最大段階

    float MaxHP() const;
    float MoveSpeed() const;
    float Power() const;
    float PsychoRecover() const;
};

//! @brief 選べるキャラクターの一覧
std::span<const CharacterSpec> GetCharacterSpecs();

//! @brief プレイヤー1人ぶんの操作キー(DxLibのキーID、または Input::PadKey() のID)
struct PlayerKeys
{
    int up, down, left, right;    //!< 移動
    int action;                   //!< 拾う・投げる
    int dodge;                    //!< 前転回避
    int crouch;                   //!< しゃがみ
    int slam;                     //!< 叩きつけ
    int psycho;                   //!< 必殺技
    int cancel;                   //!< 選択画面での取り消し
};

//! @brief NPCの強さ
enum class NpcLevel : u32 {
    Easy,
    Normal,
    Hard,
    Max,
};

//! @brief 試合の参加設定。選択画面で書き換え、試合開始時に読む(シーンをまたぐため静的に保持する)
struct MatchSetup
{
    static constexpr u32 PARTICIPANTS = 4;    //!< 試合の参加人数(枠の数。PLAYERが入らない枠はNPC)

    static constexpr u32 KEYBOARDS = 2;                             //!< キーボードを分けて使える人数
    static constexpr u32 DEVICES   = KEYBOARDS + Input::PAD_MAX;    //!< 操作に使える機器の数(キーボード1・2、パッド1～4の順)

    //! @brief 枠1つぶんの設定
    struct Entry
    {
        bool       joined    = false;                  //!< PLAYERが操作するか(falseならNPCが入る)
        u32        device    = 0;                      //!< 操作に使う機器の番号
        u32        character = 0;                      //!< キャラクター番号
        PsychoType psycho    = PsychoType::Thunder;    //!< 必殺技
    };

    std::array<Entry, PARTICIPANTS> entries{};    //!< 1P～4Pの枠の設定
    NpcLevel npc_level = NpcLevel::Normal;        //!< NPCの強さ(NPC全員に共通)

    //! @brief 現在の設定の取得
    static MatchSetup& Get();

    //! @brief 全部の枠をNPCに戻し、1Pの枠だけ指定した機器のPLAYERにする(選んだキャラクターは残す)
    //! @param device 1Pが使う機器の番号
    void Reset(u32 device);

    //! @brief 機器を使っている枠の番号の取得
    //! @return 枠の番号(使われていなければ PARTICIPANTS)
    u32 FindSlot(u32 device) const;

    //! @brief 機器ごとの操作キーの取得
    //! @param device 機器の番号
    static const PlayerKeys& GetKeys(u32 device);

    //! @brief 決定キーを今押した機器の取得(タイトルなど、誰が押してもよい場面用)
    //! @return 機器の番号(誰も押していなければ DEVICES)
    static u32 FindPressedDevice();
};

}    // namespace PoyPoy
