// Config.h : エンジン全体の既定値 (マジックナンバーの集約)
#pragma once

#include "Core/Types.h"

namespace Config {

    // ウィンドウ
    constexpr s32   kWindowWidth    = 1280;
    constexpr s32   kWindowHeight   = 720;
    inline const wchar_t* kWindowTitle  = L"CustomEngine";

    // Direct3D バッファ設定
    constexpr u32   kMSAASampleCount        = 1;   // 1 = MSAA なし
    constexpr f32   kClearRed               = 0.10f;
    constexpr f32   kClearGreen             = 0.12f;
    constexpr f32   kClearBlue              = 0.16f;
    constexpr f32   kClearAlpha             = 1.00f;
    constexpr f32   kClearDepth             = 1.00f;

    // カメラ既定値
    constexpr f32   kDefaultFovYDeg         = 45.0f;
    constexpr f32   kDefaultNear            = 0.10f;
    constexpr f32   kDefaultFar             = 1000.0f;

    // パス
    inline const char* kShadersPath     = "shaders";
    inline const char* kBasicShaderFile = "Basic.hlsl";
    inline const char* kLogFile         = "Log.txt";

} // namespace Config
