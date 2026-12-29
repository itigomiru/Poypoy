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
#include "PoyPoy_UIDraw.h"

namespace PoyPoy {
namespace {
enum Item : u32 {
    Start,        //!< 遊ぶ
    KeyConfig,    //!< 操作キーを変える
    ItemMax,
};
constexpr const char* ITEM_NAMES[ItemMax] = {"START", "KEY CONFIG"};

constexpr float ITEM_Y    = 606.0f;    //!< 最初の項目の上端
constexpr float ITEM_H    = 36.0f;     //!< 項目1つの高さ
constexpr float ITEM_TEXT = 34.0f;     //!< 項目の文字の大きさ
constexpr float SHADOW    = 2.0f;      //!< 項目の文字の影のずれ
constexpr float HELP_Y    = 684.0f;    //!< 決定キーの案内の上端
constexpr float HELP_TEXT = 22.0f;     //!< 決定キーの案内の文字の大きさ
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
        Scene::Change(Scene::GetScene<PoyPoy_KeyConfig>());
        return;
    }

    // 決定キーを押した人が1Pになって、キャラクターセレクトへ
    MatchSetup::Get().Reset(device);
    Scene::Change(Scene::GetScene<PoyPoy_CharacterSelect>());
}

void PoyPoy_Title::LateDraw()
{
    const u32 white = GetColor(255, 255, 255);
    UIDraw::TextCenter(static_cast<float>(title_x_), static_cast<float>(title_y_), static_cast<float>(title_size_), white, "PoyPoy");

    for(u32 i = 0; i < ItemMax; ++i) {
        const bool selected = i == select_;
        const std::string text = selected ? std::string("> ") + ITEM_NAMES[i] + " <" : ITEM_NAMES[i];
        const float       x    = static_cast<float>(title_x_);
        const float       y    = ITEM_Y + ITEM_H * i;
        UIDraw::TextCenter(x + SHADOW, y + SHADOW, ITEM_TEXT, GetColor(0, 0, 0), text);
        UIDraw::TextCenter(x, y, ITEM_TEXT, selected ? GetColor(255, 200, 40) : white, text);
    }

    // 決定キーの案内(1秒周期で点滅)
    if(static_cast<int>(GetSceneTime() * 2.0f) % 2 == 0)
        UIDraw::TextCenter(static_cast<float>(title_x_), HELP_Y, HELP_TEXT, white, "Press " + KeyBinds::GetDecideHelp());
}

void PoyPoy_Title::GUI()
{
    ImGui::DragInt("TitleLeft", &title_x_);
    ImGui::DragInt("TitleTop", &title_y_);
    ImGui::DragInt("TitleSize", &title_size_);
}

}    // namespace PoyPoy
