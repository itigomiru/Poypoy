//---------------------------------------------------------------------------
//! @file   ComponentPickUp.h
//! @brief  投げ物を拾う・持つ・投げるコンポーネント
//---------------------------------------------------------------------------
#pragma once
#include "ComponentThrowable.h"
#include <System/Scene.h>
#include <System/Component/Component.h>

USING_PTR(ComponentPickUp);
USING_PTR(ComponentKnockback);

namespace PoyPoy {
class Character;
}

//! @brief 投げ物を拾って頭上に持ち、投げるコンポーネント。
//!        拾うキーを長押しすると力を溜め、離すと溜めたぶん遠くへ投げる(溜めている間は落下地点が分かる)。
//!        投げ方は「通常」「叩きつけ」の2種類で、必殺技は ComponentPsycho があるときに使える。
//!        目の前でダウンしている相手キャラクターも、同じように持ち上げて投げられる。
class ComponentPickUp : public Component
{
public:
    BP_COMPONENT_DECL(ComponentPickUp, u8"持ち上げる");
    void Update() override;
    void LateUpdate() override;
    void Exit() override;

    void GUI() override;

    //! @brief 投げ方
    enum class ThrowKind {
        Normal,    //!< 向いている方向へ遠くに投げる
        Slam,      //!< 目の前の地面へ叩きつける(射程は短いが威力が上がる)
    };

    enum class PickUpState {
        None,
        PickingUp,   // 持ち上げている途中(動けない)
        Holding,     // 持ち上げている
        Charging,    // 投げる力を溜めている(動けない。移動キーで向きだけ変えられる)
        PsychoAim,   // 必殺技の向きを決めている(動けない。移動キーで向きだけ変えられる)
        Throwing,    // 投げた直後(投げアニメーション再生中。硬直が終われば操作できる)
    };

    //! @brief 拾得・投擲キーの設定(インスタンス単位。既定はSPACE)
    //! @param [in] key DxLibキーID(KEY_INPUT_*)
    void SetActionKey(int key) { key_action_ = key; }

    //! @brief 拾得・投擲キーの取得
    int GetActionKey() const { return key_action_; }

    //! @brief 叩きつけ・必殺技キーの設定
    //! @param [in] slam   叩きつけキー
    //! @param [in] psycho 必殺技キー
    void SetSubKeys(int slam, int psycho)
    {
        key_slam_   = slam;
        key_psycho_ = psycho;
    }

    //! @brief 投げ物を、待ち時間なしで手に持つ(プログラムから持たせる用。キー入力は通らない)
    //! @param throwable 持つ投げ物(拾えない状態なら何もしない)
    void ExecutePickUp(const ComponentThrowablePtr& throwable);

    //! @brief 投擲実行(同上)
    //! @param [in] kind       投げ方
    //! @param [in] speed_rate 初速度に掛ける倍率(叩きつけには影響しない)
    //! @param [in] damage_rate ダメージに掛ける倍率
    void ExecuteThrow(ThrowKind kind = ThrowKind::Normal, float speed_rate = 1.0f, float damage_rate = 1.0f);

    //! @brief 溜めている投げ、または狙っている必殺技が飛ぶ道筋の取得
    //! @param [out] point 道筋の上の位置(1.0なら落下地点。足元と同じ高さの地面)
    //! @param [in]  rate  道筋のどこか(0.0で手を離す位置、1.0で落下地点)
    //! @return 溜めているか、必殺技を狙っている途中ならtrue
    bool GetAimPoint(float3* point, float rate = 1.0f) const;

    //! @brief 道筋の先が落下地点か(まっすぐ飛ぶ必殺技を狙っている間は、飛んでいく方向だけを示すのでfalse)
    bool IsAimLanding() const;

    //! @brief 相手を追う必殺技を狙っている間の、狙っている相手の取得
    //! @return 狙っていない、または狙える相手がいなければ空
    std::shared_ptr<PoyPoy::Character> GetAimTarget() const;

    //! @brief 狙っている相手を、画面で右隣か左隣の人に変える
    //! @param step 1なら右、-1なら左
    void ShiftAimTarget(int step);

    //! @brief 必殺技の向きを決めている途中か
    bool IsPsychoAiming() const { return state_ == PickUpState::PsychoAim; }

