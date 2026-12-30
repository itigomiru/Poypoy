//---------------------------------------------------------------------------
//! @file   ComponentKnockback.h
//! @brief  ノックバックコンポーネント(投げ物を体躯で受け止めてノックバックする)
//---------------------------------------------------------------------------
#pragma once
#include <Game/PoyPoy_Params.h>
#include <System/Scene.h>
#include <System/Component/Component.h>
#include <System/Component/ComponentCollision.h>
#include <System/Component/ComponentCollisionCapsule.h>
#include <System/Component/ComponentModel.h>

USING_PTR(ComponentThrowable);
USING_PTR(ComponentKnockback);

//! @brief 体躯と同じ形状の受け用コリジョンを自分で持ち、THROWABLEが当たると
//!        ノックバック→無敵時間(点滅)→通常復帰を行うコンポーネント。
//!        Player/DummyなどのオーナーにAddComponentして使う。
class ComponentKnockback : public Component
{
public:
    BP_COMPONENT_DECL(ComponentKnockback, u8"ノックバック");

    void Init() override;

    void Update() override;

    //! @brief 飛んできた投げ物を体で受ける(ダメージとノックバック。当たらない状態なら何もしない)
    //! @param throwable 当たった投げ物
    //! @param position  当たった位置
    //! @param toward    押し戻される方向
    void ReceiveThrowable(const ComponentThrowablePtr& throwable, const float3& position, const float3& toward);

    //! @brief ノックバック中かを取得(ノックバック中の操作不可の判定に使う)
    bool IsKnockingBack() const { return knocking_; }

    //! @brief 爆風ダメージを受けない状態かを取得
    //! @details 爆弾の直撃は「ノックバック開始→数フレーム後に爆風ダメージ」の順で処理されるため、
    //!          ノックバック開始直後(BLAST_ACCEPT_TIME)だけは爆風ダメージを受け付ける
    bool IsBlastInvincible() const { return IsInvincible() && !(knocking_ && knock_elapsed_ < BLAST_ACCEPT_TIME); }

    //! @brief ノックバック中または無敵時間中かを取得(当たり判定なしの判定に使う)
    bool IsInvincible() const { return knocking_ || invincible_left_ > 0.0f || dodge_invincible_left_ > 0.0f; }

    //! @brief ノックバック中またはノックバック後の無敵時間中かを取得(前転回避の開始可否の判定に使う。前転回避の無敵時間は含まない)
    bool IsKnockInvincible() const { return knocking_ || invincible_left_ > 0.0f; }

    //! @brief 点滅を伴わない無敵時間を開始する(前転回避など用)
    //! @param time 無敵時間(秒)
    void StartSilentInvincible(float time)
    {
        // すでにノックバック中・既存の無敵時間中の場合は上書きしない
        if(knocking_ || invincible_left_ > 0.0f)
            return;

        dodge_invincible_left_ = time;
        if(auto col = target_.lock())
            col->SetCollisionStatus(ComponentCollision::CollisionBit::DisableHit, true);
    }

    //! @brief ノックバックの速度(一律の強さ)の設定
    //! @param speed 速度
    void SetKnockSpeed(float speed) { knock_speed_ = speed; }
    //! @brief ノックバックの速度の取得
    //! @return 速度
    float GetKnockSpeed() const { return knock_speed_; }

    //! @brief 爆風で吹き飛ばす(爆弾側から呼ぶ。爆心から離れる方向へ直撃と同じノックバックを適用)
    //! @param away_dir 爆心から対象へ向かう世界空間方向
    //! @param scale    強さの倍率(爆弾の爆風は2倍)
    void KnockBack(const float3& away_dir, float scale = 1.0f);

    //! @brief HPが0になったので、起き上がらないダウン体にする(そのあとも何度でも掴んで投げられる)
    void KnockOut();

