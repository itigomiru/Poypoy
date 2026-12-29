//---------------------------------------------------------------------------
//!	@file	PoyPoy_Shards.h
//! @brief	PoyPoy_Shards
//---------------------------------------------------------------------------
#pragma once
#include <Game/PoyPoy_Throwable.h>
#include <System/Scene.h>
#include <vector>

namespace PoyPoy {
USING_PTR(Shards);

//! @brief 投げ物が砕けたときに飛び散る破片。壊れた物と同じモデルを小さくして散らし、すぐに消える。
//!        見た目だけで、当たり判定は持たない
class Shards : public Object
{
public:
    BP_OBJECT_DECL(Shards, "PoyPoy::Shards");

    //! @brief 投げ物の今の場所から破片を散らす
    //! @param item 壊れた投げ物
    static void Spawn(const Throwable& item);

    //! @brief 更新(破片を飛ばし、時間が来たら消える)
    void Update() override;

private:
    //! @brief 破片1つ
    struct Piece
    {
        std::weak_ptr<ComponentModel> model;                               //!< 見た目
        float3                        pos      = {0.0f, 0.0f, 0.0f};       //!< 位置
        float3                        velocity = {0.0f, 0.0f, 0.0f};       //!< 速度
        float3                        axis     = {0.0f, 1.0f, 0.0f};       //!< 回転軸
        float                         angle    = 0.0f;                     //!< 回転角(ラジアン)
        float                         scale    = 1.0f;                     //!< 大きさ
    };

    //! @brief 破片の位置・回転・大きさを見た目へ反映する
    void ApplyPose();

    std::vector<Piece> pieces_;
    float              time_ = 0.0f;    //!< 砕けてからの時間(秒)
};
}    // namespace PoyPoy
