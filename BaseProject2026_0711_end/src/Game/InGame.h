//---------------------------------------------------------------------------
//!	@file	InGame.h
//! @brief	InGame
//---------------------------------------------------------------------------
#pragma once
#include <System/Scene.h>
#include <Game/Component/ComponentInput.h>
#include "GameManager.h"
#include "PoyPoy_Character.h"
#include <memory>
#include <string>
#include <vector>

namespace PoyPoy {

class Player;

//! @brief 試合開始前のキャラクター設定
struct CharacterConfig
{
    float3      translate;    //!< 生成位置
    ControlType control;      //!< 操作タイプ(Player / AI)

    int attack_key = KEY_INPUT_SPACE;    //!< アクション(攻撃・持ち上げ)キー
    int defend_key = 0;                  //!< 防御キー(AIのみ。0で無効)
    int dodge_key  = 0;                  //!< 回避キー(AIのみ。0で無効)
    int skill_key  = 0;                  //!< スキルキー(AIのみ。0で無効)
};

class InGame : public Scene::Base
{
public:
    BP_CLASS_DECL(InGame, u8"PoyPoy::InGame");

    //! @brief 初期化
    //! @return 初期化済み
    bool Init() override;

    void Update() override;

    //! @brief 試合進行管理の取得(HUDの残り時間表示元)
    //! @return マッチマネージャ
    GameManager& GetGameManager() { return game_manager_; }

private:
    //! @brief 対戦参加者(勝敗判定に参加するキャラクター)
    struct Participant {
        u32 id;                         //!< GameManagerのプレイヤーID
        std::string name;               //!< 結果表示用の名称
        std::weak_ptr<Character> character_;    //!< 参加キャラクター(シーン除去後はlock不可)
        bool reported_ = false;         //!< GameManagerへ死亡を通知済みか(二重通知防止)
    };

    //! @brief 対戦参加者を GameManager に登録する(キャラクター生成直後に呼ぶ)
    //! @param [in] character  参加キャラクター
    //! @param [in] fallback_name 名前が未設定の場合の表示名
    void RegisterParticipant(const CharacterPtr& character, const char* fallback_name);

    //! @brief 参加者の死亡を検知して GameManager へ通知する(1回のみ)
    void CheckDeaths();

    //! @brief 試合終了時の処理(結果保存とGameOver遷移。多重遷移は無視)
    //! @param [in] winner_id 勝者ID(引き分けはInvalidPlayerID)
    void OnMatchFinished(u32 winner_id);

    GameManager                game_manager_;    //!< 試合進行管理
    std::vector<Participant>   participants_;    //!< 対戦参加者
    bool                       finished_ = false;    //!< 試合終了処理が既に走ったか(多重遷移防止)

    // T2 dev 検証フック用(--t2-test 時のみ参照。通常プレイでは触れない)
    float                  t2_time_ = 0.0f;    //!< T2フック経過時間(秒)
    int                    t2_stage_ = 0;    //!< T2フック進行段階
    std::weak_ptr<Player>  player1_;    //!< 1P
    std::weak_ptr<Player>  player2_;    //!< 2P
    std::weak_ptr<Object>  t2_rock1_;    //!< T2フック: 1Pが投げたRock
    std::weak_ptr<Object>  t2_rock2_;    //!< T2フック: 2Pが投げたRock
    bool                   controls_applied_ = false;    //!< キー割当てを適用したか(コンポーネント正式昇格後の最初のUpdateで適用)

    //! @brief Player生成後にキー割当てを適用する(1回のみ。コンポーネント正式昇格が必要)
    void ApplyControlsOnce();
};

}    // namespace PoyPoy
