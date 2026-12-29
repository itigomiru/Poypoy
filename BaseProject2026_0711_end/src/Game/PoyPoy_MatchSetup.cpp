//---------------------------------------------------------------------------
//!	@file	PoyPoy_MatchSetup.cpp
//! @brief	キャラクター性能表と試合の参加設定
//---------------------------------------------------------------------------
#include "PoyPoy_MatchSetup.h"

namespace PoyPoy {
namespace {
//! キャラクター性能表(名前は仮。キャラが決まったらここを書き換える)
constexpr CharacterSpec CHARACTER_SPECS[] = {
    // 名前      体力 速さ 力 PSY最大 PSY回復
    {"BALANCE", 3, 3, 3, 3, 3},
    {  "TOUGH", 5, 2, 3, 4, 2},
    {  "SPEED", 2, 6, 2, 3, 3},
    {  "POWER", 4, 3, 6, 3, 1},
    { "PSYCHO", 2, 3, 2, 4, 6},
};

//! 操作キー(1P: 左手まわり / 2P: 右手まわり)
constexpr PlayerKeys PLAYER_KEYS[MatchSetup::LOCAL_PLAYERS] = {
    { KEY_INPUT_W,    KEY_INPUT_S,    KEY_INPUT_A,     KEY_INPUT_D,  KEY_INPUT_SPACE,   KEY_INPUT_LSHIFT,     KEY_INPUT_C,     KEY_INPUT_Q, KEY_INPUT_F,      KEY_INPUT_E},
    {KEY_INPUT_UP, KEY_INPUT_DOWN, KEY_INPUT_LEFT, KEY_INPUT_RIGHT, KEY_INPUT_RSHIFT, KEY_INPUT_RCONTROL, KEY_INPUT_SLASH, KEY_INPUT_COMMA, KEY_INPUT_M, KEY_INPUT_PERIOD},
};
}    // namespace

std::span<const CharacterSpec> GetCharacterSpecs()
{
    return CHARACTER_SPECS;
}

MatchSetup& MatchSetup::Get()
{
    static MatchSetup setup;
    return setup;
}

const PlayerKeys& MatchSetup::GetKeys(u32 index)
{
    return PLAYER_KEYS[index < LOCAL_PLAYERS ? index : 0];
}

}    // namespace PoyPoy
