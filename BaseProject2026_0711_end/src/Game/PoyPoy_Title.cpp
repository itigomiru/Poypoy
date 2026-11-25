//---------------------------------------------------------------------------
//!	@file	PoyPoy_Title.cpp
//! @brief	PoyPoy_Title
//---------------------------------------------------------------------------
#include "PoyPoy_Title.h"
#include "InGame.h"
#include "PoyPoy_UI.h"

#include <System/Scene.h>
#include <System/Component/ComponentModel.h>
#include <System/Component/ComponentObjectController.h>
#include <System/Component/ComponentCollisionCapsule.h>
#include <System/Component/ComponentCollisionModel.h>
#include <System/Component/ComponentSpringArm.h>

namespace PoyPoy {

bool PoyPoy_Title::Init()
{
    // タイトル画面にもUIを表示する
    Scene::Object::Create<PoyPoy_UI>();

    // 最初に1回動作する
    // ただし trueを返さなければ Initに何回も来る仕様。
    auto camera = Scene::Object::Create<Object>("Camera");

    camera
        ->AddComponent<ComponentCamera>()    //
        ->SetPositionAndTarget({0, 20, -50}, {0, 10, 0});

    auto ground = Scene::Object::Create<Object>("Ground");
    ground->AddComponent<ComponentModel>("data/Sample/SwordBout/Stage/Stage00.mv1");
    ground->AddComponent<ComponentCollisionModel>()->AttachToModel();
    return true;
}

void PoyPoy_Title::Update()
{
    // Spaceキーでゲーム開始
    if(Input::IsKeyDown(KEY_INPUT_SPACE))
        Scene::Change(Scene::GetScene<InGame>());
}

void PoyPoy_Title::LateDraw()
{
    float ADJUST_X = (WINDOW_W / 1280.0f);
    float ADJUST_Y = (WINDOW_H / 720.0f);

    SetFontSize(static_cast<int>(title_size_ * ADJUST_X));

    DrawFormatString(static_cast<int>(title_x_ * ADJUST_X), static_cast<int>(title_y_ * ADJUST_Y), GetColor(255, 255, 255), "PoyPoy");

    // スタート案内(1秒周期で点滅)
    if(((int)(GetSceneTime() * 2.0f)) % 2 == 0) {
        SetFontSize(static_cast<int>(60 * ADJUST_X));
        DrawFormatString(static_cast<int>(title_x_ * ADJUST_X), static_cast<int>((title_y_ + 420) * ADJUST_Y), GetColor(255, 255, 255), "Press SPACE");
    }
}

void PoyPoy_Title::GUI()
{
    ImGui::DragInt("TitleLeft", &title_x_);
    ImGui::DragInt("TitleTop", &title_y_);
    ImGui::DragInt("TitleSize", &title_size_);
}

}    // namespace PoyPoy
