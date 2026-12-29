//---------------------------------------------------------------------------
//!	@file	PoyPoy_Character.h
//! @brief	PoyPoy_Character
//---------------------------------------------------------------------------
#pragma once
#include <System/Object.h>

namespace PoyPoy {
USING_PTR(Character);

//! @brief 1試合ぶんの得点の内訳(本人が消えた後も結果表示で使うため、試合側と共有する)
struct MatchScore
{
    s32 direct_hits  = 0;    //!< 投げ物や必殺技を相手に当てた回数
    s32 lucky_points = 0;    //!< ゴールドハートで得た点
};

//! @brief キャラごとに HP・パワー・素早さ を持たせるためのキャラクター共通ベースクラス。
//!        Player や Dummy など キャラクター扱いされるオブジェクトの基底として使う。
class Character : public Object
{
public:
    BP_OBJECT_DECL(Character, "PoyPoy::Character");

    //! @brief 初期化
    //! @return 初期化終了
    bool Init() override;

    //! @brief 最大HP取得
    inline float GetMaxHP() const { return max_hp_; }

    //! @brief 最大HP設定(現在HPが新しい最大を超える場合は切り詰める)
    CharacterPtr SetMaxHP(float hp);

    //! @brief 現在HP取得
    inline float GetHP() const { return hp_; }

    //! @brief 現在HP設定(0以上・最大HP以内に収める。倒れたあとは0のまま)
    CharacterPtr SetHP(float hp);

    //! @brief 生存しているか
    inline bool IsAlive() const { return hp_ > 0.0f; }

    //! @brief 必殺技の追尾やNPCが狙ってよい相手か(倒れた人と、吹き飛び・ダウン中・持たれている間の人は狙わない)
    bool IsTargetable() const;

    //! @brief パワー(攻撃力)取得
    inline float GetPower() const { return power_; }

    //! @brief パワー(攻撃力)設定
    CharacterPtr SetPower(float power);

    //! @brief 素早さ(移動速度)取得
    inline float GetMoveSpeed() const { return move_speed_; }

    //! @brief 素早さ(移動速度)設定
    CharacterPtr SetMoveSpeed(float speed);

    //! @brief ダメージ適用(HPが減って0以下になったら倒れる)
    //! @param damage ダメージ量(0以下は無視)
    void ApplyDamage(float damage);

    //! @brief HP0で倒れたか取得
    inline bool IsDying() const { return dying_; }

    //! @brief 服の色の設定(モデルの青い部分を塗り替える)
    //! @param color 色(リニアの値)
    void SetBodyColor(const float3& color);

    //! @brief 服の色の取得(リニアの値)
    inline const float3& GetBodyColor() const { return body_color_; }

    //! @brief 相手に当てた回数を1増やす
    inline void AddDirectHit() { score_->direct_hits++; }

    //! @brief ラッキーポイントを加える
    //! @param points 加える点
    inline void AddLuckyPoints(s32 points) { score_->lucky_points += points; }

    //! @brief 得点の内訳の取得
    //! @return 得点(試合側と共有)
    inline const std::shared_ptr<MatchScore>& GetScore() const { return score_; }

protected:
    //! @brief HP0での死亡処理(起き上がらないダウン体になって残る。倒れる仕組みを持たないものは消える)
    virtual void OnDeath();

    float max_hp_     = 100.0f;    //!< 最大HP
    float hp_         = 100.0f;    //!< 現在HP
    float power_      = 10.0f;     //!< パワー(攻撃力)
    float move_speed_ = 0.3f;      //!< 素早さ(移動速度)
    bool  dying_      = false;     //!< HP0で倒れたか
    float3 body_color_ = {1.0f, 1.0f, 1.0f};    //!< 服の色(リニアの値)

    std::shared_ptr<MatchScore> score_ = std::make_shared<MatchScore>();    //!< 得点の内訳
};
}    // namespace PoyPoy
