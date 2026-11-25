//---------------------------------------------------------------------------
//!	@file	PoyPoy_NPC.h
//! @brief	PoyPoy_NPC
//---------------------------------------------------------------------------
#pragma once
#include <System/Scene.h>
#include <Game/PoyPoy_Character.h>

namespace PoyPoy {
USING_PTR(NPC);
class NPC : public Character
{
public:
    BP_OBJECT_DECL(NPC, "PoyPoy::NPC");

    //! @brief 初期化
    //! @return 初期化終了
    bool Init() override;
};
}    // namespace PoyPoy