    //! @brief ダウンしていて掴める状態か(投げられて倒れたときは、続けて掴めないように除く。起き上がらないダウン体は除かない)
    bool IsDown() const { return knocking_ && knock_phase_ == KnockPhase::Lying && (!thrown_ || knocked_out_); }

    //! @brief 相手に持たれているか
    bool IsHeld() const { return knocking_ && knock_phase_ == KnockPhase::Held; }

    //! @brief 指定した相手に持たれているか
    //! @param holder 持っている相手
    bool IsHeldBy(const Object* holder) const { return knocking_ && knock_phase_ == KnockPhase::Held && holder_.lock().get() == holder; }

    //! @brief 倒れているときに頭が向いている方向の取得
    //! @return 水平の単位ベクトル
    const float3& GetKnockDirection() const { return knock_dir_; }

    //! @brief 倒れている体の、頭から足までの軸の上で、指定した位置に一番近い点の取得
    //! @param pos 位置
    //! @return 一番近い点(高さは足元)
    float3 GetClosestPoint(const float3& pos) const;

    //! @brief 倒れているぶん、立っているときより体が指定した方向へ長く伸びている距離の取得
    //! @param dir 水平の単位ベクトル
    //! @return 距離(立っているときは0)
    float GetLieReach(const float3& dir) const;

    //! @brief 持たれている状態にする(ダウン中だけ)
    //! @param holder 持つ相手
    //! @return 持てたならtrue
    bool StartHeld(const ObjectPtr& holder);

    //! @brief 持たれている間の位置を決める(持つ側が毎フレーム呼ぶ)
    //! @param pos    足元の位置
    //! @param height 体の中心の高さ
    //! @param side   横たわる向き(水平の単位ベクトル)
    //! @param front  抜け出したときに降りる方向(水平の単位ベクトル)
    void SetHeldPose(const float3& pos, float height, const float3& side, const float3& front);

    //! @brief 持たれている状態から投げられる
    //! @param pos    手を離す足元の位置
    //! @param height 手を離す高さ(体の中心)
    //! @param velocity 初速度
    //! @param damage_rate 体が当たったときのダメージに掛ける倍率
    void ThrowHeld(const float3& pos, float height, const float3& velocity, float damage_rate = 1.0f);

    //! @brief 持たれている状態から抜け出して降りる(ダメージなし。降りたあとは無敵。起き上がらないダウン体はその場に落ちる)
    void EscapeHeld();

    //! @brief 投げられたときに、体の中心がこの高さから地面に着くまでの時間
    //! @param height 体の中心の高さ
    //! @return 時間(秒)
    static float GetFallTime(float height);

    //! @brief ノックバック終了後の無敵時間の設定
    //! @param time 無敵時間(秒)
    void SetInvincibleTime(float time) { invincible_time_ = time; }
    //! @brief 無敵時間の取得
    //! @return 無敵時間(秒)
    float GetInvincibleTime() const { return invincible_time_; }

    //! @brief 受け用コリジョンの形状の設定(Init前に設定すること)
    //! @param radius 半径
    //! @param height 高さ
    //! @param translate オフセット
    void SetTargetShape(float radius, float height, const float3& translate)
    {
        target_radius_    = radius;
        target_height_    = height;
        target_translate_ = translate;
    }

    //! @brief 受け用コリジョンから呼ばれる当たり処理
    //! @param hitInfo 当たった情報
    void OnKnockHit(const ComponentCollision::HitInfo& hitInfo);

private:
    static constexpr float BLAST_ACCEPT_TIME = 0.1f;    //!< ノックバック開始から爆風ダメージを受け付ける時間(秒)

    //! @brief 吹き飛びの段階
    enum class KnockPhase
    {
        Flying,       // 弧を描いて飛んでいる
        Lying,        // 倒れて滑っている
        GettingUp,    // 起き上がっている
        Held,         // 相手に持たれている
        Escaping,     // 抜け出して降りている
    };

