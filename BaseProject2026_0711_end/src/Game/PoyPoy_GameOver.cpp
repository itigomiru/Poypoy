//---------------------------------------------------------------------------
//!	@file	PoyPoy_GameOver.cpp
//! @brief	PoyPoy_GameOver
//---------------------------------------------------------------------------
#include "PoyPoy_GameOver.h"
#include "InGame.h"
#include "GameManager.h"

#include <System/Scene.h>
#include <System/Component/ComponentModel.h>
#include <System/Component/ComponentObjectController.h>
#include <System/Component/ComponentCollisionCapsule.h>
#include <System/Component/ComponentCollisionModel.h>
#include <System/Component/ComponentSpringArm.h>
#include "PoyPoy_Title.h"
#include <System/ImGui.h>           // Stage4 E1: ImGuiViewportOrigin()
#include <System/Utils/UIBackend.h>

namespace PoyPoy {

namespace {

//! @brief 直近の試合結果の表示行を作る(結果なしなら空文字)
//! @return 結果行テキスト(ASCIIのみ。imguiフォントのグリフ範囲内)
std::string FormatMatchResultLine()
{
    const GameManager::MatchResult& result = GameManager::GetLastResult();
    if(!result.valid)
        return std::string();

    if(result.winner_id != GameManager::InvalidPlayerID)
        return "Winner: " + result.winner_name;
    if(result.time_up)
        return "Time Up - Draw";
    return "Draw";
}

}    // namespace

bool PoyPoy_GameOver::Init()
{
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

void PoyPoy_GameOver::Update()
{
    //if(Input::IsKeyDown(KEY_INPUT_SPACE))
    //	Scene::Change(Scene::GetScene<InGame>());

    if(GetSceneTime() >= 3.0f)
        Scene::Change(Scene::GetScene<PoyPoy_Title>());
}

void PoyPoy_GameOver::LateDraw()
{
    float ADJUST_X = (WINDOW_W / 1280.0f);
    float ADJUST_Y = (WINDOW_H / 720.0f);

    // Stage4 E1: IMGUI backend path (default). DxLib path below kept for A/B.
    // bg draw list vertices are main-viewport (screen) coords -> add origin.
    if(GetUIBackend() == UIBackend::IMGUI) {
        const ImVec2 vp = ImGuiViewportOrigin();
        ImDrawList* dl = ImGui::GetBackgroundDrawList();
        dl->AddText(GetUIFontTitle(), size_ * ADJUST_X, ImVec2(x_ * ADJUST_X + vp.x, y_ * ADJUST_Y + vp.y), IM_COL32(255, 255, 255, 255), "GameOver");

        // 勝敗結果行(GameManager の直近試合結果。ASCIIのみ=HUDフォントグリフ範囲)
        auto result_line = FormatMatchResultLine();
        if(!result_line.empty()) {
            float result_fs = 60.0f * ADJUST_X;
            dl->AddText(GetUIFontHud(), result_fs, ImVec2(x_ * ADJUST_X + vp.x, (y_ + size_ + 12) * ADJUST_Y + vp.y), IM_COL32(255, 255, 255, 255), result_line.c_str());
        }
        return;
    }

    SetFontSize(static_cast<int>(size_ * ADJUST_X));

    DrawFormatString(static_cast<int>(x_ * ADJUST_X), static_cast<int>(y_ * ADJUST_Y), GetColor(255, 255, 255), "GameOver");

    // 勝敗結果行(同上)
    auto result_line = FormatMatchResultLine();
    if(!result_line.empty()) {
        SetFontSize(static_cast<int>(60 * ADJUST_X));
        DrawFormatString(static_cast<int>(x_ * ADJUST_X), static_cast<int>((y_ + size_ + 12) * ADJUST_Y), GetColor(255, 255, 255), "%s", result_line.c_str());
    }
}

void PoyPoy_GameOver::GUI()
{
    ImGui::DragInt("Left", &x_);
    ImGui::DragInt("Top", &y_);
    ImGui::DragInt("Size", &size_);
}

}    // namespace PoyPoy
