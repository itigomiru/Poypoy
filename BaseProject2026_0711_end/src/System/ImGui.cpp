#include <imgui/backends/imgui_impl_win32.h>
#include <imgui/backends/imgui_impl_dx9.h>
#include <imgui/backends/imgui_impl_dx11.h>
#include <imgui/backends/imgui_impl_win32.h>

#include <shlobj.h>

// ImGui実装部
#define IMGUI_IMPLEMENTATION
#include <imgui/misc/single_file/imgui_single_file.h>
#include <imgui/misc/cpp/imgui_stdlib.h>

// メッセージハンドラ (imgui_impl_win32.cpp)
extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam);

namespace {

//===========================================================================
// ImGuiバックエンドインターフェイス
//===========================================================================
class IBackend
{
public:
    IBackend()          = default;
    virtual ~IBackend() = default;

    //! 初期化
    virtual bool initialize() = 0;

    //! フレーム開始
    virtual void newFrame() = 0;

    //! 描画
    virtual void renderDrawData(ImDrawData* draw_data) = 0;

    //! 終了
    virtual void shutdown() = 0;
};

//===========================================================================
// ImGui DirectX9バックエンド
//===========================================================================
class BackendDX9 : public IBackend
{
    //! 初期化
    virtual bool initialize() override
    {
        auto d3d_device = static_cast<IDirect3DDevice9*>(const_cast<void*>(GetUseDirect3DDevice9()));
        return ImGui_ImplDX9_Init(d3d_device);
    }

    //! フレーム開始
    virtual void newFrame() override { ImGui_ImplDX9_NewFrame(); }

    //! 描画
    virtual void renderDrawData(ImDrawData* draw_data) override { ImGui_ImplDX9_RenderDrawData(draw_data); }

    //! 終了
    virtual void shutdown() override { ImGui_ImplDX9_Shutdown(); }
};

//===========================================================================
// ImGui DirectX11バックエンド
//===========================================================================
class BackendDX11 : public IBackend
{
    //! 初期化
    virtual bool initialize() override
    {
        auto d3d_device  = static_cast<ID3D11Device*>(const_cast<void*>(GetUseDirect3D11Device()));
        auto d3d_context = static_cast<ID3D11DeviceContext*>(const_cast<void*>(GetUseDirect3D11DeviceContext()));
        return ImGui_ImplDX11_Init(d3d_device, d3d_context);
    }

    //! フレーム開始
    virtual void newFrame() override { ImGui_ImplDX11_NewFrame(); }

    //! 描画
    virtual void renderDrawData(ImDrawData* draw_data) override { ImGui_ImplDX11_RenderDrawData(draw_data); }

    //! 終了
    virtual void shutdown() override { ImGui_ImplDX11_Shutdown(); }
};

//! レンダリングバックエンド
std::unique_ptr<IBackend> backend_;

    bool process_end = false;

    // Stage4 E1 large fonts for game HUD/Title UI (ASCII glyphs only)
    ImFont* g_font_hud   = nullptr;    // 64px
    ImFont* g_font_title = nullptr;    // 512px

}    // namespace

//! @brief DestroyWindowから処理終了フラグ
//! @return 処理終了している
bool IsProcEnd()
{
    return process_end;
}

