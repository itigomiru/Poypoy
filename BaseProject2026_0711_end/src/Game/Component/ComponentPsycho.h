//---------------------------------------------------------------------------
//! @file   ComponentPsycho.h
//! @brief  必殺技(サイコ・グローブ)コンポーネント
//---------------------------------------------------------------------------
#pragma once
#include "ComponentThrowable.h"
#include <System/Scene.h>
#include <System/Component/Component.h>

USING_PTR(ComponentPsycho);
USING_PTR(ComponentPsychoShot);

//! @brief 必殺技の種類
enum class PsychoType : u32 {
    Thunder,    //!< 一直線に高速で飛ぶ(消費が少ない)
    Bomber,     //!< 着弾した場所で大きく爆発する
    Chaser,     //!< 相手を追いかけて飛ぶ
    Hopper,     //!< 跳ねながら相手を追いかける
    Max,
};

//! @brief 必殺技のエネルギー(PSY)を持ち、持っている投げ物を必殺技として放つコンポーネント。
//!        エネルギーは物を拾う・投げるたびに回復する。キャラクターに AddComponent して使う。
class ComponentPsycho : public Component
{
public:
    BP_COMPONENT_DECL(ComponentPsycho, u8"必殺技");

    void Init() override;
    void GUI() override;

    //! @brief 必殺技の種類の設定
    //! @param type 種類
    //! @return 自分の共有ポインタ
    ComponentPsychoPtr SetType(PsychoType type);
    //! @brief 必殺技の種類の取得
    PsychoType GetType() const { return type_; }

    //! @brief エネルギー最大値の設定(現在値も最大まで満たす)
    //! @param max_energy 最大値
    //! @return 自分の共有ポインタ
    ComponentPsychoPtr SetMaxEnergy(float max_energy);
    //! @brief エネルギー最大値の取得
    float GetMaxEnergy() const { return max_energy_; }

    //! @brief 1回の行動(拾う・投げる)で回復する量の設定
    //! @param recover 回復量
    //! @return 自分の共有ポインタ
    ComponentPsychoPtr SetRecover(float recover);

    //! @brief エネルギー現在値の取得
    float GetEnergy() const { return energy_; }

    //! @brief 必殺技を1回放つのに必要なエネルギーの取得
    float GetCost() const { return GetCost(type_); }

    //! @brief 種類ごとの消費エネルギーの取得
    //! @param type 種類
    static float GetCost(PsychoType type);
    //! @brief 種類ごとの表示名の取得(HUDフォントに合わせてASCIIのみ)
    //! @param type 種類
    static const char* GetTypeName(PsychoType type);

    //! @brief 種類ごとの色の取得(弾の光と、構えている間の魔法陣に使う)
    //! @param type 種類
    static const float3& GetTypeColor(PsychoType type);

    //! @brief エネルギーを回復する(最大値まで)
    //! @param amount 回復量
    void Recover(float amount);

    //! @brief 行動1回ぶんのエネルギーを回復する
    void RecoverByAction() { Recover(recover_); }

    //! @brief 必殺技を放てるだけのエネルギーがあるか
    bool CanUse() const { return energy_ >= GetCost(); }

    //! @brief 放つと、下へ落ちずにまっすぐ飛んでいく種類か(falseなら通常の投げと同じ放物線)
    bool IsStraight() const { return type_ != PsychoType::Bomber; }

    //! @brief 必殺技1回ぶんのエネルギーを消費する
    //! @return 足りて消費できたならtrue(足りなければ何もしない)
    bool Consume();

    //! @brief 投げた直後の投げ物を必殺技にする
    //! @param throwable 対象の投げ物(投げ済みであること)
    void Launch(const ComponentThrowablePtr& throwable);

private:
    PsychoType type_       = PsychoType::Thunder;    //!< 必殺技の種類
    float      max_energy_ = 100.0f;                 //!< エネルギー最大値
    float      energy_     = 100.0f;                 //!< エネルギー現在値
    float      recover_    = 8.0f;                   //!< 1回の行動で回復する量

    //--------------------------------------------------------------------
    //! @name Cereal処理
    //--------------------------------------------------------------------
    //@{
    //! @brief セーブ
    // @param arc アーカイバ
    // @param ver バージョン
    CEREAL_SAVELOAD(arc, ver)
    {
        arc(CEREAL_NVP(type_), CEREAL_NVP(max_energy_), CEREAL_NVP(recover_));
        arc(cereal::make_nvp("Component", cereal::base_class<Component>(this)));
    }
    //@}
};

//! @brief 必殺技として飛んでいる投げ物の動きを制御するコンポーネント。
//!        投げ物側に付き、効果が終わると何もしなくなる(同じ投げ物がまた必殺技になったら使い回す)。
class ComponentPsychoShot : public Component
{
public:
    BP_COMPONENT_DECL(ComponentPsychoShot, u8"必殺技の弾");

    void Update() override;
    void Exit() override;

    //! @brief 必殺技として飛んでいるか
    bool IsActive() const { return active_; }

    //! @brief 必殺技の動きを開始する
    //! @param type 種類
    void Start(PsychoType type);

    //! @brief 壁に跳ね返って、進む向きを変える
    //! @param normal 壁の法線(壁から離れる向きの単位ベクトル)
    void Reflect(const float3& normal);

private:
    //! @brief 必殺技の動きを終える
    //! @param throwable 自分の投げ物
    void Stop(const ComponentThrowablePtr& throwable);

    //! @brief 追いかける相手を選び直して水平方向の向きを曲げる
    //! @param throwable 自分の投げ物
    //! @param turn_rate 1秒あたりに曲がれる角度(度)
    //! @param dt        経過時間(秒)
    void TurnToTarget(const ComponentThrowablePtr& throwable, float turn_rate, float dt);

    //! @brief 種類ごとの色の光と軌跡を出す
    //! @param dt 経過時間(秒)
    void UpdateLook(float dt);

    //! @brief 飛んでいない状態にして、軌跡を止める
    void EndFlight();

    //! @brief 着弾地点で爆発する(ボンバー用)
    //! @param throwable 自分の投げ物
    void Explode(const ComponentThrowablePtr& throwable);

    bool       active_     = false;                  //!< 必殺技として飛んでいるか
    PsychoType type_       = PsychoType::Thunder;    //!< 種類
    float3     dir_        = {0.0f, 0.0f, -1.0f};    //!< 進む水平方向
    float      time_       = 0.0f;                   //!< 開始からの経過時間(秒)
    float      trail_left_ = 0.0f;                   //!< 次の軌跡エフェクトまでの残り(秒。自前のエフェクトが無効のときだけ使う)
    int        trail_      = -1;                     //!< 軌跡の再生番号(-1は未再生)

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
