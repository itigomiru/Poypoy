//---------------------------------------------------------------------------
//!	@file	PoyPoy_MeteorOrb.h
//! @brief	必殺技のメテオと一緒に落ちてくる小さなオーブ
//---------------------------------------------------------------------------
#pragma once
#include <System/Scene.h>
#include <memory>
#include <vector>

namespace PoyPoy {
USING_PTR(MeteorOrb);

//! @brief メテオの周りに降る小さな青いオーブ。空から斜めに落ち、地面で小さく爆発して消える
class MeteorOrb : public Object
{
public:
    BP_OBJECT_DECL(MeteorOrb, "PoyPoy::MeteorOrb");

    //! 当たり済みの相手の一覧(爆風どうしで共有する)
    using Victims = std::shared_ptr<std::vector<void*>>;

    //! @brief メテオの落ちる場所の周りに、オーブを降らせる
    //! @param center  メテオが落ちる場所
    //! @param radius  メテオの爆風の半径
    //! @param speed   落ちる速さ
    //! @param thrower 投げ主(当たらない)
    //! @param victims メテオの爆風に当たった相手の一覧(二重に当たらないように共有する)
    static void SpawnShower(const float3& center, float radius, float speed, const std::weak_ptr<Object>& thrower, const Victims& victims);

    //! @brief 更新(落として、地面に着いたら爆発する)
    void Update() override;

private:
    float3                point_ = {0.0f, 0.0f, 0.0f};    //!< 落ちる場所
    float3                way_   = {0.0f, -1.0f, 0.0f};   //!< 落ちる向き(単位ベクトル)
    float                 left_  = 0.0f;                  //!< 地面までの残りの距離(まだ見えない間は、空の上のぶんも含む)
    float                 speed_ = 0.0f;                  //!< 落ちる速さ
    float                 time_  = 0.0f;                  //!< 出してからの時間(秒)
    std::weak_ptr<Object> thrower_;                       //!< 投げ主
    Victims               victims_;                       //!< 当たり済みの相手の一覧
};
}    // namespace PoyPoy
