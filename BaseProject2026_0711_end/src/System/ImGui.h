#pragma once

#define IMGUI_DEFINE_MATH_OPERATORS

// ImGui
#include <imgui/misc/single_file/imgui_single_file.h>
#include <imgui/misc/cpp/imgui_stdlib.h>

// implot
#include <implot/implot.h>

//	初期化
void ImGuiInit(bool use_keyboard = false);
//	更新
void ImGuiUpdate();

//	描画
void ImGuiDraw();

//	終了
void ImGuiExit();

// Stage4 E1 big fonts for game HUD UI (48px HUD / 256px title, ASCII glyphs)
ImFont* GetUIFontHud();
ImFont* GetUIFontTitle();

// Stage4 E1: background draw list vertices live in MAIN VIEWPORT coordinates
// (= screen coords when ImGuiConfigFlags_ViewportsEnable is set, which this
// project uses). Client-relative pixels must be offset by this origin.
// Returns (0,0) in single-viewport mode, so the offset is always correct.
inline ImVec2 ImGuiViewportOrigin()
{
    const ImGuiViewport* mv = ImGui::GetMainViewport();
    return ImVec2(mv->Pos.x, mv->Pos.y);
}

// Destroyが早くリーク情報が出せないため、WindowをDestroyを遅らせる
bool IsProcEnd();
