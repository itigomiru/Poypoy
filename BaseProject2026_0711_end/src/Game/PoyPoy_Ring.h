//---------------------------------------------------------------------------
//!	@file	PoyPoy_Ring.h
//! @brief	PoyPoy_Ring
//---------------------------------------------------------------------------
#pragma once
#include <System/Scene.h>
#include <vector>

namespace PoyPoy {
USING_PTR(Ring);

//! @brief ステージの外周を囲む円形のエネルギーの壁。
//!        キャラクターは壁に沿って滑らせ、投げ物は跳ね返す。高さに関係なく外へは出さない。
//!        当たり判定(UpdateCharacters / UpdateThrowables)と見た目(DrawWall)は分けてある
class Ring : public Object
{
public:
    BP_OBJECT_DECL(Ring, "PoyPoy::Ring");

    static constexpr float RADIUS = 100.0f;    //!< ステージ中央(原点)から壁までの半径

    //! @brief 初期化
    //! @return 初期化終了
    bool Init() override;

    //! @brief 移動と衝突が全部終わったあとに、外へ出た物を壁の内側へ戻す
    void PostPhysics() override;

    //! @brief 描画
    void Draw() override;

    //! @brief 投げ物をまっすぐ投げたとき、壁で跳ね返って着く場所を求める(高さは from のまま)
    //! @param item 投げ物
    //! @param from 投げ始める位置
    //! @param to   壁が無い場合に着く位置
    static float3 PredictBounce(Object* item, const float3& from, const float3& to);

    //! @brief キャラクターをまっすぐ投げたとき、壁に沿って滑って着く場所を求める(高さは from のまま)
    //! @param from 投げ始める位置
    //! @param to   壁が無い場合に着く位置
    static float3 PredictSlide(const float3& from, const float3& to);

private:
    //! @brief キャラクターを壁の内側に留め、外へ出てしまっていたら脱落させる
    void UpdateCharacters();

    //! @brief 投げ物を壁で跳ね返す
    void UpdateThrowables();

    //! @brief 壁を描く
    void DrawWall();

    float               time_ = 0.0f;    //!< 壁の模様と粒を動かす時間(秒)
    std::vector<float3> near_points_;    //!< キャラクターが近づいている壁の位置(1人につき1か所)
};
}    // namespace PoyPoy