    //! @brief 持っている投げ物で、必殺技の狙いを付け始める(投げ物を持っていて、エネルギーが足りるときだけ)
    //! @param release_key 0以外なら、どの種類でも、このキーを離したときに放つ(開発用のキー)
    void StartPsychoAim(int release_key = 0);

    //! @brief 投げ物を手に持っている状態か(持ち上げ途中・溜め中を含む)
    bool IsCarrying() const;

    //! @brief 投げた直後の硬直中か(歩く・拾う・前転・しゃがみができない)
    bool IsStunned() const { return stun_left_ > 0.0f; }

    //! @brief 溜め具合の取得
    //! @return 0.0～1.0
    float GetChargeRate() const;

    //! @brief 持っている物を投げたとき、足元から落ちる所までの距離の取得(壁での跳ね返りは考えない)
    //! @param charge 溜め具合(0.0f～1.0f)
    float GetThrowRange(float charge) const;

    //! @brief 持っている物を、力を溜める必殺技で放ったときの距離の取得
    //! @param charge 溜め具合(0.0f～1.0f)
    float GetPsychoRange(float charge) const;

    //! @brief 必殺技の溜め具合の取得
    //! @return 0.0～1.0
    float GetPsychoChargeRate() const;

    //! @brief 今持っている相手キャラクターの取得(抜け出した・消えた相手はnullptr)
    ComponentKnockbackPtr GetHeldCharacter() const;

    //! @brief 今キーを押すと掴める、ダウン中の相手の取得(いなければnullptr)
    ComponentKnockbackPtr GetTargetCharacter() const { return target_character_.lock(); }

    //! @brief 今持っている投げ物の取得(壊れて消えた・奪われた物はnullptr)
    ComponentThrowablePtr GetHeld() const;

    //! @brief 今離すとジャスト溜めになるか(溜めきった瞬間の前後だけtrue)
    bool IsJustTiming() const;

    //! @brief キャラクターが向いている水平方向の取得
    float3 GetForward() const;

    //! @brief ジャスト溜めで投げたことを知らせる文字の、残りの割合の取得
    //! @return 1.0(投げた瞬間)～0.0(出さない)
    float GetJustNotice() const;

    //! @brief 持っている物を投げずにその場へ落とす
    void DropHeld();

    PickUpState GetState() const { return state_; }

    //! @brief 今キーを押すと拾える投げ物の取得(一番近い1つだけ)
    //! @return 拾える物が無い・持っている途中ならnullptr
    ComponentThrowablePtr GetTarget() const { return target_.lock(); }

    //! @brief 拾える投げ物を目立たせる色の設定
    //! @param color 色(RGB 0.0～1.0)
    void SetHighlightColor(const float3& color) { highlight_color_ = color; }

private:
    //! @brief 今の溜め具合での初速度の倍率
    float GetChargeSpeedRate() const;

    //! @brief 決まった倍率の速さで投げたとき、足元から落ちる所までの距離の取得
    //! @param speed_rate 初速度に掛ける倍率
    float GetRange(float speed_rate) const;

    //! @brief 今拾える物を探して、一番近い物を target_ か target_character_ に覚える
    void FindTarget();

    //! @brief 投げ物を手に取る
    //! @return 取れたならtrue
    bool TakeThrowable(const ComponentThrowablePtr& throwable);

    //! @brief 今拾える物を目立たせる(投げ物は縁取り、ダウン中の相手は足元の魔法陣)
    void ShowTarget();

    //! @brief 投げ物を持っている間だけ、両腕を挙げた姿勢にする(足は移動のアニメーションのまま)
    void UpdateArms();

    //! @brief 持っている物の下に、浮かせている魔法陣と粉を出す
    //! @param carrying 持っているか(falseなら薄くして消す)
    void UpdateMagic(bool carrying);

    //! @brief ダウン中の相手を持ち上げる
    //! @return 持てたならtrue
    bool TakeCharacter(const ComponentKnockbackPtr& character);

    //! @brief 持っている相手キャラクターを投げる
    //! @param kind       投げ方
    //! @param speed_rate 初速度に掛ける倍率
    //! @param damage_rate ダメージに掛ける倍率
    void ThrowCharacter(ThrowKind kind, float speed_rate, float damage_rate);

