//---------------------------------------------------------------------------
//!	@file	PoyPoy_UIDraw.h
//! @brief	画面UIの描画補助
//---------------------------------------------------------------------------
#pragma once

namespace PoyPoy::UIDraw {

//! @brief 画面UIの描画補助。全体を魔法の道具のような、金と紫の見た目にそろえる。座標と大きさは1280x720基準で渡す(実際の画面サイズへは中で換算する)。
//!        ImGui経路とDxLib経路(--ui-backend)のどちらでも同じ見た目になるように描く。

//! @brief プレイヤーの色の取得
//! @param index 枠の番号(0=1P)
u32 PlayerColor(size_t index);

//! @brief モデルの色(リニアの値)を画面UIの色に直す
//! @param linear 色(0.0～1.0)
u32 FromLinear(const float3& linear);

//! @brief 文字を描く(英数字とかな。漢字は ImGui.cpp の g_hud_kanji にある字だけ)
//! @param x,y   左上
//! @param size  文字の高さ
//! @param color GetColor() の色
//! @param text  文字列
void Text(float x, float y, float size, u32 color, const std::string& text);

//! @brief 文字を横方向の中央揃えで描く(ASCIIのみ)
void TextCenter(float center_x, float y, float size, u32 color, const std::string& text);

//! @brief 文字を、光と影を付けて横方向の中央揃えで描く(見出しなど、目立たせたい文字用)
void TextCenterShadow(float center_x, float y, float size, u32 color, const std::string& text);

//! @brief 文字を右揃えで描く(ASCIIのみ)
void TextRight(float right_x, float y, float size, u32 color, const std::string& text);

//! @brief 2つの色を混ぜる
//! @param rate 0.0でa、1.0でb
u32 Mix(u32 a, u32 b, float rate);

//! @brief 塗りつぶした角丸の四角を描く
//! @param alpha 濃さ(0.0～1.0)
void Box(float x, float y, float w, float h, u32 color, float alpha = 1.0f);

//! @brief 画面共通の枠を描く(まわりの光、紫から紺へ移る地、色の枠線と金の飾り)
//! @param accent まわりの光と枠線の色
void Panel(float x, float y, float w, float h, u32 accent);

//! @brief メニューの項目を描く
//! @param selected 選んでいる項目か(明るい地で目立たせる)
void MenuItem(float center_x, float y, float w, float h, const std::string& text, bool selected);

//! @brief 画面全体を暗くする
//! @param alpha 暗さ(0.0～1.0)
void Dim(float alpha);

//! @brief 頭上などに出す、下を指す三角の付いた札を描く
//! @param x,y 三角の先
void Tag(float x, float y, float size, u32 color, const std::string& text);

//! @brief 角丸の枠線を描く
void Frame(float x, float y, float w, float h, u32 color);

//! @brief 横長のゲージを描く
//! @param rate 0.0～1.0
void Bar(float x, float y, float w, float h, float rate, u32 color, u32 back_color);

//! @brief これから描く物を、ほかの全部のUIより手前に出すか(ImGui経路だけ。使い終わったらfalseに戻す)
void SetFront(bool front);

//! @brief 画面の外側から中央へ向けて、魔法陣で画面を閉じる(ImGui経路だけ)
//! @param rate     閉じている割合(0.0で全部見える、1.0で全部隠れる)
//! @param time     魔法陣と星を動かす時間(秒)
//! @param progress 中央の魔法陣のまわりに出す、読み込みの輪の割合(0.0なら出さない)
void Shutter(float rate, float time, float progress = 0.0f);

//! @brief 画面全体に、夜空のような背景を描く
void Backdrop();

//! @brief ゆっくり回る魔法陣を描く
//! @param x,y   中心
//! @param alpha 濃さ(0.0～1.0)
//! @param speed 回る速さ(ラジアン/秒)
void MagicCircle(float x, float y, float radius, u32 color, float alpha, float speed = 0.4f);

//! @brief 狙っている相手に重ねるカーソルを描く(回る輪と、中心を指す4つの矢じり)
//! @param x,y 中心
void LockOn(float x, float y, float radius, u32 color);

//! @brief 範囲の中で、星のきらめきを次々に光らせる
//! @param count 同時に光る数
void Sparkles(float x, float y, float w, float h, int count, u32 color);

//! @brief 緑の丸の中にチェックを描く(決定した印)
//! @param x,y 中心
void Check(float x, float y, float radius);

//! @brief ひし形の宝石を描く
//! @param x,y  中心
//! @param size 中心から角までの長さ
//! @param lit  光っているか(falseなら空の台座だけ)
void Gem(float x, float y, float size, u32 color, bool lit);

//! @brief フードをかぶった魔法使いの紋章を描く(キャラクターの顔の代わり)
//! @param x,y     左上
//! @param retired 倒れているか
void Emblem(float x, float y, float size, u32 color, bool retired);

//! @brief 結晶でできたハートを描く
//! @param x,y  左上
//! @param size 幅
//! @param rate 左から何割までを描くか(0.0～1.0)
void Heart(float x, float y, float size, u32 color, float rate = 1.0f);

//! @brief ハートの角に、ときどき光を走らせる
void HeartGlint(float x, float y, float size);

//! @brief 地面に置いた円形の目印を描く(物の陰でも見えるよう手前に描く)
//! @param center 円の中心(ワールド座標)
//! @param radius 半径(ワールド座標での長さ)
//! @param color  GetColor() の色
void GroundMark(const float3& center, float radius, u32 color);

//! @brief 道筋に沿った矢印を描く(物の陰でも見えるよう手前に描く)
//! @param path  道筋の点(ワールド座標。最後の点が矢印の先端)
//! @param color GetColor() の色
//! @param bold  太くはっきり描くか(falseなら邪魔にならないよう細く薄く描く)
void ArrowPath(const std::vector<float3>& path, u32 color, bool bold = false);

//! @brief ワールド座標を1280x720基準の画面座標に変換する(現在のカメラを使う)
//! @param world ワールド座標
//! @param x,y   [out] 画面座標
//! @return カメラの前にあり変換できたならtrue
bool WorldToScreen(const float3& world, float* x, float* y);

}    // namespace PoyPoy::UIDraw
