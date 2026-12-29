//---------------------------------------------------------------------------
//!	@file	PoyPoy_Spawner.h
//! @brief	PoyPoy_Spawner
//---------------------------------------------------------------------------
#pragma once
#include <System/Scene.h>
#include <System/Component/ComponentModel.h>
#include "PoyPoy_Throwable.h"
#include <functional>
#include <random>
#include <vector>

namespace PoyPoy {
USING_PTR(Spawner);

//! @brief 投げ物の pool_size_ 個を常に場に保つ、空を飛び回る魔法陣のスポーン源。
//!        投げ物は魔法陣から点滅しながらゆっくり抜け出し、抜けきると落ちる。
//!        ゲーム開始時は pool_size_ 個をそれぞれの魔法陣からランダムな位置に出し、壊れて数を割ったら
//!        自分の魔法陣から次を1つずつ出す(バフ・デバフアイテムは箱からのみ出現するため生成しない)。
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

    //! @brief 終了(粉を消す)
    void Exit() override;

    //! @brief 移動範囲の半径(初期値75.0f。外周の壁より内側にする)
    void SetWanderRadius(float radius) { wander_radius_ = radius; }

    //! @brief 飛行の高さ(初期値34.0f)
    void SetWanderHeight(float height) { wander_height_ = height; }

    //! @brief 移動速度(初期値8.0f)
    void SetMoveSpeed(float speed) { move_speed_ = speed; }

    //! @brief 常に場に保つ投げ物の数(初期値15個)
    void SetPoolSize(size_t size) { pool_size_ = size; }

private:
    //! @brief 魔法陣から抜け出している途中の投げ物
    struct Emerging
    {
        std::weak_ptr<Throwable> item;
        float3                   pos    = {0.0f, 0.0f, 0.0f};    //!< 魔法陣の位置
        bool                     follow = false;                 //!< 自分の魔法陣から出すか(falseならその場に専用の魔法陣を出す)
        float                    time   = 0.0f;                  //!< 抜け出し始めてからの時間(秒。負の間は待っている)
        bool                     done   = false;                 //!< 抜けきったか
    };

    //! @brief 抜け出している途中の投げ物を進める
    //! @param dt 経過時間(秒)
    void UpdateEmerging(float dt);

    //! @brief 自分の魔法陣を描き、抜け出している間は粉を降らせる
    //! @param dt 経過時間(秒)
    void UpdateCircle(float dt);

    //! @brief ステージ中央から radius 以内の、飛行の高さのランダム地点を作る
    float3 RandomPoint(float radius) const;

    //! @brief 移動先のランダム地点を作る
    float3 RandomTarget();

    //! @brief spawn_types_ からランダムに1つ選んで生成し、魔法陣から抜け出させる。プールにも覚える
    //! @param pos    魔法陣の位置
    //! @param follow 自分の魔法陣から出すか
    //! @param delay  抜け出し始めるまでの待ち時間(秒)
    void SpawnOne(const float3& pos, bool follow, float delay);

    std::vector<std::function<ObjectPtr()>> spawn_types_;    //!< 生成する投げ物種類の作成関数

    float  wander_radius_   = 75.0f;    //!< 移動範囲の半径
    float  wander_height_   = 34.0f;    //!< 飛行の高さ
    float  move_speed_      = 8.0f;     //!< 移動速度
    size_t pool_size_       = 15;       //!< 常に場に保つ投げ物の数
    float  initial_radius_  = 78.0f;    //!< ゲーム開始時に投げ物を出す範囲の半径(外周の壁より内側にする)

    float3 target_ = {0.0f, 0.0f, 0.0f};    //!< 現在の移動先

    std::vector<Emerging> emerging_;                 //!< 抜け出している途中の投げ物
    float                 circle_radius_ = 0.0f;     //!< 自分の魔法陣の今の半径
    float                 circle_power_  = 0.0f;     //!< 自分の魔法陣の光り具合(0.0で待機中～1.0で抜け出している途中)
    float                 circle_angle_  = 0.0f;     //!< 自分の魔法陣の回転角(ラジアン)
    int                   dust_          = -1;       //!< 魔法陣から降る粉の再生番号(-1は未再生)

    std::vector<std::weak_ptr<Object>> pool_;    //!< 生成した投げ物(壊れて消えた分は除外して数を数える)
};
}    // namespace PoyPoy
