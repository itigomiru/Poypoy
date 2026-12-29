//---------------------------------------------------------------------------
//!	@file	PoyPoy_Sky.h
//! @brief	星空と地球
//---------------------------------------------------------------------------
#pragma once
#include <System/Scene.h>

namespace PoyPoy {
USING_PTR(Sky);

//! @brief 月から見た星空と地球(ほかの物が何も描かれていない所に描く)
class Sky : public Object
{
public:
    BP_OBJECT_DECL(Sky, "PoyPoy::Sky");

    //! @brief 地球が見える方向の設定
    //! @param direction 方向(長さは問わない)
    SkyPtr SetEarthDirection(const float3& direction);

    //! @brief 描画
    void Draw() override;

private:
    float3 earth_ = {0.0f, 0.0f, 1.0f};    //!< 地球が見える方向
    float  time_  = 0.0f;                  //!< 星の瞬きと地球の回転に使う時間(秒)
};
}    // namespace PoyPoy
