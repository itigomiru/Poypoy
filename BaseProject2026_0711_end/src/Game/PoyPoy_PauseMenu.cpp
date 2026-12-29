//---------------------------------------------------------------------------
//!	@file	PoyPoy_PauseMenu.cpp
//! @brief	試合中のポーズ画面
//---------------------------------------------------------------------------
#include "PoyPoy_PauseMenu.h"
#include "PoyPoy_CharacterSelect.h"
#include "PoyPoy_MatchSetup.h"
#include "PoyPoy_Sound.h"
#include "PoyPoy_Title.h"
#include "PoyPoy_Transition.h"
#include "PoyPoy_UIDraw.h"

namespace PoyPoy {
namespace {
enum Item : u32 {
    Resume,       //!< 試合に戻る
    Character,    //!< キャラクターを選び直す
    Title,        //!< タイトルへ
    ItemMax,
};
constexpr const char* ITEM_NAMES[ItemMax] = {"RESUME", "CHARACTER SELECT", "TITLE"};

constexpr float PANEL_W  = 560.0f;    //!< 枠の幅
constexpr float PANEL_H  = 340.0f;    //!< 枠の高さ
constexpr float PANEL_X  = 360.0f;    //!< 枠の左端
constexpr float PANEL_Y  = 170.0f;    //!< 枠の上端
constexpr float CENTER_X = 640.0f;    //!< 画面の中央
constexpr float ITEM_Y   = 294.0f;    //!< 最初の項目の上端
constexpr float ITEM_H   = 62.0f;     //!< 項目どうしの間隔
constexpr float ITEM_W   = 440.0f;    //!< 項目1つの幅
constexpr float DIM      = 0.45f;     //!< 後ろの試合の画面を暗くする割合

//! @brief ポーズのキーが今押されたか
bool IsPauseKeyDown()
{
    if(Input::IsKeyDown(KEY_INPUT_P))
        return true;
    for(int pad = 0; pad < Input::PAD_MAX; ++pad) {
        if(Input::IsKeyDown(Input::PadKey(pad, Input::PadButton::Start)))
            return true;
    }
    return false;
}
}    // namespace

bool PauseMenu::Init()
{
    Super::Init();

    SetName("PauseMenu");
    SetStatus(StatusBit::DisablePause, true);    // ポーズ中も、このメニューだけは動かす
    return true;
}

void PauseMenu::SetOpen(bool open)
{
    open_   = open;
    select_ = Resume;
    Scene::SetPause(open);
    Sound::Play(Sound::SE::Decide);
}

void PauseMenu::Decide()
{
    const u32 item = select_;
    SetOpen(false);
    if(item == Item::Character)
        Transition::To(Scene::GetScene<PoyPoy_CharacterSelect>());
    if(item == Title)
        Transition::To(Scene::GetScene<PoyPoy_Title>());
}

void PauseMenu::Update()
{
    Super::Update();

    if(Transition::IsClosing())
        return;

    if(IsPauseKeyDown()) {
        SetOpen(!open_);
        return;
    }
    if(!open_)
        return;

    for(u32 i = 0; i < MatchSetup::DEVICES; ++i) {
        const PlayerKeys& keys = MatchSetup::GetKeys(i);
        const bool        up   = Input::IsKeyDown(keys.up);
        if(up || Input::IsKeyDown(keys.down)) {
            select_ = (select_ + (up ? ItemMax - 1 : 1)) % ItemMax;
            Sound::Play(Sound::SE::Cursor);
        }
        if(Input::IsKeyDown(keys.action)) {
            Decide();
            return;
        }
    }
}

void PauseMenu::LateDraw()
{
    if(!open_)
        return;

    UIDraw::Dim(DIM);
    UIDraw::Panel(PANEL_X, PANEL_Y, PANEL_W, PANEL_H, GetColor(236, 204, 128));
    UIDraw::TextCenterShadow(CENTER_X, PANEL_Y + 18.0f, 72.0f, GetColor(255, 255, 255), "PAUSE");
    for(u32 i = 0; i < ItemMax; ++i) UIDraw::MenuItem(CENTER_X, ITEM_Y + ITEM_H * i, ITEM_W, ITEM_H - 10.0f, ITEM_NAMES[i], i == select_);
}
}    // namespace PoyPoy
