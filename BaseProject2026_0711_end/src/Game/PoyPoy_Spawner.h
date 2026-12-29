//---------------------------------------------------------------------------
//!	@file	PoyPoy_Spawner.h
//! @brief	PoyPoy_Spawner
//---------------------------------------------------------------------------
#pragma once
#include <System/Scene.h>
#include <System/Component/ComponentModel.h>
#include "PoyPoy_Ring.h"
#include "PoyPoy_Throwable.h"
#include <functional>
#include <random>
#include <vector>

namespace PoyPoy {
USING_PTR(Spawner);

//! @brief 投げ物の 決めた数(Params.ini の PoolSize)を常に場に保つ、空を飛び回る魔法陣のスポーン源。
//!        投げ物は魔法陣から点滅しながらゆっくり抜け出し、抜けきると落ちる。
//!        ゲーム開始時は 決めた数(Params.ini の PoolSize)をそれぞれの魔法陣からランダムな位置に出し、壊れて数を割ったら
//!        自分の魔法陣から間を空けて次を1つずつ出す。出している間は止まる(バフ・デバフアイテムは箱からのみ出現するため生成しない)。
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

    //! @brief 移動範囲の半径(初期値は外周の壁の半径の75%。壁より内側にする)
    void SetWanderRadius(float radius) { wander_radius_ = radius; }

    //! @brief 飛行の高さ(初期値34.0f)
    void SetWanderHeight(float height) { wander_height_ = height; }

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
    float3 RandomPoint(float radius, float inner = 0.0f) const;

    //! @brief ほかの魔法陣と重ならない、投げ物を出す地点を選ぶ(空きが無ければ一番離れた地点)
    //! @param radius 出す投げ物の魔法陣の半径
    float3 FindFreePoint(float radius) const;

    //! @brief 移動先のランダム地点を作る
    float3 RandomTarget();

    //! @brief spawn_types_ からランダムに1つ選んで生成し、魔法陣から抜け出させる。プールにも覚える
    //! @param follow 自分の魔法陣から出すか(falseなら空いている場所に専用の魔法陣を出す)
    //! @param delay  抜け出し始めるまでの待ち時間(秒)
    void SpawnOne(bool follow, float delay);

    //! @brief 生成する投げ物1種類ぶんの設定
    struct SpawnType
    {
        const char*                name;      //!< 名前(Params.ini の [SpawnRate] の項目名)
        std::function<ObjectPtr()> create;    //!< 作成関数
    };
    std::vector<SpawnType> spawn_types_;    //!< 生成する投げ物の種類

    float  wander_radius_   = Ring::RADIUS * 0.75f;    //!< 移動範囲の半径
    float  wander_height_   = 34.0f;    //!< 飛行の高さ
    float  initial_radius_  = Ring::RADIUS * 0.78f;    //!< ゲーム開始時に投げ物を出す範囲の半径(外周の壁より内側にする)

    float3 target_   = {0.0f, 0.0f, 0.0f};    //!< 現在の移動先
    float  cooldown_ = 0.0f;                  //!< 次を出せるようになるまでの残り時間(秒)

    std::vector<Emerging> emerging_;                 //!< 抜け出している途中の投げ物
    float                 circle_radius_ = 0.0f;     //!< 自分の魔法陣の今の半径
    float                 circle_power_  = 0.0f;     //!< 自分の魔法陣の光り具合(0.0で待機中～1.0で抜け出している途中)
    float                 circle_angle_  = 0.0f;     //!< 自分の魔法陣の回転角(ラジアン)
    int                   dust_          = -1;       //!< 魔法陣から降る粉の再生番号(-1は未再生)

    std::vector<std::weak_ptr<Object>> pool_;    //!< 生成した投げ物(壊れて消えた分は除外して数を数える)
};
}    // namespace PoyPoy
