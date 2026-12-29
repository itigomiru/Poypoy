//---------------------------------------------------------------------------
//!	@file	PoyPoy_UIDraw.h
//! @brief	画面UIの描画補助
//---------------------------------------------------------------------------
#pragma once

namespace PoyPoy::UIDraw {

//! @brief 画面UIの描画補助。座標と大きさは1280x720基準で渡す(実際の画面サイズへは中で換算する)。
//!        ImGui経路とDxLib経路(--ui-backend)のどちらでも同じ見た目になるように描く。

//! @brief 文字を描く(ASCIIのみ)
//! @param x,y   左上
//! @param size  文字の高さ
//! @param color GetColor() の色
//! @param text  文字列
void Text(float x, float y, float size, u32 color, const std::string& text);

//! @brief 文字を横方向の中央揃えで描く(ASCIIのみ)
void TextCenter(float center_x, float y, float size, u32 color, const std::string& text);

//! @brief 塗りつぶした角丸の四角を描く
void Box(float x, float y, float w, float h, u32 color);

//! @brief 角丸の枠線を描く
void Frame(float x, float y, float w, float h, u32 color);

//! @brief 横長のゲージを描く
//! @param rate 0.0～1.0
void Bar(float x, float y, float w, float h, float rate, u32 color, u32 back_color);

//! @brief 地面に置いた円形の目印を描く(物の陰でも見えるよう手前に描く)
//! @param center 円の中心(ワールド座標)
//! @param radius 半径(ワールド座標での長さ)
//! @param color  GetColor() の色
void GroundMark(const float3& center, float radius, u32 color);

//! @brief 道筋に沿った薄い矢印を描く(物の陰でも見えるよう手前に描く)
//! @param path  道筋の点(ワールド座標。最後の点が矢印の先端)
//! @param color GetColor() の色
void ArrowPath(const std::vector<float3>& path, u32 color);

//! @brief ワールド座標を1280x720基準の画面座標に変換する(現在のカメラを使う)
//! @param world ワールド座標
//! @param x,y   [out] 画面座標
//! @return カメラの前にあり変換できたならtrue
bool WorldToScreen(const float3& world, float* x, float* y);

}    // namespace PoyPoy::UIDraw