//---------------------------------------------------------------------------------
//!	初期化
//---------------------------------------------------------------------------------
void ImGuiInit(bool use_keyboard)
{
    IMGUI_CHECKVERSION();

    ImGui::CreateContext();
    ImPlot::CreateContext();

    ImGuiIO& io = ImGui::GetIO();
    if(use_keyboard)
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;    // キーボード操作

    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;      // ドッキングウィンドウ
    io.ConfigFlags |= ImGuiConfigFlags_ViewportsEnable;    // マルチウィンドウ

    ImGuiStyle& style = ImGui::GetStyle();
    if(io.ConfigFlags & ImGuiConfigFlags_ViewportsEnable) {
        // マルチウィンドウの場合
        style.WindowRounding              = 0.0f;    // ウィンドウの角を丸くしない
        style.Colors[ImGuiCol_WindowBg].w = 1.0f;    // 半透明にしない
    }
    style.PopupRounding = 4.0f;    // ポップアップウィンドウの角を丸くする
    style.FrameRounding = 4.0f;    // 操作UIの縁を丸くする

    // DPI対応
    ImGui_ImplWin32_EnableDpiAwareness();
    io.ConfigFlags |= ImGuiConfigFlags_DpiEnableScaleViewports;
    io.ConfigFlags |= ImGuiConfigFlags_DpiEnableScaleFonts;

    //----------------------------------------------------------
    // 日本語フォント対応
    //----------------------------------------------------------
    ImFontConfig config;
    config.MergeMode = true;

    // フォントパスを取得
    {
        CHAR font_path[MAX_PATH]{};
        SHGetSpecialFolderPath(nullptr, font_path, CSIDL_FONTS, 0);

        // 日本語 Japanese
        auto font_path_consolas = std::string(font_path) + "/consola.ttf";
        auto font_path_meiryo   = std::string(font_path) + "/meiryo.ttc";
        io.Fonts->AddFontFromFileTTF(font_path_consolas.c_str(), 12.0f, nullptr, io.Fonts->GetGlyphRangesDefault());
        io.Fonts->AddFontFromFileTTF(font_path_meiryo.c_str(), 16.0f, &config, io.Fonts->GetGlyphRangesJapanese());

        // Stage4 E1: big fonts for game HUD/Title. The vendored imgui atlas is a SINGLE
        // texture (max ~4096x2048, pre multi-page); overflow silently drops glyph baking
        // and mis-renders text, so sizes/glyph-ranges are kept within budget
        // (old fonts ~3.0M + 48px ASCII ~0.4M + 256px title set ~2.2M px < 8.4M).
        // Classic serif face for the game screens; falls back when it is not installed.
        auto font_path_game = std::string(font_path) + "/palab.ttf";
        if(GetFileAttributesA(font_path_game.c_str()) == INVALID_FILE_ATTRIBUTES)
            font_path_game = font_path_meiryo;
        g_font_hud = io.Fonts->AddFontFromFileTTF(font_path_game.c_str(), 48.0f, nullptr, io.Fonts->GetGlyphRangesDefault());

        // Japanese glyphs for short HUD texts: all kana, plus only the kanji listed here
        // (the full kanji set does not fit in the atlas at this size). Add new kanji to this list.
        static const char* const  g_hud_kanji = u8"速飛着弾大爆発近相手追真上落";
        static ImVector<ImWchar>  g_hud_ranges;
        static const ImWchar      kana[] = {0x3000, 0x30FF, 0};
        ImFontGlyphRangesBuilder  builder;
        builder.AddRanges(kana);
        builder.AddText(g_hud_kanji);
        builder.BuildRanges(&g_hud_ranges);
        auto font_path_kanji = std::string(font_path) + "/meiryob.ttc";
        if(GetFileAttributesA(font_path_kanji.c_str()) == INVALID_FILE_ATTRIBUTES)
            font_path_kanji = font_path_meiryo;
        io.Fonts->AddFontFromFileTTF(font_path_kanji.c_str(), 48.0f, &config, g_hud_ranges.Data);

        // Big title font: only the exact glyphs used by the big-screen texts
        // ("PoyPoy", "GameOver", "3" "2" "1" "GO!", "K.O.!", "TIME UP!", "1P WINS!", "DRAW!", plus space). Keep this list in sync with those strings.
        static const ImWchar g_title_ranges[] = {
            0x0020, 0x0021, 0x002E, 0x002E,
            0x0031, 0x0034, 0x0041, 0x0041,
            0x0044, 0x0045, 0x0047, 0x0047,
            0x0049, 0x0049, 0x004B, 0x004B,
            0x004D, 0x0050, 0x0052, 0x0055,
            0x0057, 0x0057,
            0x0061, 0x0061, 0x0065, 0x0065,
            0x006D, 0x006D, 0x006F, 0x006F,
            0x0072, 0x0072, 0x0076, 0x0076,
            0x0079, 0x0079,
            0x0000, 0x0000 };
        g_font_title = io.Fonts->AddFontFromFileTTF(font_path_game.c_str(), 256.0f, nullptr, g_title_ranges);

        // 中国簡体字 Chinese
        //auto font_path_consolas = std::string(font_path) + "/consola.ttf";
        //auto font_path_yahei   = std::string(font_path) + "/msyh.ttc";
        //io.Fonts->AddFontFromFileTTF(font_path_consolas.c_str(), 12.0f, nullptr, io.Fonts->GetGlyphRangesDefault());
        //io.Fonts->AddFontFromFileTTF(font_path_yahei.c_str(), 16.0f, &config, io.Fonts->GetGlyphRangesChineseSimplifiedCommon());

        // 中国繁体字
        //auto font_path_consolas = std::string(font_path) + "/consola.ttf";
        //auto font_path_yahei   = std::string(font_path) + "/msyh.ttc";
        //io.Fonts->AddFontFromFileTTF(font_path_consolas.c_str(), 12.0f, nullptr, io.Fonts->GetGlyphRangesDefault());
        //io.Fonts->AddFontFromFileTTF(font_path_yahei.c_str(), 16.0f, &config, io.Fonts->GetGlyphRangesChineseFull());

        // ロシア語 Russian
        //auto font_path_tahoma = std::string(font_path) + "/tahomabd.ttf";
        //auto font_path_tahoma = std::string(font_path) + "/tahoma.ttf";
        //io.Fonts->AddFontFromFileTTF(font_path_tahoma.c_str(), 12.0f, nullptr, io.Fonts->GetGlyphRangesCyrillic());

        // ベトナム語 Vietnamese
        //auto font_path_tahoma = std::string(font_path) + "/tahomabd.ttf";
        //auto font_path_tahoma = std::string(font_path) + "/tahoma.ttf";
        //io.Fonts->AddFontFromFileTTF(font_path_tahoma.c_str(), 12.0f, nullptr, io.Fonts->GetGlyphRangesVietnamese());

        // タイ語 Thai
        //auto font_path_tahoma = std::string(font_path) + "/tahomabd.ttf";
        //auto font_path_tahoma = std::string(font_path) + "/tahoma.ttf";
        //io.Fonts->AddFontFromFileTTF(font_path_tahoma.c_str(), 12.0f, nullptr, io.Fonts->GetGlyphRangesThai());
    }

    //----------------------------------------------------------
    // DxLibカスタムのウィンドウプロシージャ
    //----------------------------------------------------------
    DxLib::SetHookWinProc([](HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) -> LRESULT /*CALLBACK*/
                          {
                              switch(message) {
                              case WM_CLOSE:
                                  process_end = true;
                                  DxLib::SetUseHookWinProcReturnValue(TRUE);
                                  return 0;

                              default:
                                  // DxLibとImGuiのウィンドウプロシージャを両立させる
                                  DxLib::SetUseHookWinProcReturnValue(FALSE);
                                  return ImGui_ImplWin32_WndProcHandler(hwnd, message, wparam, lparam);
                              }
                          });

    //----------------------------------------------------------
    // プラットフォームとレンダラのバックエンドを初期化
    //----------------------------------------------------------
    ImGui_ImplWin32_Init(DxLib::GetMainWindowHandle());

    // DxLibのD3Dバージョンによってバックエンドを選択
    switch(DxLib::GetUseDirect3DVersion()) {
    case DX_DIRECT3D_9:
    case DX_DIRECT3D_9EX:
        backend_ = std::make_unique<BackendDX9>();
        break;
    case DX_DIRECT3D_11:
        backend_ = std::make_unique<BackendDX11>();
        break;
    case DX_DIRECT3D_NONE:
    default:
        throw std::exception("Can't get DxLib Direct3D Version");
    }
    // 初期化
    backend_->initialize();
}

