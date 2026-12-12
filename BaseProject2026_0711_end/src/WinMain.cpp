#include "WinMain.h"
#include "Game/GameInstance.h"
#include <System/SystemMain.h>
#include <System/Utils/IniFileLib.h>
#include <System/Utils/DxCoexistLayer.h>
#include <cwchar>

// Assimp FBX読み込みの自己診断 (System/Utils/AssimpProbe.cpp)
void RunAssimpProbe();

// オフスクリーンD3D11描画自己診断 (System/Utils/RenderProbe.cpp)
void RunDx11RenderProbe();

// スキニング+アニメーション自己診断 (System/Utils/RenderProbe.cpp)
void RunDx11SkinProbe();

// パーティクルシステム自己診断 (System/Utils/RenderProbe.cpp)
void RunParticleProbe();

// テクスチャパイプライン自己診断 (System/Utils/RenderProbe.cpp)
void RunTextureProbe();

// PBRマテリアル自己診断 (System/Utils/RenderProbe.cpp)
void RunPbrProbe();

// DX11スワップチェイン+Present煙-test (System/Utils/RenderProbe.cpp)
void RunSwapchainProbe();

// Jolt衝突経路headless smoke-test (System/Utils/JoltProbe.cpp)
void RunJoltProbe();

// Dear ImGui offscreen描画 smoke-test (System/Utils/ImGuiProbe.cpp)
void RunImGuiProbe();

// DX11ライブ描画ループdemo (System/Utils/RenderProbe.cpp)
void RunDx11Loop();

// DX11ライブ実モデル描画ループ (System/Utils/RenderProbe.cpp)
void RunDx11ModelLoop();

// 再利用DX11Rendererコア検証 (System/Utils/RenderProbe.cpp)
void RunRendererProbe();

// DX11ゲームシーンライブループ (System/Utils/RenderProbe.cpp)
void RunDx11GameScene();

// DX11最小隔離オフスクリーン描画 (System/Utils/RenderProbe.cpp)
void RunDx11Isolate();

s32 WINDOW_W = 1280;
s32 WINDOW_H = 720;

