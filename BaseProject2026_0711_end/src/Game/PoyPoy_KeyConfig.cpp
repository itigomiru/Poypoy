//---------------------------------------------------------------------------
//!	@file	PoyPoy_KeyConfig.cpp
//! @brief	操作キーを変える画面
//---------------------------------------------------------------------------
#include "PoyPoy_KeyConfig.h"
#include "PoyPoy_MenuStage.h"
#include "PoyPoy_Sound.h"
#include "PoyPoy_Title.h"
#include "PoyPoy_Transition.h"
#include "PoyPoy_UIDraw.h"
#include <format>

namespace PoyPoy {
namespace {
constexpr float PANEL_W  = 640.0f;    //!< 枠の幅
constexpr float PANEL_X  = 320.0f;    //!< 枠の左端
constexpr float PANEL_Y  = 84.0f;     //!< 枠の上端
constexpr float PANEL_H  = 556.0f;    //!< 枠の高さ
constexpr float CENTER_X = 640.0f;    //!< 画面の中央
constexpr float NAME_X   = 380.0f;    //!< 操作の名前の左端
constexpr float KEY_X    = 800.0f;    //!< キーの名前の中央
constexpr float ROW_Y    = 164.0f;    //!< 最初の行の上端
constexpr float ROW_H    = 40.0f;     //!< 1行の高さ
constexpr float ROW_TEXT = 30.0f;     //!< 行の文字の大きさ
constexpr float BLINK    = 3.0f;      //!< キー待ちの表示の点滅の速さ(1秒あたりの切り替え回数)

//! 操作の名前(KeyBinds::Item と同じ並び)
constexpr const char* ITEM_NAMES[] = {"MOVE UP", "MOVE DOWN", "MOVE LEFT", "MOVE RIGHT", "PICK / THROW", "PSYCHO", "SLAM", "CROUCH / CANCEL", "DODGE"};
static_assert(std::size(ITEM_NAMES) == static_cast<size_t>(KeyBinds::Item::Max));

u32 g_device = 0;    //!< 表示している機器の番号

bool IsPad()
{
    return g_device >= MatchSetup::KEYBOARDS;
}

//! @brief 表示する最初の操作の番号の取得(パッドの移動は変えられないので、行に出さない)
u32 FirstItem()
{
    return static_cast<u32>(IsPad() ? KeyBinds::Item::Action : KeyBinds::Item::Up);
}

//! @brief 操作の行の数の取得
u32 ItemRows()
{
    return static_cast<u32>(KeyBinds::Item::Max) - FirstItem();
}

//! @brief キー待ちや画面をやめるキーが押されたか
bool IsBackKeyDown()
{
    if(Input::IsKeyDown(KEY_INPUT_BACK))
        return true;
    for(int pad = 0; pad < Input::PAD_MAX; ++pad) {
        if(Input::IsKeyDown(Input::PadKey(pad, Input::PadButton::Back)))
            return true;
    }
    return false;
}
}    // namespace

void PoyPoy_KeyConfig::SetDevice(u32 device)
{
    g_device = device < MatchSetup::DEVICES ? device : 0;
}

bool PoyPoy_KeyConfig::Init()
{
    select_  = 0;
    waiting_ = false;
    MenuStage::Create(false);
    return true;
}

void PoyPoy_KeyConfig::ChangeDevice(int move)
{
    do {
        g_device = (g_device + MatchSetup::DEVICES + move) % MatchSetup::DEVICES;
    } while(IsPad() && !Input::IsPadConnected(static_cast<int>(g_device - MatchSetup::KEYBOARDS)));
    select_ = 0;
    Sound::Play(Sound::SE::Cursor);
}

void PoyPoy_KeyConfig::Decide()
{
    Sound::Play(Sound::SE::Decide);
    if(select_ < ItemRows())
        waiting_ = true;
    else if(select_ == ItemRows())
        KeyBinds::Reset(g_device);
    else
        Transition::To(Scene::GetScene<PoyPoy_Title>(), Transition::Type::Fade);
}

void PoyPoy_KeyConfig::Update()
{
    if(Transition::IsClosing())
        return;

    if(waiting_) {
        if(IsBackKeyDown()) {
            waiting_ = false;
            return;
        }
        if(const int key = KeyBinds::FindPressedKey(g_device); key >= 0) {
            KeyBinds::Set(g_device, static_cast<KeyBinds::Item>(FirstItem() + select_), key);
            waiting_ = false;
            Sound::Play(Sound::SE::Decide);
        }
        return;
    }

    if(IsBackKeyDown()) {
        Transition::To(Scene::GetScene<PoyPoy_Title>(), Transition::Type::Fade);
        return;
    }

    for(u32 i = 0; i < MatchSetup::DEVICES; ++i) {
        const PlayerKeys& keys = KeyBinds::GetDefault(i);
        const u32         rows = ItemRows() + 2;    // 操作の行、元に戻す、戻る
        const bool        up   = Input::IsKeyDown(keys.up);
        const bool        left = Input::IsKeyDown(keys.left);
        if(up || Input::IsKeyDown(keys.down)) {
            select_ = (select_ + (up ? rows - 1 : 1)) % rows;
            Sound::Play(Sound::SE::Cursor);
        }
        if(left || Input::IsKeyDown(keys.right))
            ChangeDevice(left ? -1 : 1);
        if(Input::IsKeyDown(keys.action)) {
            Decide();
            return;
        }
    }
}

void PoyPoy_KeyConfig::LateDraw()
{
    const u32 white  = GetColor(255, 255, 255);
    const u32 gray   = GetColor(176, 166, 214);
    const u32 yellow = GetColor(255, 200, 40);
    UIDraw::TextCenterShadow(CENTER_X, 16.0f, 54.0f, white, "KEY CONFIG");
    UIDraw::Panel(PANEL_X, PANEL_Y, PANEL_W, PANEL_H, GetColor(236, 204, 128));
    UIDraw::TextCenter(CENTER_X, PANEL_Y + 18.0f, 38.0f, yellow, std::format("<  {}  >", KeyBinds::GetDeviceName(g_device)));

    float y = ROW_Y;
    for(u32 i = 0; i < ItemRows(); ++i, y += ROW_H) {
        const u32  item     = FirstItem() + i;
        const bool selected = i == select_;
        const bool wait     = selected && waiting_;
        if(selected)
            UIDraw::Box(PANEL_X + 14.0f, y - 3.0f, PANEL_W - 24.0f, ROW_H - 2.0f, yellow, 0.18f);
        UIDraw::Text(NAME_X, y, ROW_TEXT, selected ? yellow : gray, ITEM_NAMES[item]);
        if(!wait)
            UIDraw::TextCenter(KEY_X, y, ROW_TEXT, selected ? yellow : white, KeyBinds::GetKeyName(KeyBinds::GetKey(g_device, static_cast<KeyBinds::Item>(item))));
        else if(static_cast<int>(GetSceneTime() * BLINK) % 2 == 0)
            UIDraw::TextCenter(KEY_X, y, ROW_TEXT, white, "PRESS NEW KEY");
    }

    const char* commands[] = {"RESET TO DEFAULT", "BACK TO TITLE"};
    for(u32 i = 0; i < std::size(commands); ++i, y += ROW_H) UIDraw::TextCenter(CENTER_X, y + 12.0f, ROW_TEXT, ItemRows() + i == select_ ? yellow : gray, commands[i]);

    UIDraw::TextCenterShadow(CENTER_X, 670.0f, 20.0f, white,
                       waiting_ ? "BACKSPACE / PAD BACK: keep the current key" : "W S / UP DOWN: select    A D / LEFT RIGHT: device    SPACE / PAD A: change    BACKSPACE: title");
}

}    // namespace PoyPoy
