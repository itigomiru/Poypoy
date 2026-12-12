//---------------------------------------------------------------------------
//!	@file	PoyPoy_Spawner.h
//! @brief	PoyPoy_Spawner
//---------------------------------------------------------------------------
#pragma once
#include <System/Scene.h>
#include <System/Component/ComponentModel.h>
#include <functional>
#include <random>
#include <vector>

namespace PoyPoy {
USING_PTR(Spawner);

//! @brief 投げ物の pool_size_ 個を常に場に保つ、座標を持って飛び回るスポーン源。
//!        ゲーム開始時に pool_size_ 個をランダムな位置に用意し、壊れて数を割ったら
//!        自分の周囲に次を1つ生成する(バフ・デバフアイテムは箱からのみ出現するため生成しない)。
//!        自身の周囲のランダムな地点へ移動し続けているので、動いているのが見える。
class Spawner : public Object
{
public:
    BP_OBJECT_DECL(Spawner, "PoyPoy::Spawner");

    //! @brief 初期化
    //! @return 初期化終了
    bool Init() override;

    //! @brief 更新(移動と割ったぶんスポーン)
    void Update() override;

    //! @brief 移動範囲の半径(初期値75.0f)
    void SetWanderRadius(float radius) { wander_radius_ = radius; }

    //! @brief 飛行の高さ(初期値25.0f)
    void SetWanderHeight(float height) { wander_height_ = height; }

    //! @brief 移動速度(初期値8.0f)
    void SetMoveSpeed(float speed) { move_speed_ = speed; }

    //! @brief 常に場に保つ投げ物の数(初期値15個)
    void SetPoolSize(size_t size) { pool_size_ = size; }

    //! @brief スポーン位置のずれの大きさ(初期値15.0f)
    void SetSpawnOffset(float offset) { spawn_offset_ = offset; }

private:
    //! @brief 移動先のランダム地点を作る
    float3 RandomTarget();

    //! @brief spawn_types_ からランダムに1つ選んで pos に生成し、プールに覚える
    void SpawnOne(const float3& pos);

    std::vector<std::function<ObjectPtr()>> spawn_types_;    //!< 生成する投げ物種類の作成関数

    float  wander_radius_   = 75.0f;    //!< 移動範囲の半径
    float  wander_height_   = 25.0f;    //!< 飛行の高さ
    float  move_speed_      = 8.0f;     //!< 移動速度
    float  spawn_offset_    = 15.0f;    //!< スポーン位置のずれの大きさ
    size_t pool_size_       = 15;       //!< 常に場に保つ投げ物の数
    float  initial_radius_  = 90.0f;    //!< ゲーム開始時のランダム配置範囲

    float3 target_ = {0.0f, 0.0f, 0.0f};    //!< 現在の移動先

    std::vector<std::weak_ptr<Object>> pool_;    //!< 生成した投げ物(壊れて消えた分は除外して数を数える)
};
}    // namespace PoyPoy
