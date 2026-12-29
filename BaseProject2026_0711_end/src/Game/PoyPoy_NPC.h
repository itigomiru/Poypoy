//---------------------------------------------------------------------------
//!	@file	PoyPoy_NPC.h
//! @brief	PoyPoy_NPC
//---------------------------------------------------------------------------
#pragma once
#include <Game/PoyPoy_Player.h>

namespace PoyPoy {
USING_PTR(NPC);
//! @brief コンピューターが操作するプレイヤー。能力も必殺技も人が操作するときと同じで、ボタンを押すのだけ ComponentAIInput が行う
class NPC : public Player
{
public:
    BP_OBJECT_DECL(NPC, "PoyPoy::NPC");

    //! @brief 初期化
    //! @return 初期化終了
    bool Init() override;
};
}    // namespace PoyPoy