    //! @brief 持っている投げ物を必殺技として放つ
    void FirePsycho();

    //! @brief 狙っている相手が狙えなくなっていたら、選び直す
    void UpdateAimTarget();

    //! @brief 投げ終わった状態にする
    void FinishThrow();

    //! @brief 必殺技のエネルギーを、拾う・投げるの行動ぶん回復する
    void RecoverPsycho();

    PickUpState               state_ = PickUpState::None;
    ComponentKnockbackWeakPtr target_character_;    //!< 今キーを押すと掴める、ダウン中の相手
    ComponentThrowableWeakPtr target_{};       //!< 今キーを押すと拾える投げ物(目立たせる対象)
    ComponentThrowableWeakPtr held_{};         //!< 持っている投げ物(同上)
    ComponentKnockbackWeakPtr held_character_{};              //!< 持っている相手キャラクター(同上)
    float3                    grab_offset_ = {0, 0, 0};       //!< 掴んだ瞬間の、自分から見た相手の位置
    float                     grab_side_   = 1.0f;            //!< 持った相手の頭が左右どちらを向くか(1.0か-1.0)
    float                     target_angle_ = 0.0f;           //!< 掴める相手の足元に出す魔法陣の回転角(ラジアン)

    float3 highlight_color_ = {1.0f, 0.9f, 0.4f};    //!< 拾える投げ物を目立たせる色

    bool arms_raised_ = false;    //!< 両腕を挙げた姿勢にしているか

    float3 circle_pos_   = {0.0f, 0.0f, 0.0f};    //!< 魔法陣の位置
    float3 circle_normal_ = {0.0f, 1.0f, 0.0f};    //!< 魔法陣の面が向く方向(持っている物の方向)
    float3 circle_side_   = {1.0f, 0.0f, 0.0f};    //!< 魔法陣の面に沿った左右の方向
    float  circle_rate_  = 0.0f;                  //!< 魔法陣の現れ具合(0.0～1.0)
    float  circle_solid_ = 0.0f;                  //!< 頂点に着いてから不透明になった度合い(0.0～1.0)
    float  circle_angle_ = 0.0f;                  //!< 魔法陣の回転角(ラジアン)
    int    dust_         = -1;                    //!< 魔法陣から出る粉の再生番号(-1は未再生)

    float lift_time_  = 0.0f;     //!< 持ち上げにかかる時間(秒)
    float lift_left_  = 0.0f;     //!< 持ち上げ終わるまでの残り(秒)
    float throw_left_ = 0.0f;     //!< 投げアニメーションの残り(秒)
    float stun_left_  = 0.0f;     //!< 投げた直後の硬直の残り(秒)
    float charge_time_ = 0.0f;    //!< 溜めている時間(秒)
    std::weak_ptr<PoyPoy::Character> aim_target_;    //!< 相手を追う必殺技で狙っている相手
    float shift_wait_  = 0.0f;    //!< 狙う相手を次に変えられるまでの残り(秒)
    float psycho_time_ = 0.0f;    //!< 必殺技の向きを決めている時間(秒。力を溜める必殺技では、溜めている時間)
    float just_left_ = 0.0f;      //!< ジャスト溜めの文字を出す残り(秒)
    float hold_limit_ = -1.0f;    //!< 溜めていられる時間の上限(秒。-1は無制限)
    float hold_time_  = -1.0f;    //!< 溜めていられる残り(秒。-1は無制限。0で自動で投げる)

    int psycho_release_key_ = 0;          //!< 離すと必殺技を放つキー(0なら、いつもの必殺技キー)
    int key_action_ = KEY_INPUT_SPACE;    //!< 拾得・投擲キー(インスタンス単位。ランタイム設定のみでセーブ対象外)
    int key_slam_   = KEY_INPUT_Q;        //!< 叩きつけキー(同上)
    int key_psycho_ = KEY_INPUT_E;        //!< 必殺技キー(同上)

    //--------------------------------------------------------------------
    //! @name Cereal処理
    //--------------------------------------------------------------------
    //@{
    //! @brief セーブ
    // @param arc アーカイバ
    // @param ver バージョン
    CEREAL_SAVELOAD(arc, ver) { arc(cereal::make_nvp("Component", cereal::base_class<Component>(this))); }
    //@}
};
