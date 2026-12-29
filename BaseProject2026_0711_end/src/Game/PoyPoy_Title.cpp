//---------------------------------------------------------------------------
//!	@file	PoyPoy_Title.cpp
//! @brief	PoyPoy_Title
//---------------------------------------------------------------------------
#include "PoyPoy_Title.h"
#include "PoyPoy_CharacterSelect.h"
#include "PoyPoy_KeyBinds.h"
#include "PoyPoy_KeyConfig.h"
#include "PoyPoy_MenuStage.h"
#include "PoyPoy_Sound.h"
#include "PoyPoy_Transition.h"
#include "PoyPoy_UIDraw.h"

namespace PoyPoy {
namespace {
enum Item : u32 {
    Start,        //!< 遊ぶ
    KeyConfig,    //!< 操作キーを変える
    ItemMax,
};
constexpr const char* ITEM_NAMES[ItemMax] = {"START", "KEY CONFIG"};

constexpr float CIRCLE_R  = 175.0f;    //!< 題名の後ろの魔法陣の半径
constexpr float ITEM_Y    = 594.0f;    //!< 最初の項目の上端
constexpr float ITEM_W    = 300.0f;    //!< 項目1つの幅
constexpr float ITEM_H    = 44.0f;     //!< 項目1つの高さ
constexpr float ITEM_STEP = 49.0f;     //!< 項目どうしの間隔
constexpr float HELP_Y    = 690.0f;    //!< 決定キーの案内の上端
constexpr float HELP_TEXT = 20.0f;     //!< 決定キーの案内の文字の大きさ
}    // namespace

bool PoyPoy_Title::Init()
{
    // 最初に1回動作する
    // ただし trueを返さなければ Initに何回も来る仕様。
    select_ = Start;
    MenuStage::Create(true);
    Sound::PlayBgm(Sound::BGM::Menu);
    return true;
}

void PoyPoy_Title::Update()
{
    if(Transition::IsClosing())
        return;

    for(u32 i = 0; i < MatchSetup::DEVICES; ++i) {
        const PlayerKeys& keys = MatchSetup::GetKeys(i);
        const bool        up   = Input::IsKeyDown(keys.up);
        if(up || Input::IsKeyDown(keys.down)) {
            select_ = (select_ + (up ? ItemMax - 1 : 1)) % ItemMax;
            Sound::Play(Sound::SE::Cursor);
        }
    }

    const u32 device = MatchSetup::FindPressedDevice();
    if(device == MatchSetup::DEVICES)
        return;
    Sound::Play(Sound::SE::Decide);
    if(select_ == KeyConfig) {
        PoyPoy_KeyConfig::SetDevice(device);
        Transition::To(Scene::GetScene<PoyPoy_KeyConfig>(), Transition::Type::Fade);
        return;
    }

    // 決定キーを押した人が1Pになって、キャラクターセレクトへ
    MatchSetup::Get().Reset(device);
    Transition::To(Scene::GetScene<PoyPoy_CharacterSelect>());
}

void PoyPoy_Title::LateDraw()
{
    const u32 white = GetColor(255, 255, 255);
    const float center = title_y_ + title_size_ * 0.5f;
    UIDraw::MagicCircle(static_cast<float>(title_x_), center, CIRCLE_R, GetColor(190, 140, 255), 0.6f, 0.15f);
    UIDraw::TextCenterShadow(static_cast<float>(title_x_), static_cast<float>(title_y_), static_cast<float>(title_size_), GetColor(255, 214, 70), "PoyPoy");
    UIDraw::Sparkles(title_x_ - CIRCLE_R * 2.0f, center - CIRCLE_R * 0.7f, CIRCLE_R * 4.0f, CIRCLE_R * 1.4f, 16, GetColor(255, 244, 214));

    for(u32 i = 0; i < ItemMax; ++i) {
        const bool selected = i == select_;
        UIDraw::MenuItem(static_cast<float>(title_x_), ITEM_Y + ITEM_STEP * i, ITEM_W, ITEM_H, ITEM_NAMES[i], selected);
    }

    // 決定キーの案内(1秒周期で点滅)
    if(static_cast<int>(GetSceneTime() * 2.0f) % 2 == 0)
        UIDraw::TextCenterShadow(static_cast<float>(title_x_), HELP_Y, HELP_TEXT, white, "Press " + KeyBinds::GetDecideHelp());
}

void PoyPoy_Title::GUI()
{
    ImGui::DragInt("TitleLeft", &title_x_);
    ImGui::DragInt("TitleTop", &title_y_);
    ImGui::DragInt("TitleSize", &title_size_);
}

}    // namespace PoyPoy
