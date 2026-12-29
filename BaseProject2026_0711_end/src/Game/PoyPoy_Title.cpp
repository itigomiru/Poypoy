//---------------------------------------------------------------------------
//!	@file	PoyPoy_Title.cpp
//! @brief	PoyPoy_Title
//---------------------------------------------------------------------------
#include "PoyPoy_Title.h"
#include "PoyPoy_CharacterSelect.h"
#include "PoyPoy_MenuStage.h"
#include "PoyPoy_Sound.h"
#include "PoyPoy_UIDraw.h"

namespace PoyPoy {

bool PoyPoy_Title::Init()
{
    // 最初に1回動作する
    // ただし trueを返さなければ Initに何回も来る仕様。
    MenuStage::Create(true);
    Sound::PlayBgm(Sound::BGM::Menu);
    return true;
}

void PoyPoy_Title::Update()
{
    // 決定キーを押した人が1Pになって、キャラクターセレクトへ
    const u32 device = MatchSetup::FindPressedDevice();
    if(device == MatchSetup::DEVICES)
        return;
    Sound::Play(Sound::SE::Decide);
    MatchSetup::Get().Reset(device);
    Scene::Change(Scene::GetScene<PoyPoy_CharacterSelect>());
}

void PoyPoy_Title::LateDraw()
{
    const u32 white = GetColor(255, 255, 255);
    UIDraw::TextCenter(static_cast<float>(title_x_), static_cast<float>(title_y_), static_cast<float>(title_size_), white, "PoyPoy");

    // スタート案内(1秒周期で点滅)
    if(static_cast<int>(GetSceneTime() * 2.0f) % 2 == 0)
        UIDraw::TextCenter(static_cast<float>(title_x_), 636.0f, 40.0f, white, "Press SPACE / PAD A");
}

void PoyPoy_Title::GUI()
{
    ImGui::DragInt("TitleLeft", &title_x_);
    ImGui::DragInt("TitleTop", &title_y_);
    ImGui::DragInt("TitleSize", &title_size_);
}

}    // namespace PoyPoy
