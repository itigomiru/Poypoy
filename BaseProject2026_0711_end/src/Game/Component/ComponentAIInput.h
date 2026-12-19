//---------------------------------------------------------------------------
//!	@file	ComponentAIInput.h
//! @brief	AI入力
//---------------------------------------------------------------------------
#pragma once
#include <random>
#include <vector>
#include <System/Scene.h>
#include <System/Component/Component.h>
#include <Game/Component/ComponentInput.h>

USING_PTR(ComponentAIInput);

//===========================================================================
//! @brief AI入力
//! @details 相手との距離や向きから行動を判断し、PlayerInputと同じ押下検証APIで
//!          仮想キーを出力します。キャラ本体は入力の出所を意識しません。
//!          落ちていて誰も持っていない物があれば、近寄ってアクションキーを押します。
//===========================================================================
class ComponentAIInput : public ComponentInput
{
public:
    BP_COMPONENT_DECL(ComponentAIInput, u8"AI入力");

    void Init() override;

    void PreUpdate() override;

    void GUI() override;

    //! @brief ターゲットをセットします
    ComponentAIInputPtr SetTarget(ObjectPtr target);

    //! @brief 現在のターゲットを取得します
    ObjectPtr GetTarget() const;

    //! @brief 移動キーをセットします
    //! @details オーナーに ComponentStateIdleWalk がある場合はそのキーが正です。
    //!          IdleWalk が無いオーナーに対してだけ使われます。
    ComponentAIInputPtr SetMoveKeys(int up, int down, int left, int right);

    //! @brief アクションキーをセットします
    //! @details attack は基底のアクションキーとして、他3つはAI専用の追加キーとして設定します
    ComponentAIInputPtr SetActionKeys(int attack, int defend, int dodge, int skill);

    //! @brief 距離判定をセットします
    ComponentAIInputPtr SetRange(float attack_range, float min_distance, float skill_range);

    //! @brief 投擲クールダウンのランダム間隔をセットします(フレーム)
    ComponentAIInputPtr SetCooldown(u32 throw_cd_min, u32 throw_cd_max);

private:
    enum class Action
    {
        Idle,
        Approach,
        Retreat,
        Pickup,
        Attack,
        Throw,
        Defend,
        Dodge,
        Skill,
    };

    ObjectPtr SearchTarget();
    ObjectPtr SearchPickupItem(float3& out_dir, float& out_distance) const;
    ObjectPtr GetPickupItem();
    bool      IsCarrying() const;
    bool      IsTargetValid() const;
    bool      HandlePickup(std::vector<int>& presses);
    float3    GetFrontVector() const;
    float3    GetTargetDirection(const ObjectPtr& target, float& distance) const;
    void      AddMoveKeys(std::vector<int>& presses, const float3& dir) const;

    static const char* ActionName(Action action);

    Action action_ = Action::Idle;
    bool   was_carrying_ = false; //!< 前フレームの所持状態(拾得直後のポーズ検知用)

    u32 throw_left_ = 0;       //!< 投擲クールダウン残フレーム
    u32 skill_left_  = 0;    //!< スキルクールダウン残フレーム
    u32 defend_left_ = 0;    //!< 防御継続残フレーム
    u32 dodge_left_  = 0;    //!< 回避継続残フレーム
    u32 pickup_pause_left_ = 0; //!< 拾得後ポーズ残フレーム
    u32 throw_pause_left_  = 0; //!< 投擲後ポーズ残フレーム

    float3 dodge_dir_ = {0, 0, 0};    //!< 回避の横移動方向

    mutable std::mt19937 rng_ = std::mt19937(std::random_device{}());

    ObjectWeakPtr target_;
    ObjectWeakPtr pickup_item_;    //!< 拾い対象として確保中の物(未確保なら null)

    // IdleWalk が無いオーナー用の移動キー(ある場合は IdleWalk のキーが正)
    int key_up_    = KEY_INPUT_W;
    int key_down_  = KEY_INPUT_S;
    int key_left_  = KEY_INPUT_A;
    int key_right_ = KEY_INPUT_D;

    int key_defend_ = 0;
    int key_dodge_  = 0;
    int key_skill_  = 0;

    float attack_range_ = 8.0f;     //!< 防御・回避を判断する近接距離
    float min_distance_ = 4.0f;     //!< これ以上近づかない距離
    float skill_range_  = 12.0f;    //!< スキル可能距離
    float throw_range_  = 14.0f;    //!< 手持ちの物をプレイヤーへ投擲する距離
    float throw_min_distance_ = 8.0f; //!< 投擲の最小距離(これより近いと投げ物がターゲットを越えて飛び当たらない)

    u32 throw_cd_min_ = 60;     //!< 投擲間隔の最小(フレーム)
    u32 throw_cd_max_ = 180;    //!< 投擲間隔の最大(フレーム)
    u32 skill_cooldown_  = 300;    //!< スキルクールダウン(フレーム)

    float pickup_range_        = 12.0f;    //!< この距離で拾得キーを押す
    float pickup_search_range_ = 40.0f;    //!< 拾える物の索敵距離
    u32   pickup_cooldown_     = 30;       //!< 拾得キーの再押下間隔(フレーム)
    u32   pickup_pause_min_    = 30;       //!< 拾得後ポーズの最小(フレーム)
    u32   pickup_pause_max_    = 90;       //!< 拾得後ポーズの最大(フレーム)
    u32   throw_pause_min_     = 30;       //!< 投擲後ポーズの最小(フレーム)
    u32   throw_pause_max_     = 90;       //!< 投擲後ポーズの最大(フレーム)

    u32 pickup_left_ = 0;    //!< 拾得キークールダウン残フレーム

    u32 defend_percent_ = 2;     //!< 防御発動確率(%)
    u32 defend_frames_  = 30;    //!< 防御継続フレーム
    u32 dodge_percent_  = 1;     //!< 回避発動確率(%)
    u32 dodge_frames_   = 15;    //!< 回避継続フレーム

    //--------------------------------------------------------------------
    //! @name Cereal処理
    //--------------------------------------------------------------------
    //@{

    //! @brief セーブ
    // @param arc アーカイバ
    // @param ver バージョン
    CEREAL_SAVELOAD(arc, ver)
    {
        arc(CEREAL_NVP(target_),

            CEREAL_NVP(key_up_),
            CEREAL_NVP(key_down_),
            CEREAL_NVP(key_left_),
            CEREAL_NVP(key_right_),

            CEREAL_NVP(key_defend_),
            CEREAL_NVP(key_dodge_),
            CEREAL_NVP(key_skill_),

            CEREAL_NVP(attack_range_),
            CEREAL_NVP(min_distance_),
            CEREAL_NVP(skill_range_),
            CEREAL_NVP(throw_range_),

            CEREAL_NVP(throw_cd_min_),
            CEREAL_NVP(throw_cd_max_),
            CEREAL_NVP(skill_cooldown_),

            CEREAL_NVP(defend_percent_),
            CEREAL_NVP(defend_frames_),
            CEREAL_NVP(dodge_percent_),
            CEREAL_NVP(dodge_frames_));

        // 入力の基底もたどってアクションキーを保存する
        arc(cereal::make_nvp("Component", cereal::base_class<ComponentInput>(this)));
    }
};

CEREAL_CLASS_VERSION(ComponentAIInput, 1);
