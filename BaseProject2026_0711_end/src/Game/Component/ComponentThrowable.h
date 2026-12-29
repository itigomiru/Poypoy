#pragma once
#include <System/Scene.h>
#include <System/Component/Component.h>
#include <System/Component/ComponentCollision.h>

#include <functional>

USING_PTR(ComponentThrowable);

class ComponentThrowable : public Component
{
public:
    BP_COMPONENT_DECL(ComponentThrowable, u8"投げられるもの");

    void Init() override;

    void Update() override;
    void Exit() override;

    void GUI() override;

    //! @brief オーナーのコリジョンから呼ばれる当たり処理(重力・バウンド・摩擦をここで扱う)
    //! @param hitInfo 当たった情報
    void OnContact(const ComponentCollision::HitInfo& hitInfo);

    //! @brief 外周の壁に当たったときの処理(跳ね返らず、その場で着弾したことにする)
    void HitWall();

    //! @brief オーバーラップでない実ヒット時に呼ばれるコールバックの設定(爆発などのトリガー用)
    //! @param func コールバック
    void SetContactFunc(std::function<void()> func) { contact_func_ = std::move(func); }

    //! @brief 持ち上げ状態にする(重力・移動を止める)
    void PickUp();

    //! @brief 投げる。指定方向に初速度を設定する
    //! @param dir        投げる方向
    //! @param speed_rate 初速度に掛ける倍率
    void Throw(const float3& dir, float speed_rate = 1.0f);

    //! @brief 投げたときの初速度の設定
    //! @param speed 初速度
    void SetThrowSpeed(float speed) { throw_speed_ = speed; }
    //! @brief 投げたときの初速度の取得
    //! @return 初速度
    float GetThrowSpeed() const { return throw_speed_; }

    //! @brief 重さ(コリジョンの押し戻されにくさ)の設定
    //! @param weight 重さ(0.0f超)
    void SetWeight(float weight)
    {
        weight_ = weight;
        ApplySettings();
    }
    //! @brief 重さの取得
    //! @return 重さ
    float GetWeight() const { return weight_; }

    //! @brief バウンドの強さ(跳返り係数)の設定
    //! @param bounce 跳返り係数(0.0f～1.0f)
    void SetBounce(float bounce) { bounce_ = bounce; }
    //! @brief バウンドの強さ(跳返り係数)の取得
    //! @return 跳返り係数
    float GetBounce() const { return bounce_; }

    //! @brief 摩擦の強さ(摩擦係数)の設定
    //! @param friction 摩擦係数(0.0f～)
    void SetFriction(float friction) { friction_ = friction; }
    //! @brief 摩擦の強さ(摩擦係数)の取得
    //! @return 摩擦係数
    float GetFriction() const { return friction_; }

    //! @brief 重力加速度の設定
    //! @param gravity 重力加速度
    void SetGravityAccel(float gravity) { gravity_accel_ = gravity; }
    //! @brief 重力加速度の取得
    //! @return 重力加速度
    float GetGravityAccel() const { return gravity_accel_; }

    //! @brief 現在の速度の取得
    //! @return 速度
    const float3& GetVelocity() const { return velocity_; }

    //! @brief 現在の速度の設定(当たりで投げの勢いを打ち消すなどに使う)
    //! @param velocity 速度
    void SetVelocity(const float3& velocity) { velocity_ = velocity; }

    //! @brief 跳ね返りで進む向きが変わったぶん、物の向きも水平に回す(一瞬で変わらないよう短い時間をかける)
    //! @param before 跳ね返る前の速度
    //! @param after  跳ね返った後の速度
    void TurnWithBounce(const float3& before, const float3& after);

    //! @brief 攻撃判定が有効かを取得(投げてから何かに当たって消えるまで有効)
    //! @return 攻撃判定が有効か
    bool IsArmed() const { return armed_; }

    //! @brief 持ち上げ状態かを取得
    //! @return 誰かに所持されているならtrue
    bool IsHeld() const { return held_; }

    //! @brief 今の当たりで、この相手にもう当たったかを調べて覚える(体と受け用の判定で2回当たらないように)
    //! @param target 当たった相手
    //! @return 初めて当たったならtrue
    bool MarkHit(const ObjectPtr& target)
    {
        if(hit_target_.lock() == target)
            return false;
        hit_target_    = target;
        hit_character_ = true;
        return true;
    }

    //! @brief 投げてから、相手に1回でも当たったか
    bool HasHitCharacter() const { return hit_character_; }

    //! @brief その場で壊す(当たると爆発する物は爆発し、それ以外は砕ける)
    void Shatter();

    //! @brief 拾える状態かを取得(持たれている・投げられて飛んでいる・勢いよく動いている・砕ける直前の物は拾えない)
    bool CanPickUp() const;

    //! @brief 接地しているかを取得(直前の更新時点)
    //! @return 地面に触れていればtrue
    bool IsGrounded() const { return was_grounded_; }

    //! @brief 投げずに手放す(持ち主が吹き飛んだ・倒れたとき用。攻撃判定は付かずその場に落ちる)
    void Drop();

    //! @brief 直撃ダメージへの加算量の設定(必殺技用。拾い直すと0に戻る)
    //! @param damage 加算ダメージ
    void SetBonusDamage(float damage) { bonus_damage_ = damage; }
    //! @brief 直撃ダメージへの加算量の取得
    //! @return 加算ダメージ
    float GetBonusDamage() const { return bonus_damage_; }

    //! @brief ダメージに掛ける倍率の設定(ジャストで投げたとき用。直撃と爆風の両方に効き、投げ直すと1に戻る)
    //! @param rate 倍率
    void SetDamageRate(float rate) { damage_rate_ = rate; }
    //! @brief ダメージに掛ける倍率の取得
    float GetDamageRate() const { return damage_rate_; }

