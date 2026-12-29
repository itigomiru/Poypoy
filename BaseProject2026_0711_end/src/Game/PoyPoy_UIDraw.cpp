//---------------------------------------------------------------------------
//!	@file	PoyPoy_UIDraw.cpp
//! @brief	画面UIの描画補助
//---------------------------------------------------------------------------
#include "PoyPoy_UIDraw.h"
#include <System/Component/ComponentCamera.h>
#include <System/ImGui.h>
#include <System/Utils/UIBackend.h>
#include <limits>

namespace PoyPoy::UIDraw {
namespace {
constexpr float DESIGN_W     = 1280.0f;    //!< 基準の画面幅
constexpr float DESIGN_H     = 720.0f;     //!< 基準の画面高さ
constexpr float ROUND        = 8.0f;       //!< 角丸の半径
constexpr int   MARK_DIVIDE  = 32;         //!< 円形の目印の分割数
constexpr float MARK_LINE    = 3.0f;       //!< 円形の目印の線の太さ
constexpr int   MARK_ALPHA   = 90;         //!< 円形の目印の塗りの濃さ(0～255)
constexpr float ARROW_LINE   = 2.0f;       //!< 矢印の線の太さ
constexpr float ARROW_HEAD   = 12.0f;      //!< 矢じりの長さ
constexpr int   ARROW_ALPHA  = 70;         //!< 矢印の濃さ(0～255。邪魔にならないよう薄くする)
constexpr float DISPLAY_GAMMA = 2.2f;      //!< リニアの色を画面の色に直す指数
constexpr float BOLD_LINE    = 5.0f;       //!< 太い矢印の線の太さ
constexpr float BOLD_HEAD    = 24.0f;      //!< 太い矢印の矢じりの長さ
constexpr int   BOLD_ALPHA   = 190;        //!< 太い矢印の濃さ(0～255)
constexpr float HEART_RADIUS = 0.26f;      //!< ハートの上の丸の半径(幅を1としたときの長さ。下も同じ)
constexpr float HEART_TOP    = 0.28f;      //!< ハートの上の丸の中心の高さ
constexpr float HEART_TIP    = 0.95f;      //!< ハートの下の先の高さ
constexpr float HEART_SIDE_X = 0.064f;     //!< 丸から先へ向かう直線の始まりの、左右の端からの長さ
constexpr float HEART_SIDE_Y = 0.451f;     //!< 丸から先へ向かう直線の始まりの高さ
constexpr float LARGE_TEXT   = 200.0f;     //!< これより大きい文字はタイトル用フォントを使う

float ScaleX()
{
    return WINDOW_W / DESIGN_W;
}
float ScaleY()
{
    return WINDOW_H / DESIGN_H;
}

ImU32 ToImColor(u32 color, int alpha = 255)
{
    int r = 0, g = 0, b = 0;
    GetColor2(color, &r, &g, &b);
    return IM_COL32(r, g, b, alpha);
}

//! 1280x720基準の座標をImGuiの座標へ変換する
ImVec2 ToImPos(float x, float y)
{
    const ImVec2 origin = ImGuiViewportOrigin();
    return ImVec2(x * ScaleX() + origin.x, y * ScaleY() + origin.y);
}

ImFont* FontOf(float px)
{
    return px > LARGE_TEXT ? GetUIFontTitle() : GetUIFontHud();
}

//! 文字列の幅(1280x720基準)
float TextWidth(float size, const std::string& text)
{
    const float px = size * ScaleX();
    if(GetUIBackend() == UIBackend::IMGUI)
        return FontOf(px)->CalcTextSizeA(px, std::numeric_limits<float>::max(), 0.0f, text.c_str()).x / ScaleX();

    SetFontSize(static_cast<int>(px));
    return GetDrawStringWidth(text.c_str(), static_cast<int>(text.size())) / ScaleX();
}

//! DxLib経路で線を描く(1280x720基準)
void DrawLineDxLib(const ImVec2& a, const ImVec2& b, u32 color, float width)
{
    DrawLine(static_cast<int>(a.x * ScaleX()), static_cast<int>(a.y * ScaleY()), static_cast<int>(b.x * ScaleX()), static_cast<int>(b.y * ScaleY()), color,
             static_cast<int>(width * ScaleX()));
}
}    // namespace

u32 PlayerColor(size_t index)
{
    const u32 colors[] = {
        GetColor(200, 60, 60),     // 1P
        GetColor(60, 140, 220),    // 2P
        GetColor(80, 180, 90),     // 3P
        GetColor(230, 160, 40),    // 4P
    };
    return colors[index % std::size(colors)];
}

u32 FromLinear(const float3& linear)
{
    auto convert = [](float value) { return static_cast<int>(powf(std::clamp(value, 0.0f, 1.0f), 1.0f / DISPLAY_GAMMA) * 255.0f); };
    return GetColor(convert(linear.x), convert(linear.y), convert(linear.z));
}

void Text(float x, float y, float size, u32 color, const std::string& text)
{
    const float px = size * ScaleX();
    if(GetUIBackend() == UIBackend::IMGUI) {
        ImGui::GetBackgroundDrawList()->AddText(FontOf(px), px, ToImPos(x, y), ToImColor(color), text.c_str());
        return;
    }
    SetFontSize(static_cast<int>(px));
    DrawString(static_cast<int>(x * ScaleX()), static_cast<int>(y * ScaleY()), text.c_str(), color);
}

void TextCenter(float center_x, float y, float size, u32 color, const std::string& text)
{
    Text(center_x - TextWidth(size, text) * 0.5f, y, size, color, text);
}

void Box(float x, float y, float w, float h, u32 color)
{
    if(GetUIBackend() == UIBackend::IMGUI) {
        ImGui::GetBackgroundDrawList()->AddRectFilled(ToImPos(x, y), ToImPos(x + w, y + h), ToImColor(color), (std::min)(ROUND, h * 0.5f));
        return;
    }
    DrawBox(static_cast<int>(x * ScaleX()), static_cast<int>(y * ScaleY()), static_cast<int>((x + w) * ScaleX()), static_cast<int>((y + h) * ScaleY()), color, TRUE);
}

void Frame(float x, float y, float w, float h, u32 color)
{
    if(GetUIBackend() == UIBackend::IMGUI) {
        ImGui::GetBackgroundDrawList()->AddRect(ToImPos(x, y), ToImPos(x + w, y + h), ToImColor(color), (std::min)(ROUND, h * 0.5f), 0, 2.0f);
        return;
    }
    DrawBox(static_cast<int>(x * ScaleX()), static_cast<int>(y * ScaleY()), static_cast<int>((x + w) * ScaleX()), static_cast<int>((y + h) * ScaleY()), color, FALSE);
}

void Bar(float x, float y, float w, float h, float rate, u32 color, u32 back_color)
{
    Box(x, y, w, h, back_color);
    rate = std::clamp(rate, 0.0f, 1.0f);
    if(rate > 0.0f)
        Box(x, y, w * rate, h, color);
}

void Heart(float x, float y, float size, u32 color, float rate)
{
    rate = std::clamp(rate, 0.0f, 1.0f);
    if(rate <= 0.0f)
        return;

    // 丸2つと、その下の五角形を重ねる(左右どちらの描き方でも同じ形)
    const ImVec2 circles[] = {{x + size * HEART_RADIUS, y + size * HEART_TOP}, {x + size * (1.0f - HEART_RADIUS), y + size * HEART_TOP}};
    const ImVec2 body[]    = {circles[0], circles[1], {x + size * (1.0f - HEART_SIDE_X), y + size * HEART_SIDE_Y}, {x + size * 0.5f, y + size * HEART_TIP}, {x + size * HEART_SIDE_X, y + size * HEART_SIDE_Y}};
    const float  radius    = size * HEART_RADIUS;
    if(GetUIBackend() == UIBackend::IMGUI) {
        auto*       dl = ImGui::GetBackgroundDrawList();
        const ImU32 c  = ToImColor(color);
        ImVec2      points[std::size(body)];
        for(size_t i = 0; i < std::size(body); ++i) points[i] = ToImPos(body[i].x, body[i].y);
        dl->PushClipRect(ToImPos(x, y), ToImPos(x + size * rate, y + size), true);
        for(const auto& circle : circles) dl->AddCircleFilled(ToImPos(circle.x, circle.y), radius * ScaleX(), c);
        dl->AddConvexPolyFilled(points, static_cast<int>(std::size(points)), c);
        dl->PopClipRect();
        return;
    }

    SetDrawArea(static_cast<int>(x * ScaleX()), static_cast<int>(y * ScaleY()), static_cast<int>((x + size * rate) * ScaleX()), static_cast<int>((y + size) * ScaleY()));
    for(const auto& circle : circles) DrawCircleAA(circle.x * ScaleX(), circle.y * ScaleY(), radius * ScaleX(), MARK_DIVIDE, color, TRUE);
    for(size_t i = 1; i + 1 < std::size(body); ++i) {
        DrawTriangleAA(body[0].x * ScaleX(), body[0].y * ScaleY(), body[i].x * ScaleX(), body[i].y * ScaleY(), body[i + 1].x * ScaleX(), body[i + 1].y * ScaleY(), color, TRUE);
    }
    SetDrawAreaFull();
}

void GroundMark(const float3& center, float radius, u32 color)
{
    // 地面の円をカメラから見た形に変換する(1点でもカメラの後ろなら描かない)
    ImVec2 points[MARK_DIVIDE];
    for(int i = 0; i < MARK_DIVIDE; ++i) {
        const float angle = 2.0f * DX_PI_F * i / MARK_DIVIDE;
        if(!WorldToScreen(center + float3(cosf(angle), 0.0f, sinf(angle)) * radius, &points[i].x, &points[i].y))
            return;
    }
    if(GetUIBackend() == UIBackend::IMGUI) {
        auto* dl = ImGui::GetBackgroundDrawList();
        for(auto& point : points) point = ToImPos(point.x, point.y);
        const ImU32 line = ToImColor(color);
        const ImU32 fill = ToImColor(color, MARK_ALPHA);
        dl->AddConvexPolyFilled(points, MARK_DIVIDE, fill);
        dl->AddPolyline(points, MARK_DIVIDE, line, ImDrawFlags_Closed, MARK_LINE);
        return;
    }

    for(int i = 0; i < MARK_DIVIDE; ++i) DrawLineDxLib(points[i], points[(i + 1) % MARK_DIVIDE], color, MARK_LINE);
}

void ArrowPath(const std::vector<float3>& path, u32 color, bool bold)
{
    const float width     = bold ? BOLD_LINE : ARROW_LINE;
    const float head_size = bold ? BOLD_HEAD : ARROW_HEAD;
    const int   alpha     = bold ? BOLD_ALPHA : ARROW_ALPHA;

    std::vector<ImVec2> points(path.size());
    for(size_t i = 0; i < path.size(); ++i) {
        if(!WorldToScreen(path[i], &points[i].x, &points[i].y))
            return;
    }
    if(points.size() < 2)
        return;

    // 先端から矢じりの長さぶん戻った点を探す(線はそこまで描き、残りを矢じりにする)
    const ImVec2 tip  = points.back();
    size_t       neck = points.size() - 1;
    float        len  = 0.0f;
    while(neck > 0 && len < head_size) {
        --neck;
        len = hypotf(tip.x - points[neck].x, tip.y - points[neck].y);
    }
    if(len <= 1.0f)
        return;    // 画面上で短すぎて向きが決まらない
    const ImVec2 dir((tip.x - points[neck].x) / len, (tip.y - points[neck].y) / len);
    const float  head = (std::min)(head_size, len);
    const ImVec2 base(tip.x - dir.x * head, tip.y - dir.y * head);
    points.resize(neck + 1);
    points.push_back(base);

    const float  half = head * 0.4f;
    const ImVec2 left(base.x - dir.y * half, base.y + dir.x * half);
    const ImVec2 right(base.x + dir.y * half, base.y - dir.x * half);

    if(GetUIBackend() == UIBackend::IMGUI) {
        auto*               dl = ImGui::GetBackgroundDrawList();
        const ImU32         c  = ToImColor(color, alpha);
        std::vector<ImVec2> line;
        for(auto& point : points) line.push_back(ToImPos(point.x, point.y));
        dl->AddPolyline(line.data(), static_cast<int>(line.size()), c, 0, width * ScaleX());
        dl->AddTriangleFilled(ToImPos(tip.x, tip.y), ToImPos(left.x, left.y), ToImPos(right.x, right.y), c);
        return;
    }

    SetDrawBlendMode(DX_BLENDMODE_ALPHA, alpha);
    for(size_t i = 0; i + 1 < points.size(); ++i) DrawLineDxLib(points[i], points[i + 1], color, width);
    DrawTriangleAA(tip.x * ScaleX(), tip.y * ScaleY(), left.x * ScaleX(), left.y * ScaleY(), right.x * ScaleX(), right.y * ScaleY(), color, TRUE);
    SetDrawBlendMode(DX_BLENDMODE_NOBLEND, 0);
}

bool WorldToScreen(const float3& world, float* x, float* y)
{
    auto camera = ComponentCamera::GetCurrentCamera().lock();
    if(!camera)
        return false;

    float4      clip = mul(mul(float4(world, 1.0f), camera->GetViewMatrix()), camera->GetProjectionMatrix());
    const float w    = clip.w;
    if(w <= 0.0f)
        return false;

    *x = ((float)clip.x / w * 0.5f + 0.5f) * DESIGN_W;
    *y = (0.5f - (float)clip.y / w * 0.5f) * DESIGN_H;
    return true;
}

}    // namespace PoyPoy::UIDraw
