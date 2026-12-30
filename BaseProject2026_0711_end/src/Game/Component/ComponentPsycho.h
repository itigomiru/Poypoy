//---------------------------------------------------------------------------
//! @file   ComponentPsycho.h
//! @brief  必殺技(サイコ・グローブ)コンポーネント
//---------------------------------------------------------------------------
#pragma once
#include "ComponentThrowable.h"
#include <System/Graphics/NativeRibbon.h>
#include <System/Scene.h>
#include <System/Component/Component.h>
#include <deque>
#include <memory>
#include <vector>

USING_PTR(ComponentPsycho);
USING_PTR(ComponentPsychoShot);

namespace PoyPoy {
class Character;
}

//! @brief 必殺技の種類
enum class PsychoType : u32 {
    Thunder,    //!< 一直線に高速で飛ぶ(消費が少ない)
    Bomber,     //!< 着弾した場所で大きく爆発する
    Chaser,     //!< 相手を追いかけて飛ぶ
    Meteor,     //!< 空へ昇り、相手の真上から落ちて爆発する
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

    //! @brief 必殺技の種類の設定(エネルギーは満タンになる)
    //! @param type 種類
    //! @return 自分の共有ポインタ
    ComponentPsychoPtr SetType(PsychoType type);
    //! @brief 必殺技の種類の取得
    PsychoType GetType() const { return type_; }

    //! @brief エネルギー最大値の取得(選んだ必殺技の消費量と同じ。満タンでちょうど1回放てる)
    float GetMaxEnergy() const;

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
    //! @brief 種類ごとの短い説明の取得(日本語。UTF-8)
    //! @param type 種類
    static const char* GetTypeHelp(PsychoType type);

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

    //! @brief 押している間だけ力を溜めて、離すと飛ばす種類か(溜めるほど遠くへ飛ぶ)
    bool IsCharged() const { return type_ == PsychoType::Bomber; }

    //! @brief 狙った相手を追う種類か(狙っている間は、相手にカーソルを出す)
    bool IsHoming() const { return type_ == PsychoType::Chaser || type_ == PsychoType::Meteor; }

    //! @brief 狙う相手を選ぶ(向いている方向に近い相手。ダウン中や無敵中で狙えなければ、一番近い相手)
    //! @param pos     狙う人の位置
    //! @param dir     向いている水平方向(単位ベクトル)
    //! @param thrower 狙う人(自分は選ばない)
    //! @return 狙える相手がいなければ空
    static std::shared_ptr<PoyPoy::Character> FindTarget(const float3& pos, const float3& dir, const Object* thrower);

    //! @brief 今狙っている相手の、画面で右隣か左隣にいる狙える相手を選ぶ(端まで行ったら反対の端へ回る)
    //! @param current 今狙っている相手
    //! @param step    1なら右、-1なら左
    //! @param thrower 狙う人(選ばない)
    //! @return ほかに狙える相手がいなければcurrent
    static std::shared_ptr<PoyPoy::Character> FindNext(const std::shared_ptr<PoyPoy::Character>& current, int step, const Object* thrower);

    //! @brief 必殺技で狙える相手か(ダウン中や、起き上がった直後の無敵の間は、当たらないので狙わない)
    //! @param character 相手
    static bool CanAimAt(const PoyPoy::Character& character);

    //! @brief 狙える相手のうち、一番近い人を選ぶ
    //! @param pos     位置
    //! @param thrower 投げた人(選ばない)
    //! @return 狙える相手がいなければ空
    static std::shared_ptr<PoyPoy::Character> FindNearest(const float3& pos, const Object* thrower);

    //! @brief 必殺技1回ぶんのエネルギーを消費する
    //! @return 足りて消費できたならtrue(足りなければ何もしない)
    bool Consume();

    //! @brief 投げた直後の投げ物を必殺技にする
    //! @param throwable 対象の投げ物(投げ済みであること)
    //! @param target    追いかける相手(なければ、投げた向きから選ぶ)
    void Launch(const ComponentThrowablePtr& throwable, const std::shared_ptr<PoyPoy::Character>& target = nullptr);

private:
    PsychoType type_       = PsychoType::Thunder;    //!< 必殺技の種類
    float      energy_     = 0.0f;                   //!< エネルギー現在値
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
        arc(CEREAL_NVP(type_), CEREAL_NVP(recover_));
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

    //! @brief メテオとして飛んでいるか
    bool IsMeteor() const { return active_ && type_ == PsychoType::Meteor; }

