//---------------------------------------------------------------------------
//!	@file	PoyPoy_Ground.cpp
//! @brief	PoyPoy_Ground
//---------------------------------------------------------------------------

#include "PoyPoy_Ground.h"
#include "InGame.h"

namespace PoyPoy {
//! @brief 初期化
//! @return 初期化終了
bool Ground::Init()
{
    Super::Init();

    SetName("Ground");

    //auto ground = Scene::Object::Create<Object>("Ground");
    // 外周の壁の近くまでカメラが寄ったり引いたりしても、地面の端が画面に入らない大きさにする
    AddComponent<ComponentModel>(MODEL_PATH)->SetScaleAxisXYZ(MODEL_SCALE);
    AddComponent<ComponentCollisionModel>()->AttachToModel();
    AddComponent<ComponentPhysics>()->CreateMesh(GetComponent<ComponentModel>(), 1.0f);

    return true;
}
}    // namespace PoyPoy
