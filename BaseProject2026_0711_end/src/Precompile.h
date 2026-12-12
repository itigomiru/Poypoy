// 必ずインクルードされるヘッダーと定義
// ※注意※ このヘッダーが参照されているファイル更新されるとフルビルドになるため
//          更新頻度が高いソースは追加しないこと。
#pragma once

//===========================================================================
// C++ STL
//===========================================================================

#include <cmath>
#include <fstream>
#include <algorithm>

//===========================================================================
// Windows SDK
//===========================================================================
#define NOMINMAX               // min/max マクロを無効化
#define WIN32_LEAN_AND_MEAN    // Win32で利用頻度が低いライブラリを除外して軽量化

// Windows10をサポート
#define WINVER       _WIN32_WINNT_WIN10
#define _WIN32_WINNT _WIN32_WINNT_WIN10

#include <wrl/client.h>    // Microsoft::WRL::ComPtr<T>　

//===========================================================================
// デバッグビルドでも強制最適化ONにするマクロ
//===========================================================================

#if defined(_DEBUG)
    #define OPTIMIZE_DEBUG
#endif

#if defined(_MSC_VER) && defined(OPTIMIZE_DEBUG)

    // デバッグ構成で、このコードセクションを強制的に最適化する。
    #define DEBUG_OPTIMIZE_ON  __pragma(optimize("gt", on));    // 最適化ON
    #define DEBUG_OPTIMIZE_OFF __pragma(optimize("", on));      // 最適化OFF

#else

    #define DEBUG_OPTIMIZE_ON
    #define DEBUG_OPTIMIZE_OFF

#endif

//===========================================================================
// 外部ライブラリ
//===========================================================================

// hlslpp
#include "hlslpp/include/hlsl++.h"
using namespace hlslpp;

// DirectX算術ライブラリ
#include <DirectXMath.h>

// DXライブラリ
#include "DxLib.h"

// Direct3D 11 headers. Previously pulled in transitively by EffekseerForDXLib.h;
// declared explicitly now that Effekseer is removed.
#include <d3d11.h>
#include <dxgi.h>
#include <d3d9.h>    // D3DPERF_BeginEvent/EndEvent (previously pulled in via EffekseerForDXLib.h)
#pragma comment(lib, "d3d9.lib")    // provides D3DPERF_* (was linked via Effekseer libs)

// Effekseer is removed (Stage 1). No-op shims keep existing call sites compiling.
#include "System/Utils/EffekseerStub.h"

#include "System/Typedef.h"
#include "System/TypeInfo.h"

//--------------------------------------------------------------
// 数学定数
//--------------------------------------------------------------
static constexpr f32 PI       = 3.141592653589793f;    //!< 円周率 π
static constexpr f32 TAU      = 2.0f * PI;             //!< 円周率の2倍 τ
static constexpr f32 RadToDeg = 57.29577951f;          //!< Radian→Degree 変換係数
static constexpr f32 DegToRad = 0.017453293f;          //!< Degree→Radian 変換係数

//! Radian→Degree 単位変換
//! @param  [in]    radian  ラジアン値 (弧度法)
//! @return degree値 (度数法)
inline f32 R2D(f32 radian)
{
    return radian * RadToDeg;
}

//! Degree→Radian 単位変換
//! @param  [in]    degree  角度 (度数法)
//! @return radian値 (弧度法)
inline f32 D2R(f32 degree)
{
    return degree * DegToRad;
}

static const u32 BLACK   = GetColor(0, 0, 0);
static const u32 WHITE   = GetColor(255, 255, 255);
static const u32 RED     = GetColor(255, 0, 0);
static const u32 GREEN   = GetColor(0, 255, 0);
static const u32 BLUE    = GetColor(0, 0, 255);
static const u32 YELLOW  = GetColor(255, 255, 0);
static const u32 PINK    = GetColor(255, 0, 255);
static const u32 SKYBLUE = GetColor(0, 255, 255);

// std::stringをstd::wstringへ変換する
std::wstring convertTo(std::string_view string);

// std::wstringをstd::stringへ変換する
std::string convertTo(std::wstring_view wstring);

//===========================================================================
// 実装コード
//===========================================================================
#include "System/VectorMath.h"
#include "System/SystemMain.h"
#include "System/ImGui.h"
#include "System/Cereal.h"
#include "System/Utils/HelperLib.h"
#include "System/Input/InputKey.h"
#include "System/Input/InputPad.h"
#include "System/Input/InputMouse.h"
#include "System/Graphics/Render.h"
#include "System/Graphics/Shader.h"
#include "System/Graphics/Texture.h"
#include "System/Graphics/Model.h"
#include "System/Object.h"
#include "System/Scene.h"
#include "System/Component/Component.h"
#include "System/Component/ComponentTransform.h"
#include "System/Component/ComponentAttachModel.h"
#include "System/Component/ComponentCollision.h"
#include "System/Component/ComponentCollisionBox.h"
#include "System/Component/ComponentCollisionCapsule.h"
#include "System/Component/ComponentCollisionLine.h"
#include "System/Component/ComponentCollisionModel.h"
#include "System/Component/ComponentCollisionSphere.h"
#include "System/Component/ComponentCamera.h"
#include "System/Component/ComponentEffect.h"
#include "System/Component/ComponentFilterFade.h"
#include "System/Component/ComponentModel.h"
#include "System/Component/ComponentObjectController.h"
#include "System/Component/ComponentPhysics.h"
#include "System/Component/ComponentSequencer.h"
#include "System/Component/ComponentSpringArm.h"
#include "System/Component/ComponentTargetTracking.h"
