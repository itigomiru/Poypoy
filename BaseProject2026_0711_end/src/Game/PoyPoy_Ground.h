//---------------------------------------------------------------------------
//!	@file	PoyPoy_Ground.h
//! @brief	PoyPoy_Ground
//---------------------------------------------------------------------------
#pragma once
#include <System/Scene.h>

namespace PoyPoy {
USING_PTR(Ground);
class Ground : public Object
{
public:
    BP_OBJECT_DECL(Ground, "PoyPoy::Ground");

    static constexpr const char* MODEL_PATH  = "data/Game/Models/Terrain/moon.mv1";    //!< モデルのパス
    static constexpr float       MODEL_SCALE = 0.01f;                                 //!< モデルの大きさ

    //! @brief 初期化
    //! @return 初期化終了
    bool Init() override;
};
}    // namespace PoyPoy
