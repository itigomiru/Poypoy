//---------------------------------------------------------------------------
//!	@file	PoyPoy_NPC.cpp
//! @brief	PoyPoy_NPC
//---------------------------------------------------------------------------

#include "PoyPoy_NPC.h"
#include "Component/ComponentAIInput.h"

namespace PoyPoy {
//! @brief 初期化
//! @return 初期化終了
bool NPC::Init()
{
    Super::Init();

    SetName("NPC");

    // 人の代わりに操作する
    AddComponent<ComponentAIInput>();
    return true;
}

}    // namespace PoyPoy
