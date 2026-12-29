//---------------------------------------------------------------------------
//!	@file	PoyPoy_Rock.cpp
//! @brief	PoyPoy_Rock
//---------------------------------------------------------------------------

#include "PoyPoy_Rock.h"
#include "Component/ComponentThrowable.h"
#include <System/Component/ComponentCollisionSphere.h>
#include <System/Component/ComponentModel.h>

namespace PoyPoy {
//! @brief 名前と性能の設定
void Rock::Setup()
{
    SetName("Rock");

    // 重くて転がらない岩石の投げ物。見た目も重たげにゆっくり飛ぶ
    // 見た目は専用モデル未入手のため自作の暫定版
    SetModelPath("data/Game/Models/Primitive/Rock.x");
    SetThrowSpeed(40.0f);
    SetWeight(40.0f);
    SetBounce(0.05f);
    SetFriction(22.0f);
    SetGravityAccel(98.0f);
    SetSpin(0.0f);        // 転がさない
    SetDamage(15.0f);
    SetLiftTime(2.0f);    // 重いぶん短く持つ(上限が来ると自動で投げる。パワーで伸びる)

    SetMaxThrows(4);      // 頑丈なので、4回投げると砕ける
    SetMeteorRadius(15.0f);
    LoadParams("Rock");    // Params.ini の値で上書きする
}

//! @brief 初期化
//! @return 初期化終了
bool Rock::Init()
{
    Super::Init();

    Setup();
    SetModelScale(radius_);

    if(!GetModelPath().empty())
        AddComponent<ComponentModel>(GetModelPath())->SetScaleAxisXYZ(GetModelScale());

    // スフィアコリジョン(ほかの投げ物と違うコリジョンタイプ)
    AddComponent<ComponentCollisionSphere>()
        ->SetRadius(radius_)
        ->SetMass(GetWeight())
        ->SetCollisionGroup(ComponentCollision::CollisionGroup::THROWABLE)
        ->SetHitCollisionGroup((u32)ComponentCollision::CollisionGroup::GROUND | (u32)ComponentCollision::CollisionGroup::WALL |
                               (u32)ComponentCollision::CollisionGroup::PLAYER |
                               (u32)ComponentCollision::CollisionGroup::ENEMY |
                               (u32)ComponentCollision::CollisionGroup::THROWABLE |
                               // ETC(爆風)にも当たりを設定し、ほかの投げ物と同じ扱いにしておく
                               (u32)ComponentCollision::CollisionGroup::ETC);

    // 重力・投げる挙動(初速度・重さ・バウンド・摩擦)は ComponentThrowable がベースの設定値を受けて扱う
    AddComponent<ComponentThrowable>();

    return true;
}

}    // namespace PoyPoy
