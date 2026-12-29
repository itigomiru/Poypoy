//---------------------------------------------------------------------------
//!	@file	PoyPoy_MenuStage.cpp
//! @brief	タイトル・選択・結果画面の背景
//---------------------------------------------------------------------------
#include "PoyPoy_MenuStage.h"
#include "PoyPoy_Ground.h"
#include "PoyPoy_MatchSetup.h"
#include "PoyPoy_Player.h"
#include "PoyPoy_Sky.h"
#include <System/Component/ComponentCamera.h>
#include <System/Component/ComponentModel.h>

namespace PoyPoy::MenuStage {
namespace {
const float3    CAMERA_POSITION = {0.0f, 26.0f, -88.0f};    //!< カメラの位置
const float3    CAMERA_TARGET   = {0.0f, 24.0f, 0.0f};      //!< カメラの向く先
const float3    EARTH_DIRECTION = {0.57f, 0.26f, 1.0f};     //!< 地球が見える方向(画面の右上)
constexpr float CAMERA_FOV      = 45.0f;                    //!< 画角(度)
constexpr float CAMERA_NEAR     = 1.0f;                     //!< 映る範囲の手前
constexpr float CAMERA_FAR      = 2000.0f;                  //!< 映る範囲の奥
constexpr float CHARACTER_GAP   = 22.0f;                    //!< 並べる間隔
constexpr float CHARACTER_SCALE = 0.1f;                     //!< モデルの大きさ(試合と同じ)
}    // namespace

void Create(bool with_characters)
{
    Scene::Object::Create<Object>("Camera")
        ->AddComponent<ComponentCamera>()
        ->SetPerspective(CAMERA_FOV)
        ->SetNearFar(CAMERA_NEAR, CAMERA_FAR)
        ->SetPositionAndTarget(CAMERA_POSITION, CAMERA_TARGET);

    Scene::Object::Create<Object>("Ground")->AddComponent<ComponentModel>(Ground::MODEL_PATH)->SetScaleAxisXYZ(Ground::MODEL_SCALE);

    Scene::Object::Create<Sky>()->SetEarthDirection(EARTH_DIRECTION);

    if(!with_characters)
        return;
    // 選べるキャラクターを、それぞれの服の色で全員並べる
    const auto specs = GetCharacterSpecs();
    for(size_t i = 0; i < specs.size(); ++i) {
        const float3 position((i - (specs.size() - 1) * 0.5f) * CHARACTER_GAP, 0.0f, 0.0f);
        AddCharacter(position, float3(specs[i].color.x, specs[i].color.y, specs[i].color.z));
    }
}

ComponentModelPtr AddCharacter(const float3& position, const float3& color)
{
    auto character = Scene::Object::Create<Object>("Character");
    character->SetTranslate(position);

    auto model = character->AddComponent<ComponentModel>(Player::MODEL_PATH);
    model->SetAnimation(Player::GetAnimations())->SetScaleAxisXYZ(CHARACTER_SCALE);
    model->SetRecolor(color, 1.0f);
    model->PlayAnimationNoSame("idle", true, 0.0f);
    return model;
}

}    // namespace PoyPoy::MenuStage
