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

    static constexpr float RADIUS = 200.0f;    //!< 試合開始時の、ステージ中央(原点)から壁までの半径

    //! @brief 今の壁の半径の取得(試合の終盤に狭まる)
    static float GetRadius() { return radius_; }

    //! @brief 今の壁の半径の、試合開始時に対する割合の取得
    static float GetRadiusRate() { return radius_ / RADIUS; }

    //! @brief 初期化
    //! @return 初期化終了
    bool Init() override;

    //! @brief 移動と衝突が全部終わったあとに、外へ出た物を壁の内側へ戻す
    void PostPhysics() override;

    //! @brief 描画
    void Draw() override;

    //! @brief 狭まり始めたことを知らせる文字を描く
    void LateDraw() override;

    //! @brief 投げ物をまっすぐ投げたとき、壁で跳ね返って着く場所を求める(高さは from のまま)
    //! @param item 投げ物
    //! @param from 投げ始める位置
    //! @param to   壁が無い場合に着く位置
    //! @param keep_speed 跳ね返っても速さが落ちないか(まっすぐ飛ぶ必殺技)
    static float3 PredictBounce(Object* item, const float3& from, const float3& to, bool keep_speed = false);

    //! @brief キャラクターをまっすぐ投げたとき、壁に沿って滑って着く場所を求める(高さは from のまま)
    //! @param from 投げ始める位置
    //! @param to   壁が無い場合に着く位置
    static float3 PredictSlide(const float3& from, const float3& to);

private:
    //! @brief 試合の残り時間に合わせて壁を狭める
    void UpdateRadius();

    //! @brief キャラクターを壁の内側に留め、外へ出てしまっていたら脱落させる
    void UpdateCharacters();

    //! @brief 投げ物を壁で跳ね返す
    void UpdateThrowables();

    //! @brief 地面にある投げ物どうしが重ならないよう、横へ離す
    //! @param dt 経過時間(秒)
    void SeparateThrowables(float dt);

    //! @brief 壁を描く
    void DrawWall();

    static inline float radius_ = RADIUS;    //!< 今の壁の半径(落下地点の予測などからも使うので、1つだけ持つ)

    float               shrink_time_ = 0.0f;    //!< 狭まり始めてからの時間(秒。0なら、まだ狭まっていない)
    float               time_ = 0.0f;    //!< 壁の模様と粒を動かす時間(秒)
    std::vector<float3> near_points_;    //!< 壁に近づいているキャラクターの体の中心(壁を反応させる球の中心)
};
}    // namespace PoyPoy
