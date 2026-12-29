//---------------------------------------------------------------------------
//!	@file	PoyPoy_MatchSetup.cpp
//! @brief	キャラクター性能表と試合の参加設定
//---------------------------------------------------------------------------
#include "PoyPoy_MatchSetup.h"
#include "PoyPoy_Params.h"
#include <algorithm>
#include <string>

namespace PoyPoy {
namespace {
//! キャラクター性能表(名前は仮。キャラが決まったらここを書き換える)
constexpr CharacterSpec CHARACTER_SPECS[] = {
    // 名前      体力 速さ 力 PSY最大 PSY回復 服の色
    {"BALANCE", 3, 3, 3, 3, 3, {0.04f, 0.20f, 1.00f}},    // 青
    {  "TOUGH", 5, 2, 3, 4, 2, {0.04f, 0.65f, 0.08f}},    // 緑
    {  "SPEED", 2, 6, 2, 3, 3, {2.00f, 1.25f, 0.03f}},    // 黄
    {  "POWER", 4, 3, 6, 3, 1, {1.00f, 0.05f, 0.05f}},    // 赤
    { "PSYCHO", 2, 3, 2, 4, 6, {0.45f, 0.05f, 1.00f}},    // 紫
};

//! パッドの操作キー
constexpr PlayerKeys MakePadKeys(int pad)
{
    using enum Input::PadButton;
    auto key = [pad](Input::PadButton button) { return Input::PadKey(pad, button); };
    return {key(Up), key(Down), key(Left), key(Right), key(A), key(LB), key(B), key(X), key(RB), key(B)};
}

//! 機器ごとの操作キー(キーボード1: 左手まわり / キーボード2: 右手まわり / パッド1～4)
constexpr PlayerKeys DEVICE_KEYS[MatchSetup::DEVICES] = {
    // 上 下 左 右 / 拾う・投げる / 回避 / しゃがみ / 叩きつけ / 必殺技 / 取り消し
    {KEY_INPUT_W, KEY_INPUT_S, KEY_INPUT_A, KEY_INPUT_D, KEY_INPUT_SPACE, KEY_INPUT_LSHIFT, KEY_INPUT_C, KEY_INPUT_Q, KEY_INPUT_E, KEY_INPUT_C},
    {KEY_INPUT_UP, KEY_INPUT_DOWN, KEY_INPUT_LEFT, KEY_INPUT_RIGHT, KEY_INPUT_RSHIFT, KEY_INPUT_RCONTROL, KEY_INPUT_SLASH, KEY_INPUT_COMMA, KEY_INPUT_PERIOD, KEY_INPUT_SLASH},
    MakePadKeys(0),
    MakePadKeys(1),
    MakePadKeys(2),
    MakePadKeys(3),
};

//! 能力の段階を実数値に直す式(値 = BASE + STEP × 段階)
const Param MAX_HP_BASE("CharacterStat", "MaxHPBase", 55.0f);
const Param MAX_HP_STEP("CharacterStat", "MaxHPStep", 15.0f);
const Param MOVE_SPEED_BASE("CharacterStat", "MoveSpeedBase", 0.42f);
const Param MOVE_SPEED_STEP("CharacterStat", "MoveSpeedStep", 0.06f);
const Param POWER_BASE("CharacterStat", "PowerBase", 4.0f);
const Param POWER_STEP("CharacterStat", "PowerStep", 2.0f);
const Param PSYCHO_MAX_BASE("CharacterStat", "PsychoMaxBase", 40.0f);
const Param PSYCHO_MAX_STEP("CharacterStat", "PsychoMaxStep", 20.0f);
const Param PSYCHO_RECOVER_BASE("CharacterStat", "PsychoRecoverBase", 2.0f);
const Param PSYCHO_RECOVER_STEP("CharacterStat", "PsychoRecoverStep", 2.0f);
constexpr float MIN_STAT_VALUE = 0.01f;    //!< 換算した値の下限(体力0などで試合が壊れないように)
}    // namespace

float CharacterSpec::MaxHP() const
{
    return (std::max)(MAX_HP_BASE + MAX_HP_STEP * stamina, MIN_STAT_VALUE);
}

float CharacterSpec::MoveSpeed() const
{
    return (std::max)(MOVE_SPEED_BASE + MOVE_SPEED_STEP * speed, MIN_STAT_VALUE);
}

float CharacterSpec::Power() const
{
    return (std::max)(POWER_BASE + POWER_STEP * power, MIN_STAT_VALUE);
}

float CharacterSpec::PsychoMax() const
{
    return (std::max)(PSYCHO_MAX_BASE + PSYCHO_MAX_STEP * psycho_max, MIN_STAT_VALUE);
}

float CharacterSpec::PsychoRecover() const
{
    return (std::max)(PSYCHO_RECOVER_BASE + PSYCHO_RECOVER_STEP * psycho_recover, MIN_STAT_VALUE);
}

std::span<const CharacterSpec> GetCharacterSpecs()
{
    // Params.ini を読み直したときだけ、既定の表に上書きして作り直す
    static auto specs    = std::to_array(CHARACTER_SPECS);
    static u32  revision = 0;
    if(revision != Params::GetRevision()) {
        revision = Params::GetRevision();
        for(size_t i = 0; i < specs.size(); ++i) {
            const CharacterSpec& base = CHARACTER_SPECS[i];
            auto                 stat = [&base](const char* key, s32 def) {
                return static_cast<s32>(Params::Get(std::string("Chara_") + base.name, key, static_cast<float>(def), 1.0f, static_cast<float>(CharacterSpec::STAT_MAX)));
            };
            specs[i] = {base.name, stat("Stamina", base.stamina), stat("Speed", base.speed), stat("Power", base.power),
                        stat("PsychoMax", base.psycho_max), stat("PsychoRecover", base.psycho_recover), base.color};
        }
    }
    return specs;
}

MatchSetup& MatchSetup::Get()
{
    // 選択画面を通らずに試合を始めたとき用に、最初はキーボードの2人を入れておく
    static MatchSetup setup = [] {
        MatchSetup s;
        for(u32 i = 0; i < KEYBOARDS; ++i) {
            s.entries[i].joined = true;
            s.entries[i].device = i;
        }
        return s;
    }();
    return setup;
}

void MatchSetup::Reset(u32 device)
{
    for(auto& entry : entries) entry.joined = false;
    entries[0].joined = true;
    entries[0].device = device;
}

u32 MatchSetup::FindSlot(u32 device) const
{
    for(u32 i = 0; i < PARTICIPANTS; ++i) {
        if(entries[i].joined && entries[i].device == device)
            return i;
    }
    return PARTICIPANTS;
}

const PlayerKeys& MatchSetup::GetKeys(u32 device)
{
    return DEVICE_KEYS[device < DEVICES ? device : 0];
}

u32 MatchSetup::FindPressedDevice()
{
    for(u32 i = 0; i < DEVICES; ++i) {
        if(Input::IsKeyDown(DEVICE_KEYS[i].action))
            return i;
    }
    return DEVICES;
}

}    // namespace PoyPoy