    //! @brief ノックバックを開始する
    //! @param dir   飛ばす方向(水平の単位ベクトル)
    //! @param scale 強さの倍率
    void StartKnock(const float3& dir, float scale);

    //! @brief 吹き飛び中の移動と段階を進める
    //! @param dt 経過時間(秒)
    void UpdateKnock(float dt);

    //! @brief 持たれている残り時間を進める(移動ボタンの連打で早く抜け出せる)
    //! @param dt 経過時間(秒)
    void UpdateHeld(float dt);

    //! @brief 直撃を受ける(ダメージ、投げた人の得点、ヒットエフェクト、吹き飛び)
    //! @param dir      飛ばす方向(水平の単位ベクトル)
    //! @param damage   ダメージ
    //! @param power    吹き飛びの強さの倍率
    //! @param attacker 投げた人
    //! @param position 当たった位置
    //! @param toward   ヒットエフェクトを向ける方向
    //! @param effect   ヒットエフェクトを出すか
    void TakeHit(const float3& dir, float damage, float power, const ObjectPtr& attacker, const float3& position, const float3& toward, bool effect);

    //! @brief 投げられて飛んでいる体が、ほかのキャラクターに当たったかを調べる
    void HitOthers();

    //! @brief 体の当たり判定を、倒れ具合に合わせて傾ける(倒れきると横向き)
    void ApplyBodyPose();

    //! @brief 投げられて地面に落ちたときのダメージと演出
    void LandThrown();

    //! @brief 横たわる向きを変える(仰向けのまま水平に回す)
    //! @param dir 頭が向く方向(水平の単位ベクトル)
    void TurnLying(const float3& dir);

    //! @brief 持たれている間、ほかのキャラや投げ物と押し合わないようにする
    //! @param held 持たれているか(falseで元に戻す)
    void SetBodyHeld(bool held);

    //! @brief 吹き飛びの高さと倒れ具合をモデルに反映する
    void ApplyKnockPose();

    //! @brief 地面に落ちた場所に土ぼこりを出す
    void PlayLandingDust();

    ComponentCollisionCapsuleWeakPtr target_{};    //!< 自分が追加した受け用コリジョン(循環参照回避のためweak)
    ComponentCollisionCapsuleWeakPtr body_{};      //!< 重力を受ける体のコリジョン(循環参照回避のためweak)
    ComponentModelWeakPtr            mdl_{};       //!< 無敵中の点滅制御用モデル(循環参照回避のためweak)

