//---------------------------------------------------------------------------
//!	@file	PoyPoy_KeyBinds.cpp
//! @brief	操作キーの割り当て
//---------------------------------------------------------------------------
#include "PoyPoy_KeyBinds.h"
#include <algorithm>
#include <filesystem>
#include <format>
#include <fstream>
#include <vector>

namespace PoyPoy::KeyBinds {
namespace {
constexpr const char* FILE_PATH = "data/_save/KeyConfig.txt";    //!< 保存先(1行に「機器の番号 操作の番号 キーID」)
constexpr int         NO_KEY    = -1;                            //!< キーがないことを表す値
constexpr u32         ITEMS     = static_cast<u32>(Item::Max);

using Table = std::array<PlayerKeys, MatchSetup::DEVICES>;

//! パッドの操作キー
constexpr PlayerKeys MakePadKeys(int pad)
{
    using enum Input::PadButton;
    auto key = [pad](Input::PadButton button) { return Input::PadKey(pad, button); };
    return {key(Up), key(Down), key(Left), key(Right), key(A), key(LB), key(B), key(X), key(RB), key(B)};
}

//! 最初の割り当て(キーボード1: 左手まわり / キーボード2: 右手まわり / パッド1～4)
constexpr Table DEFAULT_KEYS = {{
    // 上 下 左 右 / 拾う・投げる / 回避 / しゃがみ / 叩きつけ / 必殺技 / 取り消し
    {KEY_INPUT_W, KEY_INPUT_S, KEY_INPUT_A, KEY_INPUT_D, KEY_INPUT_SPACE, KEY_INPUT_LSHIFT, KEY_INPUT_C, KEY_INPUT_Q, KEY_INPUT_E, KEY_INPUT_C},
    {KEY_INPUT_UP, KEY_INPUT_DOWN, KEY_INPUT_LEFT, KEY_INPUT_RIGHT, KEY_INPUT_RSHIFT, KEY_INPUT_RCONTROL, KEY_INPUT_SLASH, KEY_INPUT_COMMA, KEY_INPUT_PERIOD, KEY_INPUT_SLASH},
    MakePadKeys(0),
    MakePadKeys(1),
    MakePadKeys(2),
    MakePadKeys(3),
}};

//! 操作と、キーの入れ物の対応(Item と同じ並び)
constexpr int PlayerKeys::* MEMBERS[] = {&PlayerKeys::up,   &PlayerKeys::down,   &PlayerKeys::left, &PlayerKeys::right, &PlayerKeys::action,
                                         &PlayerKeys::psycho, &PlayerKeys::slam, &PlayerKeys::crouch, &PlayerKeys::dodge};
static_assert(std::size(MEMBERS) == ITEMS);

//! キーの表示名。ここにあるキーだけを割り当てに使える(P、BACKSPACE、ESC、F1～などは、ゲーム側で使うので入れない)
struct KeyName
{
    int         key;     //!< キーID
    const char* name;    //!< 表示名
};
constexpr KeyName KEY_NAMES[] = {
    {KEY_INPUT_Q, "Q"}, {KEY_INPUT_W, "W"}, {KEY_INPUT_E, "E"}, {KEY_INPUT_R, "R"},
    {KEY_INPUT_T, "T"}, {KEY_INPUT_Y, "Y"}, {KEY_INPUT_U, "U"}, {KEY_INPUT_I, "I"},
    {KEY_INPUT_O, "O"}, {KEY_INPUT_A, "A"}, {KEY_INPUT_S, "S"}, {KEY_INPUT_D, "D"},
    {KEY_INPUT_F, "F"}, {KEY_INPUT_G, "G"}, {KEY_INPUT_H, "H"}, {KEY_INPUT_J, "J"},
    {KEY_INPUT_K, "K"}, {KEY_INPUT_L, "L"}, {KEY_INPUT_Z, "Z"}, {KEY_INPUT_X, "X"},
    {KEY_INPUT_C, "C"}, {KEY_INPUT_V, "V"}, {KEY_INPUT_B, "B"}, {KEY_INPUT_N, "N"},
    {KEY_INPUT_M, "M"}, {KEY_INPUT_0, "0"}, {KEY_INPUT_1, "1"}, {KEY_INPUT_2, "2"},
    {KEY_INPUT_3, "3"}, {KEY_INPUT_4, "4"}, {KEY_INPUT_5, "5"}, {KEY_INPUT_6, "6"},
    {KEY_INPUT_7, "7"}, {KEY_INPUT_8, "8"}, {KEY_INPUT_9, "9"}, {KEY_INPUT_SPACE, "SPACE"},
    {KEY_INPUT_RETURN, "ENTER"}, {KEY_INPUT_TAB, "TAB"}, {KEY_INPUT_LSHIFT, "L-SHIFT"}, {KEY_INPUT_RSHIFT, "R-SHIFT"},
    {KEY_INPUT_LCONTROL, "L-CTRL"}, {KEY_INPUT_RCONTROL, "R-CTRL"}, {KEY_INPUT_UP, "UP"}, {KEY_INPUT_DOWN, "DOWN"},
    {KEY_INPUT_LEFT, "LEFT"}, {KEY_INPUT_RIGHT, "RIGHT"}, {KEY_INPUT_COMMA, ","}, {KEY_INPUT_PERIOD, "."},
    {KEY_INPUT_SLASH, "/"}, {KEY_INPUT_SEMICOLON, ";"}, {KEY_INPUT_COLON, ":"}, {KEY_INPUT_MINUS, "-"},
    {KEY_INPUT_LBRACKET, "["}, {KEY_INPUT_RBRACKET, "]"}, {KEY_INPUT_NUMPAD0, "NUM 0"}, {KEY_INPUT_NUMPAD1, "NUM 1"},
    {KEY_INPUT_NUMPAD2, "NUM 2"}, {KEY_INPUT_NUMPAD3, "NUM 3"}, {KEY_INPUT_NUMPAD4, "NUM 4"}, {KEY_INPUT_NUMPAD5, "NUM 5"},
    {KEY_INPUT_NUMPAD6, "NUM 6"}, {KEY_INPUT_NUMPAD7, "NUM 7"}, {KEY_INPUT_NUMPAD8, "NUM 8"}, {KEY_INPUT_NUMPAD9, "NUM 9"},
    {KEY_INPUT_ADD, "NUM +"}, {KEY_INPUT_SUBTRACT, "NUM -"}, {KEY_INPUT_MULTIPLY, "NUM *"}, {KEY_INPUT_DIVIDE, "NUM /"},
    {KEY_INPUT_DECIMAL, "NUM ."}, {KEY_INPUT_NUMPADENTER, "NUM ENTER"},
};

//! パッドのボタンの表示名。ここにあるボタンだけを割り当てに使える(STARTはポーズ、BACKは取りやめに使う)
struct PadName
{
    Input::PadButton button;    //!< ボタン
    const char*      name;      //!< 表示名
};
constexpr PadName PAD_NAMES[] = {
    {Input::PadButton::A, "A"}, {Input::PadButton::B, "B"}, {Input::PadButton::X, "X"}, {Input::PadButton::Y, "Y"}, {Input::PadButton::LB, "LB"}, {Input::PadButton::RB, "RB"},
};

bool IsPad(u32 device)
{
    return device >= MatchSetup::KEYBOARDS;
}

//! @brief 操作がパッドの移動か(スティックと方向キーに決まっていて、変えられない)
bool IsPadMove(u32 device, Item item)
{
    return IsPad(device) && item < Item::Action;
}

//! @brief 機器で割り当てに使えるキーの一覧の取得
std::vector<int> GetUsableKeys(u32 device)
{
    std::vector<int> keys;
    if(IsPad(device)) {
        for(const auto& pad : PAD_NAMES) keys.push_back(Input::PadKey(static_cast<int>(device - MatchSetup::KEYBOARDS), pad.button));
    }
    else {
        for(const auto& key : KEY_NAMES) keys.push_back(key.key);
    }
    return keys;
}

//! @brief キーを書き換える
void Write(PlayerKeys& keys, Item item, int key)
{
    keys.*MEMBERS[static_cast<u32>(item)] = key;
    keys.cancel                           = keys.crouch;
}

//! @brief 同じキーを2つの操作で使っていないか
bool IsUnique(const Table& table)
{
    std::vector<int> used;
    for(const auto& keys : table) {
        for(auto member : MEMBERS) used.push_back(keys.*member);
    }
    std::sort(used.begin(), used.end());
    return std::adjacent_find(used.begin(), used.end()) == used.end();
}

//! @brief 保存した割り当てを読む(おかしな内容なら、全部最初の割り当てにする)
Table Load()
{
    Table         table = DEFAULT_KEYS;
    std::ifstream file(FILE_PATH);
    u32           device = 0;
    u32           item   = 0;
    int           key    = 0;
    while(file >> device >> item >> key) {
        if(device >= MatchSetup::DEVICES || item >= ITEMS || IsPadMove(device, static_cast<Item>(item)))
            return DEFAULT_KEYS;
        const auto usable = GetUsableKeys(device);
        if(std::find(usable.begin(), usable.end(), key) == usable.end())
            return DEFAULT_KEYS;
        Write(table[device], static_cast<Item>(item), key);
    }
    return IsUnique(table) ? table : DEFAULT_KEYS;
}

//! @brief 今の割り当て
Table& Current()
{
    static Table table = Load();
    return table;
}

//! @brief 今の割り当てを保存する
void Save()
{
    std::error_code error;
    std::filesystem::create_directories(std::filesystem::path(FILE_PATH).parent_path(), error);
    std::ofstream file(FILE_PATH);
    for(u32 device = 0; device < MatchSetup::DEVICES; ++device) {
        for(u32 i = 0; i < ITEMS; ++i) {
            if(!IsPadMove(device, static_cast<Item>(i)))
                file << device << ' ' << i << ' ' << GetKey(device, static_cast<Item>(i)) << '\n';
        }
    }
}
}    // namespace

const PlayerKeys& Get(u32 device)
{
    return Current()[device < MatchSetup::DEVICES ? device : 0];
}

PlayerKeys GetVirtualPad(int pad)
{
    return MakePadKeys(Input::PAD_MAX + pad);    // 仮想パッドの番号は、本物のパッドの後ろに続く
}

const PlayerKeys& GetDefault(u32 device)
{
    return DEFAULT_KEYS[device < MatchSetup::DEVICES ? device : 0];
}

int GetKey(u32 device, Item item)
{
    return Get(device).*MEMBERS[static_cast<u32>(item)];
}

void Set(u32 device, Item item, int key)
{
    const int before = GetKey(device, item);
    for(auto& keys : Current()) {
        for(u32 i = 0; i < ITEMS; ++i) {
            if(keys.*MEMBERS[i] == key)
                Write(keys, static_cast<Item>(i), before);
        }
    }
    Write(Current()[device], item, key);
    Save();
}

void Reset(u32 device)
{
    for(u32 i = 0; i < MatchSetup::DEVICES; ++i) {
        if(i == device || (!IsPad(i) && !IsPad(device)))
            Current()[i] = DEFAULT_KEYS[i];
    }
    Save();
}

int FindPressedKey(u32 device)
{
    for(int key : GetUsableKeys(device)) {
        if(Input::IsKeyDown(key))
            return key;
    }
    return NO_KEY;
}

const char* GetKeyName(int key)
{
    if(key >= Input::KEYBOARD_KEY_NUM) {
        const int button = (key - Input::KEYBOARD_KEY_NUM) % static_cast<int>(Input::PadButton::Max);
        for(const auto& pad : PAD_NAMES) {
            if(static_cast<int>(pad.button) == button)
                return pad.name;
        }
        return "?";
    }
    for(const auto& entry : KEY_NAMES) {
        if(entry.key == key)
            return entry.name;
    }
    return "?";
}

std::string GetMoveName(u32 device)
{
    if(IsPad(device))
        return "STICK/DPAD";

    // 1文字のキーばかりなら「WASD」のように並べ、矢印キーなら「ARROWS」にする
    std::string text;
    for(Item item : {Item::Up, Item::Left, Item::Down, Item::Right}) {
        const std::string name = GetKeyName(GetKey(device, item));
        if(name.size() != 1) {
            const auto& keys  = Get(device);
            const auto& arrow = DEFAULT_KEYS[1];
            return keys.up == arrow.up && keys.down == arrow.down && keys.left == arrow.left && keys.right == arrow.right ? "ARROWS" : "CUSTOM";
        }
        text += name;
    }
    return text;
}

std::string GetDeviceName(u32 device)
{
    return IsPad(device) ? std::format("PAD {}", device - MatchSetup::KEYBOARDS + 1) : std::format("KEYBOARD {}", device + 1);
}

std::string GetDecideHelp()
{
    return std::format("{} / PAD {}", GetKeyName(GetKey(0, Item::Action)), GetKeyName(GetKey(MatchSetup::KEYBOARDS, Item::Action)));
}

}    // namespace PoyPoy::KeyBinds
