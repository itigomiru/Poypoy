//---------------------------------------------------------------------------
//!	@file	InGame.h
//! @brief	InGame
//---------------------------------------------------------------------------
#pragma once
#include <System/Scene.h>
#include "GameManager.h"
#include "PoyPoy_Character.h"
#include "PoyPoy_MatchSetup.h"
#include <array>
#include <memory>
#include <string>
#include <vector>

namespace PoyPoy {

class Player;

class InGame : public Scene::Base
{
public:
    BP_CLASS_DECL(InGame, u8"PoyPoy::InGame");

    //! @brief 初期化
    //! @return 初期化済み
    bool Init() override;

    void Update() override;

    void LateDraw() override;

    //! @brief 終了(ヒットストップの途中で試合が終わっても、次の画面の時間が遅くならないように戻す)
    void Exit() override;

    //! @brief 試合進行管理の取得(HUDの残り時間表示元)
    //! @return マッチマネージャ
    GameManager& GetGameManager() { return game_manager_; }

    //! @brief 試合が決まったか(結果画面へ移るまでの演出の間もtrue)
    bool IsFinished() const { return finished_; }

    //! @brief 参加者数の取得
    size_t GetParticipantCount() const { return participants_.size(); }

    //! @brief 参加者のキャラクターの取得(登録順なので倒れても並びは変わらない)
    //! @param index 参加者番号(0～)
    //! @return キャラクター(既に倒れて消えていればnullptr)
    CharacterPtr GetParticipant(size_t index) const { return participants_[index].character_.lock(); }

    //! @brief 参加者の得点の取得(倒れた後も有効)
    //! @param index 参加者番号(0～)
    const MatchScore& GetParticipantScore(size_t index) const { return *participants_[index].score_; }

private:
    //! @brief 対戦参加者(勝敗判定に参加するキャラクター)
    struct Participant {
        u32 id;                         //!< GameManagerのプレイヤーID
        std::string name;               //!< 結果表示用の名称
        std::weak_ptr<Character> character_;    //!< 参加キャラクター(シーン除去後はlock不可)
        std::shared_ptr<MatchScore> score_;     //!< 得点(キャラクターと共有。消えた後も残る)
        bool reported_ = false;         //!< GameManagerへ死亡を通知済みか(二重通知防止)
        s32  survived_ = 0;             //!< 倒れた時点で自分より先に倒れていた人数(生存中は未使用)
    };

    //! @brief 対戦参加者を GameManager に登録する(キャラクター生成直後に呼ぶ)
    //! @param [in] character  参加キャラクター
    //! @param [in] fallback_name 名前が未設定の場合の表示名
    void RegisterParticipant(const CharacterPtr& character, const char* fallback_name);

    //! @brief 参加者の死亡を検知して GameManager へ通知する(1回のみ)
    void CheckDeaths();

    //! @brief 全参加者の成績を作る(合計点の高い順)
    std::vector<GameManager::Standing> MakeStandings() const;

    //! @brief 時間切れの勝者を決める(合計点が単独で最も高い生存者)
    //! @return 勝者ID(同点ならInvalidPlayerID=引き分け)
    u32 ResolveTimeUp() const;

    //! @brief 試合終了時の処理(結果保存とGameOver遷移。多重遷移は無視)
    //! @param [in] winner_id 勝者ID(引き分けはInvalidPlayerID)
    void OnMatchFinished(u32 winner_id);

    GameManager                game_manager_;    //!< 試合進行管理
    std::vector<Participant>   participants_;    //!< 対戦参加者
    bool                       finished_ = false;    //!< 試合終了処理が既に走ったか(多重遷移防止)

    // T2 dev 検証フック用(--t2-test 時のみ参照。通常プレイでは触れない)
    float                  t2_time_ = 0.0f;    //!< T2フック経過時間(秒)
    int                    t2_stage_ = 0;    //!< T2フック進行段階
    std::array<std::weak_ptr<Player>, MatchSetup::PARTICIPANTS> players_;    //!< 枠ごとのPLAYER(NPCの枠は空)
    std::weak_ptr<Object>  t2_rock1_;    //!< T2フック: 1Pが投げたRock
    std::weak_ptr<Object>  t2_rock2_;    //!< T2フック: 2Pが投げたRock
    bool                   controls_applied_ = false;    //!< キー割当てを適用したか(コンポーネント正式昇格後の最初のUpdateで適用)

    float countdown_ = 0.0f;    //!< 試合開始までの残り時間(秒)
    float finish_time_ = 0.0f;    //!< 試合が決まってからの時間(秒)
    std::string finish_text_;       //!< 勝者を知らせる文字
    std::weak_ptr<Character> winner_;    //!< 勝者(引き分けなら空)
    bool  time_up_     = false;    //!< 時間切れで終わったか
    bool  celebrated_  = false;    //!< 勝者が喜び始めたか

    //! @brief 試合が決まってから結果画面へ移るまでの演出を進める
    void UpdateFinish();

    float go_time_   = 0.0f;    //!< 「GO!」を出しておく残り時間(秒)

    //! @brief 試合開始前の 3、2、1 を進める
    void UpdateCountdown();

    //! @brief 全員が自分から動けるようにする、または止める(物や爆発は止めない)
    void SetCanAct(bool can_act);

    //! @brief Player生成後にキー割当てを適用する(1回のみ。コンポーネント正式昇格が必要)
    void ApplyControlsOnce();
};

}    // namespace PoyPoy