    //! @brief 投げた者の設定(爆風で投げ主を攻撃しないための識別用)
    //! @param thrower 投げた者
    void SetThrower(const std::weak_ptr<Object>& thrower) { thrower_ = thrower; }
    //! @brief 最後に投げた者の取得(未投げならlock()でnullptr)
    //! @return 最後に投げた者
    const std::weak_ptr<Object>& GetThrower() const { return thrower_; }

    //! @brief 最後に接地した地面の高さの推定値の取得
    //! @return 地面の高さ
    float GetGroundHeight() const { return ground_height_; }

private:
    float throw_speed_   = 50.0f;    //!< 投げたときの初速度
    float weight_        = 20.0f;    //!< 重さ(コリジョン質量)
    float bounce_        = 0.25f;    //!< バウンドの強さ(跳返り係数 0.0f～1.0f)
    float friction_      = 15.0f;    //!< 摩擦の強さ(摩擦係数 0.0f～)
    float gravity_accel_ = 98.0f;    //!< 重力加速度

    float spin_ = 180.0f;    //!< 飛行中のY軸回り回転速度の大きさ(度/秒 0でなし 向きは進行方向で決まる)

    float  spin_rate_   = 0.0f;                  //!< 現在の回転角速度(rad/s)
    float  spin_angle_  = 0.0f;                  //!< 投げからの累積回転角(rad)
    float3 spin_axis_   = {0.0f, 1.0f, 0.0f};    //!< 投げ時に捕捉した回転軸(ローカルY軸)
    float3 spin_base_x_ = {1.0f, 0.0f, 0.0f};    //!< 投げ時のX軸
    float3 spin_base_z_ = {0.0f, 0.0f, 1.0f};    //!< 投げ時のZ軸

    float turn_left_ = 0.0f;    //!< 跳ね返りで回す残りの角度(rad)
    float turn_time_ = 0.0f;    //!< 跳ね返りで回し終わるまでの残り(秒)

    float3 velocity_ = {0.0f, 0.0f, 0.0f};    //!< 現在の速度
    bool   held_     = false;                 //!< 持ち上げ状態か
    bool   grounded_ = false;                 //!< 今フレームの当たりで接地したか
    bool   was_grounded_ = false;             //!< 直前の更新時点で接地していたか
    float  bonus_damage_ = 0.0f;              //!< 直撃ダメージへの加算量
    float  damage_rate_  = 1.0f;              //!< ダメージに掛ける倍率

    bool armed_          = false;    //!< 攻撃判定が有効か(投げてから当たって消えるまで)
    bool disarm_pending_ = false;    //!< 今フレームの当たりで攻撃判定を消す予定か

    int  throw_count_   = 0;        //!< 投げられた回数
    bool break_pending_ = false;    //!< 次の更新で砕けるか

    std::weak_ptr<Object> thrower_;    //!< 最後に投げた者(爆風の投げ主除外用)
    bool                  hit_character_ = false;    //!< 投げてから、相手に当たったか
    std::weak_ptr<Object> hit_target_;    //!< 今の当たりで、もう当たった相手

    float  ground_height_  = 0.0f;                  //!< 接地時の地面の高さ推定値
    float3 contact_normal_ = {0.0f, 0.0f, 0.0f};    //!< デバッグ用:直近の当たり法線
    float  contact_pen_    = 0.0f;                  //!< デバッグ用:直近のめり込み量
    int    dbg_contacts_   = 0;                     //!< デバッグ用:フレーム中の当たり呼び出し回数

    std::function<void()> contact_func_;    //!< オーバーラップでない実ヒット時のコールバック(爆発トリガー用)

    //! @brief 持たれているかを切り替える。持っている間は当たり判定も切り、持ち主の体を押さないようにする
    //! @param held 持たれているならtrue
    void SetHeld(bool held);

    //! @brief 跳ね返りで変わる向きを、残りの時間に合わせて少し進める
    //! @param dt 経過時間(秒)
    void UpdateTurn(float dt);

    //! @brief 飛んでいる投げ物どうしがぶつかったときに、自分が壊れる
    //! @param other    ぶつかった相手
    //! @param position ぶつかった位置
    void Clash(const ComponentThrowable& other, const float3& position);

    //! @brief 投げられて飛んでいる間、通ったあとに光の筋を残す
    void UpdateTrail();

    //! @brief 形の真ん中の位置の取得(カプセルは原点が端にある)
    float3 GetCenter() const;

    //! @brief 形の太さの半径の取得
    float GetSize() const;

    int trail_ = -1;    //!< 光の筋のエフェクトの番号(-1なら出していない)

    //! @brief 設定した値をオーナーのコリジョンに適用します
    void ApplySettings();

    //--------------------------------------------------------------------
    //! @name Cereal処理
    //--------------------------------------------------------------------
    //@{

    //! @brief セーブ
    // @param arc アーカイバ
    // @param ver バージョン
    CEREAL_SAVELOAD(arc, ver)
    {
        arc(CEREAL_NVP(throw_speed_), CEREAL_NVP(weight_), CEREAL_NVP(bounce_), CEREAL_NVP(friction_));
        if(ver >= 1) {
            arc(CEREAL_NVP(gravity_accel_));
        }
        if(ver >= 2) {
            arc(CEREAL_NVP(spin_));
        }
        arc(cereal::make_nvp("Component", cereal::base_class<Component>(this)));
    }
    //@}
};

CEREAL_CLASS_VERSION(ComponentThrowable, 2);