    bool   knocking_              = false;                 //!< ノックバック中か
    float  knock_elapsed_         = 0.0f;                  //!< ノックバック開始からの経過時間(秒)
    float  invincible_left_       = 0.0f;                  //!< ノックバック終了後の無敵時間の残り(秒)
    float  dodge_invincible_left_ = 0.0f;                  //!< 前転回避による点滅なしの無敵時間の残り(秒)
    float3 knock_velocity_        = {0.0f, 0.0f, 0.0f};    //!< ノックバックの速度(水平)
    float3 guard_velocity_ = {0.0f, 0.0f, 0.0f};    //!< しゃがんで爆風を受けて、滑っている速度
    KnockPhase knock_phase_       = KnockPhase::Flying;    //!< 吹き飛びの段階
    float  phase_time_            = 0.0f;                  //!< 今の段階に入ってからの経過時間(秒)
    float3 knock_dir_             = {0.0f, 0.0f, 1.0f};    //!< 飛んでいる方向(水平の単位ベクトル)
    float  knock_rise_            = 0.0f;                  //!< 上向きの速度
    float  knock_height_          = 0.0f;                  //!< 見た目の高さ(体の移動は地面に沿ったまま)
    float  knock_tilt_            = 0.0f;                  //!< 倒れ具合(0.0で直立～1.0で横たわる)
    bool   bounced_               = false;                 //!< 地面で弾んだか
    ObjectWeakPtr holder_{};                               //!< 自分を持っている(投げた)相手
    bool   thrown_                = false;                 //!< 持ち上げて投げられたか
    bool   thrown_hit_            = false;                 //!< 投げられて飛んでいる間に、もうほかのキャラクターに当たったか
    float thrown_rate_ = 1.0f;    //!< 投げられた体が当たったときのダメージに掛ける倍率
    bool   knocked_out_           = false;                 //!< HPが0になって、もう起き上がらないか
    float  held_time_             = 0.0f;                  //!< 持たれている時間(秒)
    float  struggle_              = 0.0f;                  //!< 移動ボタンの連打で縮めた時間(秒)
    float  shake_                 = 0.0f;                  //!< もがいて体が揺れている度合い(0.0～1.0)
    float3 escape_dir_            = {0.0f, 0.0f, 1.0f};    //!< 抜け出したときに降りる方向
    u32    body_hit_group_        = 0;                     //!< 持たれる前の、体のコリジョンが当たる相手(0は持たれていない)
    matrix stand_matrix_          = matrix::identity();    //!< 吹き飛ぶ前のモデルの行列
    matrix body_matrix_           = matrix::identity();    //!< 吹き飛ぶ前の、体のコリジョンの行列
    matrix target_matrix_         = matrix::identity();    //!< 吹き飛ぶ前の、受け用コリジョンの行列
    float  knock_speed_           = PoyPoy::Params::Get("KnockbackBody", "Speed", 40.0f, 0.0f);    //!< ノックバックの速度(一律の強さ)
    float  knock_friction_        = PoyPoy::Params::Get("KnockbackBody", "Friction", 6.0f, 0.0f);    //!< ノックバックの摩擦(毎秒の減速率)
    float  invincible_time_       = PoyPoy::Params::Get("KnockbackBody", "InvincibleTime", 2.0f, 0.0f);    //!< ノックバック終了後の無敵時間(秒)
    bool   flash_on_              = true;                  //!< 点滅の表示状態
    float  flash_left_            = 0.0f;                  //!< 次の点滅切り替えまでの残り(秒)
    float  flash_interval_        = 0.12f;                 //!< 点滅の切り替え間隔(秒)

    float  target_radius_    = 5.0f;                  //!< 受け用コリジョンの半径
    float  target_height_    = 21.0f;                 //!< 受け用コリジョンの高さ
    float3 target_translate_ = {0.0f, 0.0f, 0.0f};    //!< 受け用コリジョンのオフセット
    float  target_mass_      = 50.0f;                 //!< 受け用コリジョンの質量(投げ物より押し負けない重さ)

    std::string hit_effect_path_       = "data/Game/Models/Effect/hit.efkefc";    //!< 投げ物がヒットした地点に出すヒットエフェクト(.efkefc)
    float       hit_effect_scale_      = 2.5f;                                    //!< ヒットエフェクトの表示拡大率
    float       hit_effect_yaw_offset_ = 90.0f;                                   //!< エフェクトの飛散軸が正面(Z)と何度ずれているか
    // エンジン同梱Effekseerを1.80.8へ更新済み(1810=新形式対応、旧1610も後方互換で読める)。

    //--------------------------------------------------------------------
    //! @name Cereal処理
    //--------------------------------------------------------------------
    //@{

    //! @brief セーブ
    // @param arc アーカイバ
    // @param ver バージョン
    CEREAL_SAVELOAD(arc, ver)
    {
        arc(CEREAL_NVP(knock_speed_),
            CEREAL_NVP(knock_friction_),
            CEREAL_NVP(invincible_time_),
            CEREAL_NVP(flash_interval_),
            CEREAL_NVP(target_radius_),
            CEREAL_NVP(target_height_),
            CEREAL_NVP(target_mass_));
        arc(cereal::make_nvp("Component", cereal::base_class<Component>(this)));
    }
    //@}
};
