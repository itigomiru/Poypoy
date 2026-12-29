//---------------------------------------------------------------------------
//!	@file	PoyPoy_CharacterSelect.cpp
//! @brief	キャラクターセレクト
//---------------------------------------------------------------------------
#include "PoyPoy_CharacterSelect.h"
#include "InGame.h"
#include "PoyPoy_KeyBinds.h"
#include "PoyPoy_Params.h"
#include "PoyPoy_MenuStage.h"
#include "PoyPoy_Sound.h"
#include "PoyPoy_Title.h"
#include "PoyPoy_Transition.h"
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
constexpr float STAT_H    = 36.0f;     //!< 能力1行の高さ
constexpr float STAT_X    = 128.0f;    //!< 能力の目盛りの左端(枠の左端から)
constexpr float GEM_SIZE  = 10.0f;     //!< 能力の目盛りの宝石の大きさ(中心から角まで)
constexpr float STAT_STEP = 25.0f;     //!< 能力の目盛り1つの幅
constexpr float READY_DARK = 0.62f;    //!< 決定した人の枠を暗くする割合
constexpr float CHECK_SIZE = 58.0f;    //!< 決定した印の丸の半径
constexpr float CHECK_POP  = 0.22f;    //!< 決定した印が弾んで出てくる時間(秒)
constexpr float HELP_H    = 21.0f;     //!< 操作説明1行の高さ

//! 操作説明の項目
constexpr std::pair<const char*, KeyBinds::Item> HELPS[] = {
    {"PICK/THROW", KeyBinds::Item::Action},
    {    "PSYCHO", KeyBinds::Item::Psycho},
    {      "SLAM",   KeyBinds::Item::Slam},
    {    "CROUCH", KeyBinds::Item::Crouch},
    {     "DODGE",  KeyBinds::Item::Dodge},
};

