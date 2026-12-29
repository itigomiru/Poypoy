//---------------------------------------------------------------------------
//!	@file	PoyPoy_Sky.cpp
//! @brief	星空と地球
//---------------------------------------------------------------------------
#include "PoyPoy_Sky.h"
#include <System/Graphics/NativeEffects.h>

namespace PoyPoy {
namespace {
constexpr float EARTH_RADIUS = 0.10f;    //!< 地球の見かけの半径(ラジアン。本物より大きくして見栄えをよくする)
}    // namespace

SkyPtr Sky::SetEarthDirection(const float3& direction)
{
    earth_ = direction;
    return std::static_pointer_cast<Sky>(SharedThis());
}

void Sky::Draw()
{
    Super::Draw();

    if(!Scene::IsPause())
        time_ += GetDeltaTime();

    SkyLook look;
    look.earthDir    = DirectX::XMFLOAT3(earth_.x, earth_.y, earth_.z);
    look.earthRadius = EARTH_RADIUS;
    look.time        = time_;
    NativeEffects::DrawSky(look);
}
}    // namespace PoyPoy
