//---------------------------------------------------------------------------
//!	@file	PoyPoy_Throwable.h
//! @brief	PoyPoy_Throwable
//---------------------------------------------------------------------------
#pragma once
#include <System/Object.h>
#include <string>

namespace PoyPoy {
USING_PTR(Throwable);

//! @brief 投げ物各種の共通ベースクラス。見た目・形・物理設定をキャラ(Character)と同じ形で持つ。
//!        種類を増やすときは PoyPoy::ThrowableObject を継承し、Init() で Super::Init() を呼ぶ前に
//!        各 Set～ を呼んで設定する(コンポーネント側は Init 時にこの値を受け取る)。
class Throwable : public Object
{
public:
    BP_OBJECT_DECL(Throwable, "PoyPoy::Throwable");

    //! @brief 初期化
    //! @return 初期化終了
    bool Init() override;

    //! @brief 地面に置いたときに場所を取る範囲(線分 start～end から radius 以内)
    struct Footprint
    {
        float3 start  = {0.0f, 0.0f, 0.0f};
        float3 end    = {0.0f, 0.0f, 0.0f};
        float  radius = 0.0f;
    };
    //! @brief 場所を取る範囲の取得(ワールド座標)
    Footprint GetFootprint() const;

    //! @brief モデルパス取得
    inline const std::string& GetModelPath() const { return model_path_; }

    //! @brief モデルパス設定(Init前に呼ぶこと)
    ThrowablePtr SetModelPath(const std::string& path)
    {
        model_path_ = path;
        return std::static_pointer_cast<Throwable>(SharedThis());
    }

    //! @brief モデル拡縮取得
    inline float GetModelScale() const { return model_scale_; }

    //! @brief モデル拡縮設定(Init前に呼ぶこと)
    ThrowablePtr SetModelScale(float scale)
    {
        model_scale_ = scale;
        return std::static_pointer_cast<Throwable>(SharedThis());
    }

    //! @brief カプセルコリジョンの半径取得
    inline float GetRadius() const { return radius_; }

    //! @brief カプセルコリジョンの半径設定(Init前に呼ぶこと)
    ThrowablePtr SetRadius(float radius)
    {
        radius_ = radius;
        return std::static_pointer_cast<Throwable>(SharedThis());
    }

    //! @brief カプセルコリジョンの高さ取得
    inline float GetHeight() const { return height_; }

    //! @brief カプセルコリジョンの高さ設定(Init前に呼ぶこと)
    ThrowablePtr SetHeight(float height)
    {
        height_ = height;
        return std::static_pointer_cast<Throwable>(SharedThis());
    }

    //! @brief 投げたときの初速度取得
    inline float GetThrowSpeed() const { return throw_speed_; }

    //! @brief 投げたときの初速度設定(Init前に呼ぶこと)
    ThrowablePtr SetThrowSpeed(float speed)
    {
        throw_speed_ = speed;
        return std::static_pointer_cast<Throwable>(SharedThis());
    }

    //! @brief 重さ取得
    inline float GetWeight() const { return weight_; }

    //! @brief 重さ設定(Init前に呼ぶこと)
    ThrowablePtr SetWeight(float weight)
    {
        weight_ = weight;
        return std::static_pointer_cast<Throwable>(SharedThis());
    }

    //! @brief バウンドの強さ(跳返り係数)取得
    inline float GetBounce() const { return bounce_; }

    //! @brief バウンドの強さ設定(Init前に呼ぶこと)
    ThrowablePtr SetBounce(float bounce)
    {
        bounce_ = bounce;
        return std::static_pointer_cast<Throwable>(SharedThis());
    }

    //! @brief 摩擦の強さ(摩擦係数)取得
    inline float GetFriction() const { return friction_; }

    //! @brief 摩擦の強さ設定(Init前に呼ぶこと)
    ThrowablePtr SetFriction(float friction)
    {
        friction_ = friction;
        return std::static_pointer_cast<Throwable>(SharedThis());
    }

    //! @brief 重力加速度取得
    inline float GetGravityAccel() const { return gravity_accel_; }

    //! @brief 重力加速度設定(Init前に呼ぶこと)
    ThrowablePtr SetGravityAccel(float gravity)
    {
        gravity_accel_ = gravity;
        return std::static_pointer_cast<Throwable>(SharedThis());
    }

    //! @brief 飛行中の回転速度の大きさ(度/秒)取得
    inline float GetSpin() const { return spin_; }

    //! @brief 飛行中の回転速度の大きさ設定(Init前に呼ぶこと 0で回転なし)
    ThrowablePtr SetSpin(float spin)
    {
        spin_ = spin;
        return std::static_pointer_cast<Throwable>(SharedThis());
    }

    //! @brief 必殺技のメテオで落としたときの、爆風の半径の取得
    inline float GetMeteorRadius() const { return meteor_radius_; }

