//---------------------------------------------------------------------------
//!	@file	PoyPoy_KeyBinds.h
//! @brief	操作キーの割り当て
//---------------------------------------------------------------------------
#pragma once
#include "PoyPoy_MatchSetup.h"
#include <string>

//! @brief 機器ごとの操作キーの割り当て。変えた内容は data/_save/KeyConfig.txt に残り、次に起動したときも使う
namespace PoyPoy::KeyBinds {

//! @brief 割り当てを変えられる操作
enum class Item : u32 {
    Up,        //!< 上へ動く
    Down,      //!< 下へ動く
    Left,      //!< 左へ動く
    Right,     //!< 右へ動く
    Action,    //!< 拾う・投げる
    Psycho,    //!< 必殺技
    Slam,      //!< 叩きつけ
    Crouch,    //!< しゃがみ(選択画面の取り消しも兼ねる)
    Dodge,     //!< 前転回避
    Max,
};

//! @brief 今の割り当ての取得
//! @param device 機器の番号
const PlayerKeys& Get(u32 device);

//! @brief NPCが使う仮想パッドの割り当ての取得(変えられない)
//! @param pad 仮想パッドの番号
PlayerKeys GetVirtualPad(int pad);

//! @brief 最初の割り当ての取得
//! @param device 機器の番号
const PlayerKeys& GetDefault(u32 device);

//! @brief 操作に割り当てたキーの取得
int GetKey(u32 device, Item item);

//! @brief キーを割り当てて保存する(ほかの操作で使っているキーなら、その操作と入れ替える)
void Set(u32 device, Item item, int key);

//! @brief 最初の割り当てに戻して保存する(キーボードはキーを分け合っているので、2つとも戻す)
void Reset(u32 device);

//! @brief 機器のキーのうち、割り当てに使えるキーが今押されたか調べる
//! @return キーID(押されていなければ -1)
int FindPressedKey(u32 device);

//! @brief キーの表示名の取得(ASCIIのみ)
const char* GetKeyName(int key);

//! @brief 移動キーをまとめた表示名の取得
std::string GetMoveName(u32 device);

//! @brief 機器の名前の取得(パッドは番号付き)
std::string GetDeviceName(u32 device);

//! @brief 決定キーの案内の取得(キーボード1とパッド1)
std::string GetDecideHelp();

}    // namespace PoyPoy::KeyBinds