    //! @brief ボンバーとして飛んでいるか
    bool IsBomber() const { return active_ && type_ == PsychoType::Bomber; }

    //! @brief 必殺技の動きを開始する
    //! @param type   種類
    //! @param target 追いかける相手(なければ、投げた向きから選ぶ)
    void Start(PsychoType type, const std::shared_ptr<PoyPoy::Character>& target);

    //! @brief 壁に跳ね返って、進む向きを変える
    //! @param normal 壁の法線(壁から離れる向きの単位ベクトル)
    void Reflect(const float3& normal);

    //! @brief 飛んでいる途中で投げ物が壊れたときの処理。次の更新は来ないので、着弾の爆発や演出をここで済ませる
    void OnOwnerBroken();

private:
    //! @brief 必殺技の動きを終える
    //! @param throwable 自分の投げ物
    void Stop(const ComponentThrowablePtr& throwable);

    //! @brief 追いかけている相手の取得(ダウンや無敵で狙えなくなっていたら、一番近い相手に変える)
    //! @param throwable 自分の投げ物
    std::shared_ptr<PoyPoy::Character> UpdateTarget(const ComponentThrowablePtr& throwable);

    //! @brief 追いかけている相手へ、水平方向の向きを曲げる
    //! @param throwable 自分の投げ物
    //! @param turn_rate 1秒あたりに曲がれる角度(度)
    //! @param dt        経過時間(秒)
    void TurnToTarget(const ComponentThrowablePtr& throwable, float turn_rate, float dt);

    //! @brief 種類ごとの色の光と軌跡を出す
    //! @param dt 経過時間(秒)
    void UpdateLook(float dt);

    //! @brief 通った道に残す帯を出す(どの種類も、色と太さを変えて使う)
    //! @param center 物の真ん中
    //! @param radius 光の大きさ(半径)
    //! @param dt     経過時間(秒)
    void DrawTrail(const float3& center, float radius, float dt);

    //! @brief 通った道から帯の形を作る
    //! @param center 帯の先(物の真ん中)
    RibbonLook MakeTrail(const float3& center) const;

    //! @brief サンダーの稲妻を出す
    //! @param center 物の真ん中
    //! @param radius 光の大きさ(半径)
    void DrawLightning(const float3& center, float radius) const;

    //! @brief チェイサーにまとわりつく闇を出す
    //! @param center 物の真ん中
    //! @param radius 光の大きさ(半径)
    void DrawDarkness(const float3& center, float radius) const;

    //! @brief 投げ物の当たり判定を付けるか消す
    //! @param enabled 付けるならtrue
    void SetHitEnabled(bool enabled);

    //! @brief 飛んでいない状態にして、軌跡を止める
    void EndFlight();

    //! @brief メテオの動き(昇る→相手の真上で追う→落ちる)
    //! @param throwable 自分の投げ物
    //! @param dt        経過時間(秒)
    //! @return 地面まで落ちたならtrue
    bool UpdateMeteor(const ComponentThrowablePtr& throwable, float dt);

    //! @brief 着弾地点で爆発する(ボンバーとメテオ用)
    //! @param throwable 自分の投げ物
    void Explode(const ComponentThrowablePtr& throwable);

    bool       active_     = false;                  //!< 必殺技として飛んでいるか
    PsychoType type_       = PsychoType::Thunder;    //!< 種類
    float      meteor_radius_ = 15.0f;               //!< メテオの爆風の半径(投げた物で決まる)
    float3     dir_        = {0.0f, 0.0f, -1.0f};    //!< 進む水平方向
    float      time_       = 0.0f;                   //!< 開始からの経過時間(秒)
    float      trail_left_ = 0.0f;                   //!< 次の軌跡エフェクトまでの残り(秒。自前のエフェクトが無効のときだけ使う)
    float3     drop_point_ = {0.0f, 0.0f, 0.0f};     //!< メテオが落ちる場所
    std::weak_ptr<PoyPoy::Character> target_;       //!< 追いかける相手(チェイサーとメテオ)
    int        trail_      = -1;                     //!< 軌跡の再生番号(-1は未再生)
    std::deque<float3> path_;                       //!< 通った場所(新しい順。帯を描く用)
    float      look_radius_ = 0.0f;                  //!< 光の大きさ(半径。帯の太さに使う)
    std::shared_ptr<std::vector<void*>> meteor_victims_;    //!< メテオの爆風に当たった相手の一覧(オーブと共有する)
    float      path_time_  = 0.0f;                   //!< 最後に場所を記録してからの時間(秒)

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