//! NPCの強さの表示名(NpcLevel と同じ並び)
constexpr const char* LEVEL_NAMES[] = {"EASY", "NORMAL", "HARD"};
static_assert(std::size(LEVEL_NAMES) == static_cast<size_t>(NpcLevel::Max));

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

    // 叩きつけキーで、NPCの強さを順に変える(決定したあとでも変えられる)
    if(Input::IsKeyDown(keys.slam)) {
        setup.npc_level = static_cast<NpcLevel>(Step(static_cast<u32>(setup.npc_level), 1, static_cast<u32>(NpcLevel::Max)));
        Sound::Play(Sound::SE::Cursor);
    }

    auto& entry = setup.entries[slot];
    if(Input::IsKeyDown(keys.action)) {
        if(IsAllReady())
            Transition::To(Scene::GetScene<InGame>(), Transition::Type::Loading);
        if(!ready_[slot])
            ready_time_[slot] = 0.0f;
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

    for(float& time : ready_time_) time += GetDeltaTime();
    if(Transition::IsClosing())
        return;

    if(Input::IsKeyDown(KEY_INPUT_BACK)) {
        Transition::To(Scene::GetScene<PoyPoy_Title>());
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
    const u32 gray   = GetColor(176, 166, 214);
    const u32 yellow = GetColor(255, 200, 40);
    const u32 back   = GetColor(50, 60, 100);
    const u32 color  = UIDraw::PlayerColor(index);

    const float x      = PANEL_X + index * (PANEL_W + PANEL_GAP);
    const float y      = PANEL_Y;
    const float left   = x + PADDING;
    const float center = x + PANEL_W * 0.5f;
    UIDraw::Panel(x, y, PANEL_W, PANEL_H, entry.joined ? color : back);
    UIDraw::Text(left, y + 10.0f, 36.0f, entry.joined ? color : gray, std::format("{}P", index + 1));

    if(!entry.joined) {
        UIDraw::TextCenter(center, y + 150.0f, 44.0f, gray, "NPC");
        const u32    level_colors[] = {GetColor(110, 220, 130), yellow, GetColor(255, 90, 70)};    // LEVEL_NAMES と同じ並び
        const size_t level          = static_cast<size_t>(setup.npc_level);
        UIDraw::TextCenter(center, y + 200.0f, 30.0f, level_colors[level], LEVEL_NAMES[level]);

        // 次に使える決定キーの案内(パッドは、つながっていてまだ使われていない物があるときだけ出す)
        UIDraw::TextCenter(center, y + 256.0f, 22.0f, gray, "PRESS TO PLAY");
        float line = y + 288.0f;
        bool  pad  = false;
        for(u32 i = 0; i < MatchSetup::DEVICES; ++i) {
            const bool is_pad = i >= MatchSetup::KEYBOARDS;
            if(setup.FindSlot(i) != MatchSetup::PARTICIPANTS || (is_pad && (pad || !Input::IsPadConnected(i - MatchSetup::KEYBOARDS))))
                continue;
            pad = pad || is_pad;
            UIDraw::TextCenter(center, line, 26.0f, white, (is_pad ? "PAD " : "") + std::string(KeyBinds::GetKeyName(KeyBinds::GetKey(i, KeyBinds::Item::Action))));
            line += 32.0f;
        }

        // 強さを変えるキーの案内(参加している人のうち、番号が一番若い人のキー)
        const auto joined = std::find_if(setup.entries.begin(), setup.entries.end(), [](const MatchSetup::Entry& e) { return e.joined; });
        if(joined != setup.entries.end())
            UIDraw::TextCenter(center, y + PANEL_H - 44.0f, 20.0f, gray, std::format("{}: LEVEL", KeyBinds::GetKeyName(KeyBinds::GetKey(joined->device, KeyBinds::Item::Slam))));
        return;
    }

    UIDraw::Text(x + 78.0f, y + 10.0f, 20.0f, white, "PLAYER");
    UIDraw::Text(x + 78.0f, y + 32.0f, 18.0f, gray, KeyBinds::GetDeviceName(entry.device));

    // 選んでいる間は、名前の左右に矢印を出す
    const u32 body = UIDraw::FromLinear(float3(spec.color.x, spec.color.y, spec.color.z));
    UIDraw::Box(x + 14.0f, y + 66.0f, PANEL_W - 26.0f, 46.0f, body, 0.28f);
    UIDraw::TextCenter(center, y + 72.0f, 33.0f, UIDraw::Mix(body, white, 0.35f), ready ? std::string(spec.name) : std::format("< {} >", spec.name));

    // 能力のゲージ
    const std::pair<const char*, s32> stats[] = {
        {  "STAMINA",        spec.stamina},
        {    "SPEED",          spec.speed},
        {    "POWER",          spec.power},
        {"PSY REGEN", spec.psycho_recover},
    };
    float row = y + 128.0f;
    for(const auto& [name, value] : stats) {
        UIDraw::Text(left, row + 1.0f, 17.0f, gray, name);
        for(s32 i = 0; i < CharacterSpec::STAT_MAX; ++i) UIDraw::Gem(x + STAT_X + STAT_STEP * (i + 0.5f), row + 11.0f, GEM_SIZE, body, i < value);
        row += STAT_H;
    }

    // 必殺技は技の色で、名前・消費量・短い説明を出す
    const u32 type = UIDraw::Mix(UIDraw::FromLinear(ComponentPsycho::GetTypeColor(entry.psycho)), white, 0.2f);
    UIDraw::Box(x + 14.0f, y + 276.0f, PANEL_W - 26.0f, 72.0f, type, 0.16f);
    UIDraw::Text(left, y + 279.0f, 14.0f, gray, "PSYCHO");
    UIDraw::TextRight(x + PANEL_W - PADDING, y + 279.0f, 14.0f, gray, std::format("PSY {:.0f}", ComponentPsycho::GetCost(entry.psycho)));
    UIDraw::TextCenter(center, y + 294.0f, 27.0f, type, ComponentPsycho::GetTypeName(entry.psycho));
    UIDraw::TextCenter(center, y + 321.0f, 21.0f, white, ComponentPsycho::GetTypeHelp(entry.psycho));

    // 操作説明
    float line = y + 358.0f;
    UIDraw::Text(left, line, 16.0f, gray, "MOVE");
    UIDraw::Text(x + 160.0f, line, 16.0f, white, KeyBinds::GetMoveName(entry.device));
    for(const auto& [name, item] : HELPS) {
        line += HELP_H;
        UIDraw::Text(left, line, 16.0f, gray, name);
        UIDraw::Text(x + 160.0f, line, 16.0f, white, KeyBinds::GetKeyName(KeyBinds::GetKey(entry.device, item)));
    }

    // 決定したら、枠全体を暗くして大きなチェックを出す(少し大きく出て、元の大きさに戻る)
    if(ready) {
        const float rate = (std::min)(ready_time_[index] / CHECK_POP, 1.0f);
        UIDraw::Box(x, y, PANEL_W, PANEL_H, GetColor(8, 4, 26), READY_DARK * rate);
        UIDraw::Check(center, y + PANEL_H * 0.5f, CHECK_SIZE * (rate + 0.35f * sinf(rate * DX_PI_F)));
    }
}

void PoyPoy_CharacterSelect::LateDraw()
{
    const u32 white = GetColor(255, 255, 255);
    UIDraw::TextCenterShadow(640.0f, 20.0f, 56.0f, white, "CHARACTER SELECT");

    for(u32 i = 0; i < MatchSetup::PARTICIPANTS; ++i) DrawPlayer(i);

    if(IsAllReady())
        UIDraw::MenuItem(640.0f, 626.0f, 700.0f, 46.0f, "PRESS PICK BUTTON TO START", true);
    UIDraw::Box(20.0f, 684.0f, 1240.0f, 26.0f, GetColor(24, 14, 58), 0.75f);
    UIDraw::TextCenter(640.0f, 687.0f, 19.0f, white, "LEFT/RIGHT: character   UP/DOWN: psycho   PICK: OK   CROUCH: cancel   BACKSPACE: title   P/START: pause");
}

}    // namespace PoyPoy
