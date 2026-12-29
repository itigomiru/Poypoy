//---------------------------------------------------------------------------
//!	@file	PoyPoy_CharacterSelect.cpp
//! @brief	キャラクターセレクト
//---------------------------------------------------------------------------
#include "PoyPoy_CharacterSelect.h"
#include "InGame.h"
#include "PoyPoy_Title.h"
#include "PoyPoy_UIDraw.h"
#include <System/Component/ComponentCamera.h>
#include <System/Component/ComponentModel.h>

namespace PoyPoy {
namespace {
constexpr float PANEL_W   = 560.0f;    //!< 選択欄の幅
constexpr float PANEL_H   = 500.0f;    //!< 選択欄の高さ
constexpr float PANEL_X   = 60.0f;     //!< 1P選択欄の左端
constexpr float PANEL_Y   = 110.0f;    //!< 選択欄の上端
constexpr float PANEL_GAP = 40.0f;     //!< 選択欄どうしの間隔
constexpr float STAT_H    = 44.0f;     //!< 能力1行の高さ

//! 選択欄の下に出す操作説明(1P / 2P)
constexpr const char* KEY_HELP[MatchSetup::LOCAL_PLAYERS][2] = {
    {    "SPACE:pick/charge  Q:slam  F:back throw",         "E:psycho  C:crouch  L-SHIFT:dodge"},
    {"R-SHIFT:pick/charge  ,:slam  M:back throw", ".:psycho  /:crouch  R-CTRL:dodge"},
};

//! @brief 一覧の番号を前後へ1つ動かす(端は反対側へつながる)
u32 Step(u32 value, int move, u32 count)
{
    return (value + count + move) % count;
}
}    // namespace

bool PoyPoy_CharacterSelect::Init()
{
    // 2Pは毎回、参加操作をしてから加わる
    MatchSetup::Get().entries[1].joined = false;
    ready_.fill(false);

    auto camera = Scene::Object::Create<Object>("Camera");
    camera
        ->AddComponent<ComponentCamera>()    //
        ->SetPositionAndTarget({0, 20, -50}, {0, 10, 0});

    auto ground = Scene::Object::Create<Object>("Ground");
    ground->AddComponent<ComponentModel>("data/Sample/SwordBout/Stage/Stage00.mv1");
    return true;
}

void PoyPoy_CharacterSelect::UpdatePlayer(u32 index)
{
    auto&             entry = MatchSetup::Get().entries[index];
    const PlayerKeys& keys  = MatchSetup::GetKeys(index);

    if(Input::IsKeyDown(keys.action)) {
        if(!entry.joined)
            entry.joined = true;
        else
            ready_[index] = true;
        return;
    }

    if(!entry.joined)
        return;

    // しゃがみキーで決定・参加を取り消す
    if(Input::IsKeyDown(keys.crouch)) {
        if(ready_[index])
            ready_[index] = false;
        else if(index != 0)
            entry.joined = false;
        return;
    }

    if(ready_[index])
        return;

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

void PoyPoy_CharacterSelect::Update()
{
    if(Input::IsKeyDown(KEY_INPUT_BACK)) {
        Scene::Change(Scene::GetScene<PoyPoy_Title>());
        return;
    }

    for(u32 i = 0; i < MatchSetup::LOCAL_PLAYERS; ++i) UpdatePlayer(i);

    // 1Pが決定し、参加した2Pも決定していれば試合開始
    const auto& entries = MatchSetup::Get().entries;
    if(ready_[0] && (!entries[1].joined || ready_[1]))
        Scene::Change(Scene::GetScene<InGame>());
}

void PoyPoy_CharacterSelect::DrawPlayer(u32 index)
{
    const auto& entry = MatchSetup::Get().entries[index];
    const auto& spec  = GetCharacterSpecs()[entry.character];

    const u32 white  = GetColor(255, 255, 255);
    const u32 gray   = GetColor(140, 150, 180);
    const u32 yellow = GetColor(255, 200, 40);
    const u32 back   = GetColor(50, 60, 100);
    const u32 color  = index == 0 ? GetColor(200, 60, 60) : GetColor(60, 140, 220);

    const float x = PANEL_X + index * (PANEL_W + PANEL_GAP);
    const float y = PANEL_Y;
    UIDraw::Box(x, y, PANEL_W, PANEL_H, GetColor(16, 24, 64));
    UIDraw::Frame(x, y, PANEL_W, PANEL_H, ready_[index] ? yellow : color);
    UIDraw::Text(x + 24.0f, y + 16.0f, 36.0f, color, std::format("{}P", index + 1));

    if(!entry.joined) {
        UIDraw::TextCenter(x + PANEL_W * 0.5f, y + 200.0f, 40.0f, white, "NPC");
        UIDraw::TextCenter(x + PANEL_W * 0.5f, y + 260.0f, 28.0f, gray, "Press R-SHIFT to join");
        return;
    }

    UIDraw::TextCenter(x + PANEL_W * 0.5f, y + 60.0f, 48.0f, white, std::format("<  {}  >", spec.name));

    // 能力のゲージ
    const std::pair<const char*, s32> stats[] = {
        {  "STAMINA",        spec.stamina},
        {    "SPEED",          spec.speed},
        {    "POWER",          spec.power},
        {  "PSY MAX",     spec.psycho_max},
        {"PSY REGEN", spec.psycho_recover},
    };
    float row = y + 136.0f;
    for(const auto& [name, value] : stats) {
        UIDraw::Text(x + 40.0f, row, 26.0f, gray, name);
        UIDraw::Bar(x + 210.0f, row + 7.0f, 260.0f, 14.0f, value / static_cast<float>(CharacterSpec::STAT_MAX), yellow, back);
        UIDraw::Text(x + 490.0f, row, 26.0f, white, std::format("{}", value));
        row += STAT_H;
    }

    UIDraw::Text(x + 40.0f, y + 366.0f, 26.0f, gray, "PSYCHO");
    UIDraw::Text(x + 210.0f, y + 362.0f, 32.0f, white, std::format("{}  (PSY {:.0f})", ComponentPsycho::GetTypeName(entry.psycho), ComponentPsycho::GetCost(entry.psycho)));

    UIDraw::Text(x + 24.0f, y + 420.0f, 22.0f, gray, KEY_HELP[index][0]);
    UIDraw::Text(x + 24.0f, y + 450.0f, 22.0f, gray, KEY_HELP[index][1]);

    if(ready_[index])
        UIDraw::Text(x + PANEL_W - 130.0f, y + 16.0f, 36.0f, yellow, "READY");
}

void PoyPoy_CharacterSelect::LateDraw()
{
    UIDraw::TextCenter(640.0f, 36.0f, 48.0f, GetColor(255, 255, 255), "CHARACTER SELECT");

    for(u32 i = 0; i < MatchSetup::LOCAL_PLAYERS; ++i) DrawPlayer(i);

    UIDraw::TextCenter(640.0f, 636.0f, 26.0f, GetColor(255, 255, 255), "LEFT/RIGHT: character   UP/DOWN: psycho   pick key: OK   crouch key: cancel   BACKSPACE: title");
}

}    // namespace PoyPoy
