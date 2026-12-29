//---------------------------------------------------------------------------
//!	@file	InputKey.h
//! @brief	キー入力管理
//---------------------------------------------------------------------------
#pragma once

namespace Input {
//===========================================================================
//!	@name	パッドのボタンのキーID
//!	@brief	PadKey() の値は KEY_INPUT_* と同じように IsKey() / IsKeyDown() などへ渡せる(XInput対応パッド用)
//===========================================================================
//@{

constexpr int KEYBOARD_KEY_NUM = 256;    //!< キーボードのキーIDの数
constexpr int PAD_MAX          = 4;      //!< 同時に使えるパッドの数
constexpr int VIRTUAL_PAD_MAX  = 4;      //!< プログラムから押せる仮想パッドの数(AIの操作用。番号は本物のパッドの後ろに続く)

//! パッドのボタン。方向は左スティックと方向キーのどちらでも反応する
enum struct PadButton : int
{
    Up,
    Down,
    Left,
    Right,
    A,
    B,
    X,
    Y,
    LB,
    RB,
    Start,
    Back,

    Max,
};

//! パッドのボタンのキーIDを求める
//! @param	[in]	pad	    パッド番号(0～PAD_MAX-1)
//! @param	[in]	button	ボタン
constexpr int PadKey(int pad, PadButton button)
{
    return KEYBOARD_KEY_NUM + pad * static_cast<int>(PadButton::Max) + static_cast<int>(button);
}

//! パッドがつながっているか
//! @param	[in]	pad	パッド番号(0～PAD_MAX-1)
bool IsPadConnected(int pad);

//! 仮想パッドのボタンのキーIDを求める
//! @param	[in]	pad	    仮想パッドの番号(0～VIRTUAL_PAD_MAX-1)
//! @param	[in]	button	ボタン
constexpr int VirtualPadKey(int pad, PadButton button)
{
    return PadKey(PAD_MAX + pad, button);
}

//! 仮想パッドのボタンを押す(次のフレームの入力になる。押し続けるときは毎フレーム呼ぶ)
//! @param	[in]	pad	    仮想パッドの番号(0～VIRTUAL_PAD_MAX-1)
//! @param	[in]	button	ボタン
void PressVirtualPad(int pad, PadButton button);

//@}
//===========================================================================
//!	@name	システム関数
//===========================================================================
//@{

//! 初期化
void InputKeyInit();

//! 更新
int InputKeyUpdate();

//! 終了
void InputKeyExit();

//@}
//===========================================================================
//!	@name	入力関連関数
//===========================================================================
//@{

//! 指定キーの1回だけ押下検証
//! @param	[in]	keyID	キー種別
//! @retval true	引数に指定されたキーが押された
//! @retval false	引数に指定されたキーが押されていない
bool IsKeyOn(int keyID);

//! 指定キーが押されていない検証
//! @param	[in]	keyID	キー種別
//! @retval true	引数に指定されたキーが離されている
//! @retval false	引数に指定されたキーが押されている
bool IsKeyRelease(int keyID);

//! 指定キーの長押し検証
//! @param	[in]	keyID	キー種別
//! @param  [in]    frame   指定フレーム以上押されている[Default=2]
//! @retval true	引数に指定されたキーが長押し（指定フレーム以上）されている
//! @retval false	引数に指定されたキーが押されていない（押されているフレーム数が指定数未満）
bool IsKeyRepeat(int keyID, u32 frame = 2);

//! 指定キーの長押し検証
//! @param	[in]	keyID	キー種別
//! @retval true	引数に指定されたキーが押しされている
//! @retval false	引数に指定されたキーが押されていない
bool IsKey(int keyID);

//---------------------------------------------------------------------------
// Windowsポンプに合わせた命名
//---------------------------------------------------------------------------

//! 指定キーの1回だけ押下検証
//! @param	[in]	keyID	キー種別
//! @retval true	引数に指定されたキーが押された
//! @retval false	引数に指定されたキーが押されていない
bool IsKeyDown(int keyID);

//! 指定キーが押されていない検証
//! @param	[in]	keyID	キー種別
//! @retval true	引数に指定されたキーが離されている
//! @retval false	引数に指定されたキーが押されている
bool IsKeyUp(int keyID);

//@}
}    // namespace Input

using namespace Input;
