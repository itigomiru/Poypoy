//---------------------------------------------------------------------------
//!	@file	PoyPoy_NPC.cpp
//! @brief	PoyPoy_NPC
//---------------------------------------------------------------------------

#include "PoyPoy_NPC.h"
#include "Component/ComponentKnockback.h"
#include "Component/ComponentNpcWander.h"
#include <System/Component/ComponentModel.h>

namespace PoyPoy {
//! @brief 初期化
//! @return 初期化終了
bool NPC::Init()
{
    Super::Init();

    static int index = 0;
    SetName("NPC" + std::to_string(index++));

    // ダミーと同じ見た目・衝突。ただし移動速度を持ち自動歩行する
    SetMaxHP(80.0f);
    SetPower(0.0f);
    SetMoveSpeed(0.4f);

    AddComponent<ComponentModel>("data/Game/Models/Player/Player1.mv1")
        ->SetAnimation({
            {"idle", "data/Game/Models/Player/Anims/Idle.mv1", 1, 1.0f},    // Idle
            {"walk", "data/Game/Models/Player/Anims/Walk.mv1", 1, 1.0f},    // Walk
    })
        ->SetScaleAxisXYZ({0.1f, 0.1f, 0.1f});

    auto col = AddComponent<ComponentCollisionCapsule>()    //
                   ->SetRadius(5.0f)
                   ->SetHeight(21.0f)
                   ->SetTranslate(float3(0, 0, 0));

    col->UseGravity();
    // プレイヤーと同じグループ(投げ物に当たらずすれ抜ける)
    col->SetCollisionGroup(ComponentCollision::CollisionGroup::PLAYER);

    AddComponent<ComponentKnockback>();

    // 勝手に歩き回る
    AddComponent<ComponentNpcWander>();

    // 立ちアニメーションから開始する
    if(auto mdl = GetComponent<ComponentModel>()) {
        mdl->PlayAnimationNoSame("idle", true);
    }

    return true;
}

}    // namespace PoyPoy