    //! @brief 必殺技のメテオで落としたときの、爆風の半径の設定
    void SetMeteorRadius(float radius) { meteor_radius_ = radius; }

    //! @brief 投げて壊れるまでの回数取得(0で壊れない)
    inline int GetMaxThrows() const { return max_throws_; }

    //! @brief 投げて壊れるまでの回数設定(最後の1投が何かに当たると砕ける。0で壊れない)
    ThrowablePtr SetMaxThrows(int count)
    {
        max_throws_ = count;
        return std::static_pointer_cast<Throwable>(SharedThis());
    }

    //! @brief 破壊処理(破片を散らして消える。派生クラスでオーバーライドして中身を出すなどできる)
    virtual void Break();

    //! @brief 必殺技として飛んでいる途中で壊れたなら、着弾したことにする(Break を上書きしたクラスからも呼ぶ)
    void FinishPsychoShot();

    //! @brief 壊れたか
    bool IsBroken() const { return broken_; }

    //! @brief 拾えることが分かるように目立たせる(次に描くときだけ有効。続ける間は毎フレーム呼ぶ)
    //! @param color 色(RGB 0.0～1.0)
    virtual void Highlight(const float3& color);

    //! @brief 魔法陣から抜け出してくる途中の見た目にする(続ける間は毎フレーム呼ぶ)
    //! @param height 魔法陣の高さ(これより上はまだ出ていないので描かない)
    //! @param visible 点滅で見えているか
    virtual void SetEmerging(float height, bool visible);

    //! @brief 魔法陣から抜け出し終わって、いつもの見た目に戻す
    virtual void FinishEmerging();

    //! @brief 手で持てる種類か(触れるだけで効くアイテムは持てない)
    virtual bool IsLiftable() const { return true; }

    //! @brief 着弾で爆発し、直撃ダメージを適用しないか(爆弾など。ノックバックは通常通り)
    virtual bool ExplodesOnHit() const { return false; }

    //! @brief ノックバック倍率(遠くへ吹き飛ばしたい投げ物は派生クラスで上げる。爆弾は2倍)
    virtual float GetKnockbackScale() const { return 1.0f; }

    //! @brief 投げ命中時のダメージ取得(0でダメージなし)
    inline float GetDamage() const { return damage_; }

    //! @brief 投げ命中時のダメージ設定(Init前に呼ぶこと)
    ThrowablePtr SetDamage(float damage)
    {
        damage_ = damage;
        return std::static_pointer_cast<Throwable>(SharedThis());
    }

    //! @brief 重さによる溜めていられる時間の上限取得(秒 -1で無制限)
    inline float GetLiftTime() const { return lift_time_; }

    //! @brief 重さによる溜めていられる時間の上限設定(Init前に呼ぶこと。上限が来ると ComponentPickUp が自動で投げる。上限はプレイヤーのパワーで伸びる)
    ThrowablePtr SetLiftTime(float time)
    {
        lift_time_ = time;
        return std::static_pointer_cast<Throwable>(SharedThis());
    }

protected:
    //! @brief Params.ini の値の読み込み(書かれていない項目は今の値のまま。Init前に呼ぶこと)
    //! @param section セクション名
    void LoadParams(const char* section);

    std::string model_path_    = "data/Game/Models/Object/Crystal.mv1";    //!< 使うモデルのパス
    float       model_scale_   = 0.2f;                                     //!< モデル拡縮
    float       radius_        = 5.0f;                                     //!< カプセルコリジョンの半径
    float       footprint_rate_ = 1.0f;                                    //!< 場所を取る範囲の、当たり判定の半径に対する倍率(見た目が判定からはみ出す物は大きくする)
    float       height_        = 38.0f;                                    //!< カプセルコリジョンの高さ
    float       throw_speed_   = 50.0f;                                    //!< 投げたときの初速度
    float       weight_        = 20.0f;                                    //!< 重さ(コリジョン質量)
    float       bounce_        = 0.25f;                                    //!< バウンドの強さ(跳返り係数 0.0f～1.0f)
    float       friction_      = 15.0f;                                    //!< 摩擦の強さ(摩擦係数 0.0f～)
    float       gravity_accel_ = 98.0f;                                    //!< 重力加速度
    float       spin_          = 180.0f;                                   //!< 飛行中のY軸回り回転速度の大きさ(度/秒 0でなし)
    float       damage_        = 0.0f;                                     //!< 投げ命中時のダメージ(0でなし)
    float       lift_time_     = -1.0f;                                    //!< 重さによる溜めていられる時間の上限(秒 -1で無制限)
    float       meteor_radius_ = 15.0f;                                    //!< 必殺技のメテオで落としたときの、爆風の半径
    int         max_throws_    = 0;                                        //!< 投げて壊れるまでの回数(0で壊れない)
    bool        broken_        = false;                                    //!< 破壊済みか(多重呼び出しガード)
};
}    // namespace PoyPoy
