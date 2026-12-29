//---------------------------------------------------------------------------
//!	@file	PoyPoy_CharacterSelect.cpp
//! @brief	キャラクターセレクト
//---------------------------------------------------------------------------
#include "PoyPoy_CharacterSelect.h"
#include "PoyPoy_Params.h"
#include "PoyPoy_Loading.h"
#include "PoyPoy_MenuStage.h"
#include "PoyPoy_Sound.h"
#include "PoyPoy_Title.h"
#include "PoyPoy_UIDraw.h"
#include <algorithm>
#include <format>

namespace PoyPoy {
namespace {
constexpr float PANEL_W   = 292.0f;    //!< 枠の幅
constexpr float PANEL_H   = 520.0f;    //!< 枠の高さ
constexpr float PANEL_X   = 28.0f;     //!< 1Pの枠の左端
constexpr float PANEL_Y   = 96.0f;     //!< 枠の上端
constexpr float PANEL_GAP = 18.67f;    //!< 枠どうしの間隔
constexpr float PADDING   = 18.0f;     //!< 枠の内側の余白
constexpr float STAT_H    = 30.0f;     //!< 能力1行の高さ
constexpr float HELP_H    = 21.0f;     //!< 操作説明1行の高さ

//! 操作説明の項目(HELP_KEYS と同じ並び)
constexpr const char* HELP_NAMES[] = {"PICK/THROW", "PSYCHO", "SLAM", "CROUCH", "DODGE"};

//! 機器の種類ごとの表示(キーボード1 / キーボード2 / パッド)
struct DeviceHelp
{
    const char* name;                              //!< 機器の名前
    const char* move;                              //!< 移動
    const char* keys[std::size(HELP_NAMES)];       //!< 操作説明
};
constexpr DeviceHelp DEVICE_HELPS[] = {
    {"KEYBOARD 1",      "WASD", {  "SPACE",  "E", "Q", "C", "L-SHIFT"}},
    {"KEYBOARD 2",    "ARROWS", {"R-SHIFT",  ".", ",", "/",  "R-CTRL"}},
    {       "PAD", "STICK/DPAD", {      "A", "RB", "X", "B",      "LB"}},
};

//! @brief 機器の表示の取得
const DeviceHelp& GetHelp(u32 device)
{
    return DEVICE_HELPS[(std::min)(device, MatchSetup::KEYBOARDS)];
}

//! @brief 機器の名前の取得(パッドは番号付き)
std::string GetDeviceName(u32 device)
{
    if(device < MatchSetup::KEYBOARDS)
        return GetHelp(device).name;
    return std::format("{} {}", GetHelp(device).name, device - MatchSetup::KEYBOARDS + 1);
}

//! @brief 一覧の番号を前後へ1つ動かす(端は反対側へつながる)
u32 Step(u32 value, int move, u32 count)
{
    return (value + count + move) % count;
}
}    // namespace

bool PoyPoy_CharacterSelect::Init()
{
    Params::Update();
    ready_.fill(false);

    MenuStage::Create(false);
    Sound::PlayBgm(Sound::BGM::Menu);
    return true;
}

void PoyPoy_CharacterSelect::UpdateDevice(u32 device)
{
    auto&             setup = MatchSetup::Get();
    const PlayerKeys& keys  = MatchSetup::GetKeys(device);
    const u32         slot  = setup.FindSlot(device);

    // まだ使われていない機器は、決定キーで空いている(NPCの)枠に入る
    if(slot == MatchSetup::PARTICIPANTS) {
        if(!Input::IsKeyDown(keys.action))
            return;
        for(u32 i = 0; i < MatchSetup::PARTICIPANTS; ++i) {
            if(setup.entries[i].joined)
                continue;
            setup.entries[i].joined = true;
            setup.entries[i].device = device;
            ready_[i]               = false;
            Sound::Play(Sound::SE::Decide);
            return;
        }
        return;
    }

    auto& entry = setup.entries[slot];
    if(Input::IsKeyDown(keys.action)) {
        if(IsAllReady())
            Scene::Change(Scene::GetScene<PoyPoy_Loading>());
        ready_[slot] = true;
        Sound::Play(Sound::SE::Decide);
        return;
    }

    // 取り消しキーは、決定の取り消し→NPCに戻す の順
    if(Input::IsKeyDown(keys.cancel)) {
        if(ready_[slot])
            ready_[slot] = false;
        else
            entry.joined = false;
        return;
    }

    if(ready_[slot])
        return;

    if(Input::IsKeyDown(keys.left) || Input::IsKeyDown(keys.right) || Input::IsKeyDown(keys.up) || Input::IsKeyDown(keys.down))
        Sound::Play(Sound::SE::Cursor);

    const u32 characters = static_cast<u32>(GetCharacterSpecs().size());
    const u32 psychos    = static_cast<u32>(PsychoType::Max);
    if(Input::IsKeyDown(keys.left))
        entry.character = Step(entry.character, -1, characters);
    if(Input::IsKeyDown(keys.right))
        entry.character = Step(entry.character, 1, characters);
    if(Input::IsKeyDown(keys.up))
        entry.psycho = static_cast<PsychoType>(Step(static_cast<u32>(entry.psycho), -1, psychos));
    if(Input::IsKeyDown(keys.down))
        entry.psycho = static_cast<PsychoType>(Step(static_cast<u32>(entry.psycho), 1, psychos));
}

bool PoyPoy_CharacterSelect::IsAllReady() const
{
    const auto& entries = MatchSetup::Get().entries;
    bool        any     = false;
    for(u32 i = 0; i < MatchSetup::PARTICIPANTS; ++i) {
        if(!entries[i].joined)
            continue;
        if(!ready_[i])
            return false;
        any = true;
    }
    return any;
}

void PoyPoy_CharacterSelect::Update()
{
    Params::Update();

    if(Input::IsKeyDown(KEY_INPUT_BACK)) {
        Scene::Change(Scene::GetScene<PoyPoy_Title>());
        return;
    }

    for(u32 i = 0; i < MatchSetup::DEVICES; ++i) UpdateDevice(i);
}

void PoyPoy_CharacterSelect::DrawPlayer(u32 index)
{
    const auto& setup = MatchSetup::Get();
    const auto& entry = setup.entries[index];
    const auto& spec  = GetCharacterSpecs()[entry.character];
    const bool  ready = entry.joined && ready_[index];

    const u32 white  = GetColor(255, 255, 255);
    const u32 gray   = GetColor(140, 150, 180);
    const u32 yellow = GetColor(255, 200, 40);
    const u32 back   = GetColor(50, 60, 100);
    const u32 color  = UIDraw::PlayerColor(index);

    const float x      = PANEL_X + index * (PANEL_W + PANEL_GAP);
    const float y      = PANEL_Y;
    const float left   = x + PADDING;
    const float center = x + PANEL_W * 0.5f;
    UIDraw::Box(x, y, PANEL_W, PANEL_H, GetColor(16, 24, 64));
    UIDraw::Frame(x, y, PANEL_W, PANEL_H, ready ? yellow : entry.joined ? color : back);
    UIDraw::Text(left, y + 12.0f, 36.0f, color, std::format("{}P", index + 1));

    if(!entry.joined) {
        UIDraw::TextCenter(center, y + 150.0f, 44.0f, gray, "NPC");

        // 次に使える決定キーの案内(パッドは、つながっていてまだ使われていない物があるときだけ出す)
        UIDraw::TextCenter(center, y + 226.0f, 22.0f, gray, "PRESS TO PLAY");
        float line = y + 258.0f;
        bool  pad  = false;
        for(u32 i = 0; i < MatchSetup::DEVICES; ++i) {
            const bool is_pad = i >= MatchSetup::KEYBOARDS;
            if(setup.FindSlot(i) != MatchSetup::PARTICIPANTS || (is_pad && (pad || !Input::IsPadConnected(i - MatchSetup::KEYBOARDS))))
                continue;
            pad = pad || is_pad;
            UIDraw::TextCenter(center, line, 26.0f, white, is_pad ? "PAD A" : GetHelp(i).keys[0]);
            line += 32.0f;
        }
        return;
    }

    const auto& help = GetHelp(entry.device);
    UIDraw::Text(x + 78.0f, y + 10.0f, 20.0f, white, "PLAYER");
    UIDraw::Text(x + 78.0f, y + 32.0f, 18.0f, gray, GetDeviceName(entry.device));
    if(ready)
        UIDraw::Text(x + PANEL_W - 84.0f, y + 16.0f, 26.0f, yellow, "READY");

    UIDraw::TextCenter(center, y + 72.0f, 36.0f, UIDraw::FromLinear(float3(spec.color.x, spec.color.y, spec.color.z)), std::format("<  {}  >", spec.name));

    // 能力のゲージ
    const std::pair<const char*, s32> stats[] = {
        {  "STAMINA",        spec.stamina},
        {    "SPEED",          spec.speed},
        {    "POWER",          spec.power},
        {  "PSY MAX",     spec.psycho_max},
        {"PSY REGEN", spec.psycho_recover},
    };
    float row = y + 128.0f;
    for(const auto& [name, value] : stats) {
        UIDraw::Text(left, row, 20.0f, gray, name);
        UIDraw::Bar(x + 122.0f, row + 5.0f, 122.0f, 11.0f, value / static_cast<float>(CharacterSpec::STAT_MAX), yellow, back);
        UIDraw::Text(x + 258.0f, row, 20.0f, white, std::format("{}", value));
        row += STAT_H;
    }

    UIDraw::Text(left, y + 290.0f, 20.0f, gray, "PSYCHO");
    UIDraw::TextCenter(center, y + 312.0f, 26.0f, white, std::format("{}  (PSY {:.0f})", ComponentPsycho::GetTypeName(entry.psycho), ComponentPsycho::GetCost(entry.psycho)));

    // 操作説明
    float line = y + 358.0f;
    UIDraw::Text(left, line, 18.0f, gray, "MOVE");
    UIDraw::Text(x + 160.0f, line, 18.0f, white, help.move);
    for(size_t i = 0; i < std::size(HELP_NAMES); ++i) {
        line += HELP_H;
        UIDraw::Text(left, line, 18.0f, gray, HELP_NAMES[i]);
        UIDraw::Text(x + 160.0f, line, 18.0f, white, help.keys[i]);
    }
}

void PoyPoy_CharacterSelect::LateDraw()
{
    const u32 white = GetColor(255, 255, 255);
    UIDraw::TextCenter(640.0f, 28.0f, 48.0f, white, "CHARACTER SELECT");

    for(u32 i = 0; i < MatchSetup::PARTICIPANTS; ++i) DrawPlayer(i);

    if(IsAllReady())
        UIDraw::TextCenter(640.0f, 628.0f, 40.0f, GetColor(255, 200, 40), "PRESS PICK BUTTON TO START");
    UIDraw::TextCenter(640.0f, 676.0f, 22.0f, white, "LEFT/RIGHT: character   UP/DOWN: psycho   PICK: OK   CROUCH: cancel / back to NPC   BACKSPACE: title   P / START: pause (in game)");
}

}    // namespace PoyPoy