//---------------------------------------------------------------------------
//! アプリケーションエントリーポイント
//---------------------------------------------------------------------------
int WINAPI WinMain(_In_ [[maybe_unused]] HINSTANCE     hInstance,
                   _In_opt_ [[maybe_unused]] HINSTANCE hPrevInstance,
                   _In_ [[maybe_unused]] LPSTR         lpCmdLine,
                   _In_ [[maybe_unused]] int           nShowCmd)
{
    // Assimp読み込みの自己診断 (--assimp-probe) — 通常フローには入らない
    if(GetCommandLineW() != nullptr && wcsstr(GetCommandLineW(), L"--assimp-probe") != nullptr) {
        RunAssimpProbe();
        return 0;
    }

    // オフスクリーンD3D11描画自己診断 (--dx11-render-probe) — 通常フローには入らない
    if(GetCommandLineW() != nullptr && wcsstr(GetCommandLineW(), L"--dx11-render-probe") != nullptr) {
        RunDx11RenderProbe();
        return 0;
    }

    // スキニング+アニメーション自己診断 (--dx11-skin-probe) — 通常フローには入らない
    if(GetCommandLineW() != nullptr && wcsstr(GetCommandLineW(), L"--dx11-skin-probe") != nullptr) {
        RunDx11SkinProbe();
        return 0;
    }

    // パーティクルシステム自己診断 (--particle-probe) — 通常フローには入らない
    if(GetCommandLineW() != nullptr && wcsstr(GetCommandLineW(), L"--particle-probe") != nullptr) {
        RunParticleProbe();
        return 0;
    }

    // テクスチャパイプライン自己診断 (--texture-probe) — 通常フローには入らない
    if(GetCommandLineW() != nullptr && wcsstr(GetCommandLineW(), L"--texture-probe") != nullptr) {
        RunTextureProbe();
        return 0;
    }

    // PBRマテリアル自己診断 (--pbr-probe) — 通常フローには入らない
    if(GetCommandLineW() != nullptr && wcsstr(GetCommandLineW(), L"--pbr-probe") != nullptr) {
        RunPbrProbe();
        return 0;
    }

    // DX11スワップチェイン+Present煙-test (--swapchain-probe) — 通常フローには入らない
    if(GetCommandLineW() != nullptr && wcsstr(GetCommandLineW(), L"--swapchain-probe") != nullptr) {
        RunSwapchainProbe();
        return 0;
    }

    // Jolt衝突経路headless smoke-test (--jolt-probe) — 通常フローには入らない
    if(GetCommandLineW() != nullptr && wcsstr(GetCommandLineW(), L"--jolt-probe") != nullptr) {
        RunJoltProbe();
        return 0;
    }

    // Dear ImGui offscreen描画 smoke-test (--imgui-probe) — 通常フローには入らない
    if(GetCommandLineW() != nullptr && wcsstr(GetCommandLineW(), L"--imgui-probe") != nullptr) {
        RunImGuiProbe();
        return 0;
    }

    // DX11ライブ描画ループdemo (--dx11-loop) — 通常フローには入らない
    if(GetCommandLineW() != nullptr && wcsstr(GetCommandLineW(), L"--dx11-loop") != nullptr) {
        RunDx11Loop();
        return 0;
    }

    // DX11ライブ実モデル描画ループ (--dx11-model-loop) — 通常フローには入らない
    if(GetCommandLineW() != nullptr && wcsstr(GetCommandLineW(), L"--dx11-model-loop") != nullptr) {
        RunDx11ModelLoop();
        return 0;
    }

    // 再利用DX11Rendererコア検証 (--renderer-probe) — 通常フローには入らない
    if(GetCommandLineW() != nullptr && wcsstr(GetCommandLineW(), L"--renderer-probe") != nullptr) {
        RunRendererProbe();
        return 0;
    }

    // DX11ゲームシーンライブ (--dx11-game) — 実ゲームアセットで統合検証 / 通常フローには入らない
    if(GetCommandLineW() != nullptr && wcsstr(GetCommandLineW(), L"--dx11-game") != nullptr) {
        RunDx11GameScene();
        return 0;
    }

    // DX11最小隔離オフスクリーン (--dx11-isolate) — 通常フローには入らない
    if(GetCommandLineW() != nullptr && wcsstr(GetCommandLineW(), L"--dx11-isolate") != nullptr) {
        RunDx11Isolate();
        return 0;
    }

    // 高DPI対応
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    SetOutApplicationLogValidFlag(FALSE);

    // Game.iniから読み込む
    IniFileLib   ini("Game.ini");
    bool         is_fullscreen     = ini.GetBool("System", "FullScreen");
    const float2 screen_size       = ini.GetFloat2("System", "ScreenSize", {WINDOW_W, WINDOW_H});
    const auto   title_name        = ini.GetString("System", "Title", "BaseProject2026");
    const bool   use_keyboard      = ini.GetBool("System", "GUIUseKeyboard", false);
    const int    use_device_number = ini.GetInt("System", "DeviceNumber", 0);
    const bool   use_utf8_mode     = ini.GetBool("DxLib", "UseUTF8", false);

    if(use_utf8_mode)
        SetUseCharCodeFormat(DX_CHARCODEFORMAT_UTF8);

    // USE GPU
    DxLib::SetUseDirect3D11AdapterIndex(use_device_number);

    WINDOW_W = static_cast<int>(screen_size.x);
    WINDOW_H = static_cast<int>(screen_size.y);

    SetGraphMode(WINDOW_W, WINDOW_H, 32);

    if(ini.GetBool("System", "CheckFullScreen")) {
        int result = MessageBox(NULL,
                                TEXT("フルスクリーンモードで起動しますか？\n「いいえ」を選ぶとウィンドウモードになります。"),
                                TEXT("起動モード選択"),
                                MB_YESNO | MB_ICONQUESTION);
        if(result == IDYES) {
            is_fullscreen = true;
        }
    }

    // ウィンドウモード / フルスクリーンモード 切り替え
    ChangeWindowMode(!is_fullscreen);

    if(!is_fullscreen) {
        // 高DPI対応のための自動リサイズを抑制するために手動でウィンドウサイズを指定。
        // 但し、フルスクリーンモードでこれを実行すると描画範囲が壊れるためウィンドウモード時のみ実行
        SetWindowSize(WINDOW_W, WINDOW_H);
    }

    SetBackgroundColor(0, 0, 0);
    SetMainWindowText(title_name.c_str());
    SetAlwaysRunFlag(true);    // ウィンドウメッセージを常に実行

    // DirectX11を使用するようにする(DxLib_Init関数前) - Effekseer対応
    SetUseDirect3DVersion(DX_DIRECT3D_11);

    // デプスバッファの精度向上
    SetZBufferBitDepth(32);

    // 非同期読み込み処理を行うスレッドの数を設定
    SetASyncLoadThreadNum(4);

    // フルサイズの時はウインドウ枠を出さない
    int width  = GetSystemMetrics(SM_CXSCREEN);
    int height = GetSystemMetrics(SM_CYSCREEN);
    SetUseBorderlessWindowFlag(FALSE);
    if(width == screen_size.x && height == screen_size.y)
        SetUseBorderlessWindowFlag(TRUE);

    if(DxLib_Init() == -1) {
        return -1;
    }

    if(!is_fullscreen)    // GPU位置固定するため、初期化後行う必要がある
    {
        if(ini.GetBool("System", "GUIEditor")) {
            RECT   rect{};
            float2 ofs = {0, 0};
            GetWindowClientRect(&rect);
            int screen_width  = GetSystemMetrics(SM_CXSCREEN);
            int screen_height = GetSystemMetrics(SM_CYSCREEN);
            if(rect.left > screen_width) {
                ofs.x = (float)screen_width;
            }
            if(rect.top > screen_height) {
                ofs.y = (float)screen_height;
            }
            int pos_x = std::max((screen_width - (WINDOW_W + 400)) / 2 + (int)ofs.x, 0);
            int pos_y = std::max((screen_height - (WINDOW_H + 200)) / 2 + (int)ofs.y, 0);
            SetWindowPosition(pos_x, pos_y);
        }
    }

    // Effekseerの初期化
    if(Effekseer_Init(8000) == -1) {
        DxLib_End();
        return -1;
    }

    // Effekseer対応
    SetChangeScreenModeGraphicsSystemResetFlag(FALSE);
    Effekseer_SetGraphicsDeviceLostCallbackFunctions();

    SetDrawScreen(DX_SCREEN_BACK);
    SetTransColor(255, 0, 255);
    srand(GetNowCount() % RAND_MAX);
    SRand(GetNowCount() % RAND_MAX);

    SetCameraNearFar(1.0f, 150.0f);
    SetupCamera_Perspective(D2R(45.0f));

    //----------------------------------------------------------
    // 初期化処理
    //----------------------------------------------------------
    InputKeyInit();
    InputPadInit();
    InputMouseInit();
    RenderInit();    // Render初期化
    SystemInit();
    GameInit();
    ImGuiInit(use_keyboard);
    SetUseZBuffer3D(TRUE);
    SetWriteZBuffer3D(TRUE);

    // Stage4 E0 coexistence experiment (--dx11-coexist). Draws a GameRender
    // crystal + particles from the DrawEffekseer3D() hook on the DxLib device.
    // Inert when the flag is absent; failure logs to coexist_status.txt only.
    if(GetCommandLineW() != nullptr && wcsstr(GetCommandLineW(), L"--dx11-coexist") != nullptr) {
        DxCoexistLayer::Init();
    }

    //----------------------------------------------------------
    // メインループ
    //----------------------------------------------------------
    while(ProcessMessage() == 0 && CheckHitKey(KEY_INPUT_ESCAPE) == 0 && !IsProcEnd()) {
        // 1フレームの開始
        SystemBeginFrame();

        // 描画先の設定と画面クリア
        SetRenderTarget(GetBackBuffer(), GetDepthStencil());
        ClearColor(GetBackBuffer(), float4(0.5, 0.5f, 0.5f, 0.0f));
        ClearDepth(GetDepthStencil(), 1.0f);

        clsDx();

        InputKeyUpdate();
        InputPadUpdate();
        InputMouseUpdate();
        ImGuiUpdate();

        Shader::updateFileWatcher();    // ファイル監視を更新

        // ---------------
        // 更新処理
        // ---------------

        GameUpdate();
        SystemUpdate();
        Effekseer_Sync3DSetting();
        UpdateEffekseer3D();

        // ---------------
        // 描画処理
        // ---------------
        GameDraw();
        SystemDraw();
        DrawEffekseer3D();
        ImGuiDraw();

        // 1フレームの終了
        SystemEndFrame();

        // ---------------
        // 画面更新
        // ---------------
        ScreenFlip();
    }

    //----------------------------------------------------------
    // 終了処理
    //----------------------------------------------------------
    DxCoexistLayer::Shutdown();    // E0 layer (inert when not initialized)
    ImGuiExit();
    InputKeyExit();
    InputPadExit();
    InputMouseExit();
    GameExit();
    SystemExit();
    RenderExit();    // Render終了

    Effkseer_End();
    WaitHandleASyncLoadAll();    // 非同期ロード中のハンドルを全て待つ
    DxLib_End();

    return 0;
}