//---------------------------------------------------------------------------------
//!	更新
//---------------------------------------------------------------------------------
void ImGuiUpdate()
{
    // フレーム開始
    backend_->newFrame();

    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();

    //----------------------------------------------------------
    // ImGuiサンプルデモ
    //----------------------------------------------------------
    if constexpr(false) {
        // 英語文字列以外はUTF-8で文字列を渡す必要がある
        ImGui::Begin(u8"テスト");
        ImGui::Text(u8"文字表示テスト");
        ImGui::End();
        // デモウィンドウ
        ImGui::ShowDemoWindow();
    }

    //----------------------------------------------------------
    // implotサンプルデモ
    //----------------------------------------------------------
    if constexpr(false) {
        ImPlot::ShowDemoWindow();
    }
}

//---------------------------------------------------------------------------------
//!	描画
//---------------------------------------------------------------------------------
void ImGuiDraw()
{
    // フレーム終了
    ImGui::EndFrame();

    // 描画データー生成
    ImGui::Render();

    // 描画
    backend_->renderDrawData(ImGui::GetDrawData());

    // Windowsの場合の追加の描画関数
    if(ImGui::GetIO().ConfigFlags & ImGuiConfigFlags_ViewportsEnable) {
        ImGui::UpdatePlatformWindows();
        ImGui::RenderPlatformWindowsDefault();
    }

    // 外部ライブラリの描画APIを呼んだ後にDxLibの関数を呼ぶ前に実行する必要あり
    RefreshDxLibDirect3DSetting();
}

//---------------------------------------------------------------------------------
//!	終了
//---------------------------------------------------------------------------------
//-----------------------------------------------------------------------------
//! Stage4 E1 accessors: big fonts for game HUD UI (may be null until first
//! NewFrame builds the atlas; callers pass them to AddText which falls back
//! to the default font when null)
//-----------------------------------------------------------------------------
ImFont* GetUIFontHud()
{
    return g_font_hud;
}

ImFont* GetUIFontTitle()
{
    return g_font_title;
}

void ImGuiExit()
{
    // 終了
    backend_->shutdown();
    backend_.reset();

    ImPlot::DestroyContext();
    ImGui::DestroyContext();
}
