//---------------------------------------------------------------------------
//!	@file	PoyPoy_UIDraw.cpp
//! @brief	画面UIの描画補助
//---------------------------------------------------------------------------
#include "PoyPoy_UIDraw.h"
#include <System/Component/ComponentCamera.h>
#include <System/ImGui.h>
#include <System/Utils/UIBackend.h>
#include <imgui_internal.h>
#include <limits>

namespace PoyPoy::UIDraw {
namespace {
constexpr float DESIGN_W     = 1280.0f;    //!< 基準の画面幅
constexpr float DESIGN_H     = 720.0f;     //!< 基準の画面高さ
constexpr float ROUND        = 9.0f;       //!< 角丸の半径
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
constexpr float LARGE_TEXT   = 200.0f;     //!< これより大きい文字はタイトル用フォントを使う
constexpr float TEXT_SCALE   = 1.12f;      //!< 指定した高さに対する、文字の大きさの倍率(上下の余白が広い書体なので大きめに描く)
constexpr float TEXT_DOWN    = 0.07f;      //!< 文字を下げる量(文字の高さに対する割合。上に寄って見える書体なので真ん中に合わせる)
constexpr float TEXT_SHADOW  = 0.05f;      //!< 文字の影のずれ(文字の高さに対する割合)
constexpr float TEXT_GLOW    = 0.02f;      //!< 文字のまわりの光の、1回ぶんの広がり(文字の高さに対する割合)
constexpr int   TEXT_RINGS   = 5;          //!< 文字のまわりの光を、外へ重ねる回数
constexpr int   TEXT_TURNS   = 12;         //!< 文字のまわりの光を、1周で重ねる回数
constexpr int   GLOW_ALPHA   = 13;         //!< 文字のまわりの光の濃さ(0～255)
constexpr int   GLOW_STEPS   = 5;          //!< 枠のまわりの光や影を重ねる回数
constexpr float GLOW_WIDTH   = 1.6f;       //!< 枠のまわりの光や影の、1回ぶんの広がり
constexpr float PANEL_ALPHA  = 0.86f;      //!< 枠の地の濃さ
constexpr float PANEL_LINE   = 4.0f;       //!< 枠の内側の金の線までの間隔
constexpr float DIAMOND      = 5.0f;       //!< 枠の飾りのひし形の大きさ
constexpr float TAG_POINT    = 7.0f;       //!< 札の三角の高さ
constexpr float STAR_CYCLE   = 2.6f;       //!< きらめきの1周期(秒)
constexpr int   CIRCLE_TICKS = 24;         //!< 魔法陣の目盛りの数

//! ハートの結晶の面1つ(左半分。右半分は左右を反転して使う)
struct HeartFacet {
    ImVec2 points[4];       //!< 角の位置(幅を1としたときの長さ)
    int    count;           //!< 角の数
    float  left_light;      //!< 左半分での明るさ(正なら白へ、負なら暗い色へ寄せる)
    float  right_light;     //!< 右半分での明るさ(光は左上から当たるので暗めになる)
};
constexpr ImVec2 HEART_NOTCH(0.50f, 0.22f);     //!< 上のくぼみ
constexpr ImVec2 HEART_TIP(0.50f, 0.97f);       //!< 下の先
constexpr ImVec2 HEART_EDGE[]  = {{0.35f, 0.05f}, {0.15f, 0.06f}, {0.01f, 0.25f}, {0.04f, 0.48f}};    //!< 外側の角(上から順)
constexpr ImVec2 HEART_TABLE[] = {{0.50f, 0.38f}, {0.31f, 0.21f}, {0.17f, 0.32f}, {0.21f, 0.47f}, {0.50f, 0.76f}};    //!< 内側の平らな面の角
constexpr HeartFacet HEART_FACETS[] = {
    {   {HEART_NOTCH, HEART_EDGE[0], HEART_TABLE[1], HEART_TABLE[0]}, 4,  0.10f, -0.10f},
    {                {HEART_EDGE[0], HEART_EDGE[1], HEART_TABLE[1]}, 3,  0.75f,  0.45f},
    { {HEART_EDGE[1], HEART_EDGE[2], HEART_TABLE[2], HEART_TABLE[1]}, 4,  0.55f,  0.12f},
    { {HEART_EDGE[2], HEART_EDGE[3], HEART_TABLE[3], HEART_TABLE[2]}, 4,  0.22f, -0.22f},
    {     {HEART_EDGE[3], HEART_TIP, HEART_TABLE[4], HEART_TABLE[3]}, 4, -0.18f, -0.50f},
    {{HEART_TABLE[0], HEART_TABLE[1], HEART_TABLE[2], HEART_TABLE[3]}, 4,  0.36f,  0.02f},
    {                {HEART_TABLE[0], HEART_TABLE[3], HEART_TABLE[4]}, 3,  0.16f, -0.14f},
};
constexpr float GLINT_CYCLE = 3.2f;     //!< ハートの光が走る周期(秒)
constexpr float GLINT_SHARE = 0.18f;    //!< 周期のうち、光っている割合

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

bool IsImGui()
{
    return GetUIBackend() == UIBackend::IMGUI;
}
ImDrawList* List()
{
    return ImGui::GetBackgroundDrawList();
}

//! 画面UIを動かすための経過時間(秒)
float Time()
{
    return GetNowCount() * 0.001f;
}

//! 飾りに使う金色
u32 Gold()
{
    return GetColor(236, 204, 128);
}

ImFont* FontOf(float px)
{
    return px > LARGE_TEXT ? GetUIFontTitle() : GetUIFontHud();
}

//! 文字列の幅(1280x720基準)
float TextWidth(float size, const std::string& text)
{
    const float px = size * TEXT_SCALE * ScaleX();
    if(IsImGui())
        return FontOf(px)->CalcTextSizeA(px, std::numeric_limits<float>::max(), 0.0f, text.c_str()).x / ScaleX();

    SetFontSize(static_cast<int>(px));
    return GetDrawStringWidth(text.c_str(), static_cast<int>(text.size())) / ScaleX();
}

//! ImGui経路で文字を描く(1280x720基準)
void AddText(float x, float y, float size, ImU32 color, const std::string& text)
{
    const float px = size * TEXT_SCALE * ScaleX();
    List()->AddText(FontOf(px), px, ToImPos(x, y + size * (TEXT_DOWN - (TEXT_SCALE - 1.0f) * 0.5f)), color, text.c_str());
}

//! drawで描いた物の色を、上から下へのグラデーションにする(ImGui経路だけ。濃さは変えない)
template <class T>
void Gradient(float top, float bottom, u32 top_color, u32 bottom_color, T draw)
{
    auto*     dl    = List();
    const int start = dl->VtxBuffer.Size;
    draw(dl);
    ImGui::ShadeVertsLinearColorGradientKeepAlpha(dl, start, dl->VtxBuffer.Size, ToImPos(0.0f, top), ToImPos(0.0f, bottom), ToImColor(top_color), ToImColor(bottom_color));
}

//! 枠のまわりに広がる光や影を描く(ImGui経路だけ)
void AddGlow(float x, float y, float w, float h, float round, u32 color, int alpha)
{
    for(int i = 1; i <= GLOW_STEPS; ++i) {
        const float grow = GLOW_WIDTH * i;
        List()->AddRect(ToImPos(x - grow, y - grow), ToImPos(x + w + grow, y + h + grow), ToImColor(color, alpha * (GLOW_STEPS + 1 - i) / GLOW_STEPS), (round + grow) * ScaleX(), 0,
                        GLOW_WIDTH * ScaleX() * 1.5f);
    }
}

//! ひし形を描く(1280x720基準)
void AddDiamond(float x, float y, float size, u32 color)
{
    if(IsImGui()) {
        List()->AddQuadFilled(ToImPos(x, y - size), ToImPos(x + size, y), ToImPos(x, y + size), ToImPos(x - size, y), ToImColor(color));
        return;
    }
    DrawTriangleAA(x * ScaleX(), (y - size) * ScaleY(), (x + size) * ScaleX(), y * ScaleY(), (x - size) * ScaleX(), y * ScaleY(), color, TRUE);
    DrawTriangleAA(x * ScaleX(), (y + size) * ScaleY(), (x + size) * ScaleX(), y * ScaleY(), (x - size) * ScaleX(), y * ScaleY(), color, TRUE);
}

//! 4つの先を持つ星(きらめき)を描く(ImGui経路だけ)
void AddStar(float x, float y, float size, u32 color, float alpha)
{
    const int   a    = static_cast<int>(std::clamp(alpha, 0.0f, 1.0f) * 255.0f);
    const float thin = size * 0.14f;
    auto*       dl   = List();
    dl->AddCircleFilled(ToImPos(x, y), size * 0.55f * ScaleX(), ToImColor(color, a / 6));
    dl->AddQuadFilled(ToImPos(x, y - size), ToImPos(x + thin, y), ToImPos(x, y + size), ToImPos(x - thin, y), ToImColor(color, a));
    dl->AddQuadFilled(ToImPos(x - size * 0.7f, y), ToImPos(x, y - thin), ToImPos(x + size * 0.7f, y), ToImPos(x, y + thin), ToImColor(color, a));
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
        GetColor(255, 84, 84),     // 1P
        GetColor(70, 160, 255),    // 2P
        GetColor(84, 214, 110),    // 3P
        GetColor(255, 178, 48),    // 4P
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
    if(IsImGui()) {
        // 細い線の書体が背景に埋もれないよう、薄い影を敷く
        AddText(x + 1.0f, y + 1.0f, size, IM_COL32(8, 4, 24, 130), text);
        AddText(x, y, size, ToImColor(color), text);
        return;
    }
    SetFontSize(static_cast<int>(size * ScaleX()));
    DrawString(static_cast<int>(x * ScaleX()), static_cast<int>(y * ScaleY()), text.c_str(), color);
}

void TextCenter(float center_x, float y, float size, u32 color, const std::string& text)
{
    Text(center_x - TextWidth(size, text) * 0.5f, y, size, color, text);
}

void TextCenterShadow(float center_x, float y, float size, u32 color, const std::string& text)
{
    const float shift = (std::max)(size * TEXT_SHADOW, 1.0f);
    const u32   dark  = GetColor(16, 6, 44);
    if(!IsImGui()) {
        TextCenter(center_x + shift, y + shift, size, dark, text);
        TextCenter(center_x, y, size, color, text);
        return;
    }

    // 同じ色の光をまわりに広げ、上を明るくした文字を重ねる
    const float x = center_x - TextWidth(size, text) * 0.5f;
    for(int ring = 1; ring <= TEXT_RINGS; ++ring) {
        const float spread = size * TEXT_GLOW * ring;
        for(int i = 0; i < TEXT_TURNS; ++i) {
            const float angle = 2.0f * DX_PI_F * (i + ring * 0.5f) / TEXT_TURNS;
            AddText(x + cosf(angle) * spread, y + sinf(angle) * spread, size, ToImColor(color, GLOW_ALPHA * (TEXT_RINGS + 1 - ring) / TEXT_RINGS), text);
        }
    }
    AddText(x + shift, y + shift, size, ToImColor(dark, 220), text);
    Gradient(y + size * 0.15f, y + size * 0.95f, Mix(color, GetColor(255, 255, 255), 0.75f), Mix(color, GetColor(150, 70, 190), 0.18f), [&](ImDrawList*) { AddText(x, y, size, IM_COL32_WHITE, text); });
}

void TextRight(float right_x, float y, float size, u32 color, const std::string& text)
{
    Text(right_x - TextWidth(size, text), y, size, color, text);
}

u32 Mix(u32 a, u32 b, float rate)
{
    int from[3]{}, to[3]{};
    GetColor2(a, &from[0], &from[1], &from[2]);
    GetColor2(b, &to[0], &to[1], &to[2]);
    rate = std::clamp(rate, 0.0f, 1.0f);
    for(int i = 0; i < 3; ++i) from[i] += static_cast<int>((to[i] - from[i]) * rate);
    return GetColor(from[0], from[1], from[2]);
}

void Box(float x, float y, float w, float h, u32 color, float alpha)
{
    const int a = static_cast<int>(std::clamp(alpha, 0.0f, 1.0f) * 255.0f);
    if(IsImGui()) {
        List()->AddRectFilled(ToImPos(x, y), ToImPos(x + w, y + h), ToImColor(color, a), (std::min)(ROUND, h * 0.5f) * ScaleX());
        return;
    }
    SetDrawBlendMode(DX_BLENDMODE_ALPHA, a);
    DrawBox(static_cast<int>(x * ScaleX()), static_cast<int>(y * ScaleY()), static_cast<int>((x + w) * ScaleX()), static_cast<int>((y + h) * ScaleY()), color, TRUE);
    SetDrawBlendMode(DX_BLENDMODE_NOBLEND, 0);
}

void Panel(float x, float y, float w, float h, u32 accent)
{
    const u32 top    = GetColor(66, 42, 124);
    const u32 bottom = GetColor(18, 14, 50);
    if(!IsImGui()) {
        Box(x, y, w, h, bottom, PANEL_ALPHA);
        Frame(x, y, w, h, accent);
        return;
    }

    // 影と色の光を外へ広げ、紫から紺へ移る地を敷く
    AddGlow(x, y + 2.0f, w, h, ROUND, GetColor(6, 2, 20), 70);
    AddGlow(x, y, w, h, ROUND, accent, 60);
    Gradient(y, y + h, top, bottom, [&](ImDrawList* dl) {
        dl->AddRectFilled(ToImPos(x, y), ToImPos(x + w, y + h), IM_COL32(255, 255, 255, static_cast<int>(PANEL_ALPHA * 255.0f)), ROUND * ScaleX());
    });

    // 外側は渡された色、内側は細い金の線。角と上下の真ん中にひし形を飾る
    Frame(x, y, w, h, accent);
    List()->AddRect(ToImPos(x + PANEL_LINE, y + PANEL_LINE), ToImPos(x + w - PANEL_LINE, y + h - PANEL_LINE), ToImColor(Gold(), 90), (ROUND - 3.0f) * ScaleX(), 0, 1.0f);
    for(const ImVec2& p : {ImVec2(x + w * 0.5f, y), ImVec2(x + w * 0.5f, y + h)}) {
        AddDiamond(p.x, p.y, DIAMOND, GetColor(40, 22, 84));
        AddDiamond(p.x, p.y, DIAMOND - 1.5f, Gold());
        AddDiamond(p.x - DIAMOND * 2.0f, p.y, DIAMOND * 0.4f, Gold());
        AddDiamond(p.x + DIAMOND * 2.0f, p.y, DIAMOND * 0.4f, Gold());
    }
}

void MenuItem(float center_x, float y, float w, float h, const std::string& text, bool selected)
{
    const float x    = center_x - w * 0.5f;
    const float size = h * 0.66f;
    if(!IsImGui()) {
        Box(x, y, w, h, selected ? GetColor(120, 70, 200) : GetColor(24, 18, 60), selected ? 1.0f : 0.7f);
        TextCenter(center_x, y + (h - size) * 0.5f, size, selected ? GetColor(255, 244, 214) : GetColor(190, 184, 224), text);
        return;
    }

    if(selected) {
        const float pulse = 0.5f + 0.5f * sinf(Time() * 4.0f);
        AddGlow(x, y, w, h, h * 0.5f, GetColor(190, 130, 255), 70 + static_cast<int>(60.0f * pulse));
    }
    Gradient(y, y + h, selected ? GetColor(164, 104, 236) : GetColor(52, 38, 98), selected ? GetColor(70, 34, 150) : GetColor(22, 16, 56), [&](ImDrawList* dl) {
        dl->AddRectFilled(ToImPos(x, y), ToImPos(x + w, y + h), IM_COL32(255, 255, 255, selected ? 245 : 190), h * 0.5f * ScaleX());
    });
    List()->AddRect(ToImPos(x, y), ToImPos(x + w, y + h), ToImColor(Gold(), selected ? 255 : 90), h * 0.5f * ScaleX(), 0, selected ? 2.5f : 1.0f);
    if(selected) {
        TextCenterShadow(center_x, y + (h - size) * 0.5f, size, GetColor(255, 232, 170), text);
        for(float side : {x, x + w}) {
            AddDiamond(side, y + h * 0.5f, DIAMOND + 2.0f, GetColor(40, 22, 84));
            AddDiamond(side, y + h * 0.5f, DIAMOND, Gold());
        }
        Sparkles(x, y, w, h, 7, GetColor(255, 240, 200));
        return;
    }
    TextCenter(center_x, y + (h - size) * 0.5f, size, GetColor(196, 188, 232), text);
}

void Dim(float alpha)
{
    if(IsImGui()) {
        List()->AddRectFilled(ToImPos(0.0f, 0.0f), ToImPos(DESIGN_W, DESIGN_H), ToImColor(GetColor(12, 4, 34), static_cast<int>(alpha * 255.0f)));
        return;
    }
    Box(0.0f, 0.0f, DESIGN_W, DESIGN_H, GetColor(12, 4, 34), alpha);
}

void Backdrop()
{
    if(!IsImGui()) {
        Box(0.0f, 0.0f, DESIGN_W, DESIGN_H, GetColor(24, 16, 62));
        return;
    }
    Gradient(0.0f, DESIGN_H, GetColor(12, 8, 38), GetColor(62, 34, 116), [&](ImDrawList* dl) { dl->AddRectFilled(ToImPos(0.0f, 0.0f), ToImPos(DESIGN_W, DESIGN_H), IM_COL32_WHITE); });
    Sparkles(0.0f, 0.0f, DESIGN_W, DESIGN_H, 60, GetColor(220, 210, 255));
}

void MagicCircle(float x, float y, float radius, u32 color, float alpha, float speed)
{
    if(!IsImGui())
        return;
    auto*       dl    = List();
    const ImU32 c     = ToImColor(color, static_cast<int>(alpha * 255.0f));
    const ImU32 soft  = ToImColor(color, static_cast<int>(alpha * 70.0f));
    const float line  = (std::max)(radius * 0.012f, 1.0f) * ScaleX();
    const float turn  = Time() * speed;
    auto        point = [&](float angle, float r) { return ToImPos(x + cosf(angle) * r, y + sinf(angle) * r); };

    // 外側の二重の輪と目盛り、逆に回る2つの三角、内側の輪
    dl->AddCircle(ToImPos(x, y), radius * ScaleX(), soft, 0, line * 4.0f);
    dl->AddCircle(ToImPos(x, y), radius * ScaleX(), c, 0, line * 1.4f);
    dl->AddCircle(ToImPos(x, y), radius * 0.86f * ScaleX(), c, 0, line);
    dl->AddCircle(ToImPos(x, y), radius * 0.43f * ScaleX(), c, 0, line);
    for(int i = 0; i < CIRCLE_TICKS; ++i) {
        const float angle = 2.0f * DX_PI_F * i / CIRCLE_TICKS + turn;
        dl->AddLine(point(angle, radius * (i % 4 == 0 ? 0.88f : 0.92f)), point(angle, radius * 0.98f), c, line);
    }
    for(int k = 0; k < 2; ++k) {
        const float base = DX_PI_F * k / 3.0f - turn * 0.6f;
        dl->AddTriangle(point(base, radius * 0.86f), point(base + DX_PI_F * 2.0f / 3.0f, radius * 0.86f), point(base + DX_PI_F * 4.0f / 3.0f, radius * 0.86f), c, line);
    }
}

void LockOn(float x, float y, float radius, u32 color)
{
    const float turn  = Time() * 1.2f;
    const float inner = radius * (0.74f + 0.06f * sinf(Time() * 7.0f));    // 矢じりを細かく出し入れして、狙っている感じを出す
    if(!IsImGui())
        DrawCircleAA(x * ScaleX(), y * ScaleY(), radius * ScaleX(), MARK_DIVIDE, color, FALSE, 3.0f);
    else {
        List()->AddCircle(ToImPos(x, y), radius * ScaleX(), ToImColor(color, 80), 0, 9.0f * ScaleX());
        List()->AddCircle(ToImPos(x, y), radius * ScaleX(), ToImColor(color), 0, 3.0f * ScaleX());
        List()->AddCircle(ToImPos(x, y), (radius - 4.0f) * ScaleX(), ToImColor(Gold(), 170), 0, 1.0f);
    }
    for(int i = 0; i < 4; ++i) {
        const float  angle = turn + DX_PI_F * 0.5f * i;
        const ImVec2 dir(cosf(angle), sinf(angle));
        const float  outer = radius + 7.0f;
        const ImVec2 tip(x + dir.x * inner, y + dir.y * inner);
        const ImVec2 left(x + dir.x * outer - dir.y * 7.0f, y + dir.y * outer + dir.x * 7.0f);
        const ImVec2 right(x + dir.x * outer + dir.y * 7.0f, y + dir.y * outer - dir.x * 7.0f);
        if(IsImGui()) {
            List()->AddTriangleFilled(ToImPos(tip.x, tip.y), ToImPos(right.x, right.y), ToImPos(left.x, left.y), ToImColor(Mix(color, GetColor(255, 255, 255), 0.35f)));
            List()->AddTriangle(ToImPos(tip.x, tip.y), ToImPos(right.x, right.y), ToImPos(left.x, left.y), ToImColor(Gold()), 1.5f);
        }
        else
            DrawTriangleAA(tip.x * ScaleX(), tip.y * ScaleY(), left.x * ScaleX(), left.y * ScaleY(), right.x * ScaleX(), right.y * ScaleY(), color, TRUE);
    }
}

void Sparkles(float x, float y, float w, float h, int count, u32 color)
{
    if(!IsImGui())
        return;
    // 場所は番号から決め、1つずつずらして光らせる。1周するごとに場所を変える
    auto noise = [](float seed) {
        const float value = sinf(seed * 12.9898f) * 43758.547f;
        return value - floorf(value);
    };
    for(int i = 0; i < count; ++i) {
        const float phase = Time() / STAR_CYCLE + noise(i + 0.5f);
        const float cycle = fmodf(floorf(phase), 97.0f);
        const float light = sinf((phase - floorf(phase)) * DX_PI_F);
        const float seed  = i * 7.0f + cycle * 3.0f + 1.0f;
        AddStar(x + w * noise(seed), y + h * noise(seed + 2.3f), (3.0f + 5.0f * noise(seed + 5.1f)) * light, color, light);
    }
}

void Gem(float x, float y, float size, u32 color, bool lit)
{
    AddDiamond(x, y, size, lit ? Gold() : GetColor(84, 72, 130));
    AddDiamond(x, y, size - 1.6f, lit ? color : GetColor(34, 26, 74));
    if(lit && IsImGui()) {
        // 左上の面を明るくして、宝石らしく見せる
        const float inner = size - 1.6f;
        List()->AddTriangleFilled(ToImPos(x, y - inner), ToImPos(x, y), ToImPos(x - inner, y), IM_COL32(255, 255, 255, 110));
    }
}

void Emblem(float x, float y, float size, u32 color, bool retired)
{
    const float cx    = x + size * 0.5f;
    const float cy    = y + size * 0.5f;
    const u32   white = GetColor(255, 255, 255);
    const u32   dark  = GetColor(14, 8, 36);
    if(retired)
        color = Mix(color, GetColor(70, 66, 92), 0.75f);
    if(!IsImGui()) {
        DrawCircleAA(cx * ScaleX(), cy * ScaleY(), size * 0.5f * ScaleX(), MARK_DIVIDE, color, TRUE);
        return;
    }

    // 色の光を宿した玉
    auto at = [&](float u, float v) { return ToImPos(x + size * u, y + size * v); };
    if(!retired)
        List()->AddCircleFilled(ToImPos(cx, cy), size * 0.58f * ScaleX(), ToImColor(color, 50));
    Gradient(y, y + size, Mix(color, dark, 0.35f), Mix(color, dark, 0.88f), [&](ImDrawList* dl) { dl->AddCircleFilled(ToImPos(cx, cy), size * 0.5f * ScaleX(), IM_COL32_WHITE, 48); });

    // フードをかぶった魔法使い
    Gradient(y + size * 0.1f, y + size * 0.9f, Mix(color, white, 0.45f), Mix(color, dark, 0.25f), [&](ImDrawList* dl) {
        dl->PathLineTo(at(0.5f, 0.1f));
        dl->PathBezierQuadraticCurveTo(at(0.82f, 0.3f), at(0.84f, 0.62f), 16);
        dl->PathBezierQuadraticCurveTo(at(0.82f, 0.78f), at(0.74f, 0.88f), 8);
        dl->PathBezierQuadraticCurveTo(at(0.5f, 0.98f), at(0.26f, 0.88f), 12);
        dl->PathBezierQuadraticCurveTo(at(0.18f, 0.78f), at(0.16f, 0.62f), 8);
        dl->PathBezierQuadraticCurveTo(at(0.18f, 0.3f), at(0.5f, 0.1f), 16);
        dl->PathFillConvex(IM_COL32_WHITE);
    });
    auto face = [&] {
        for(int i = 0; i < MARK_DIVIDE; ++i) {
            const float angle = 2.0f * DX_PI_F * i / MARK_DIVIDE;
            List()->PathLineTo(at(0.5f + cosf(angle) * 0.21f, 0.6f + sinf(angle) * 0.22f));
        }
    };
    face();
    List()->PathFillConvex(ToImColor(dark));
    face();
    List()->PathStroke(ToImColor(Gold(), retired ? 90 : 220), ImDrawFlags_Closed, size * 0.03f * ScaleX());

    // 光る目(倒れたら×)
    for(float side : {0.415f, 0.585f}) {
        if(retired) {
            const ImU32 mark = ToImColor(GetColor(220, 110, 130));
            List()->AddLine(at(side - 0.05f, 0.55f), at(side + 0.05f, 0.65f), mark, size * 0.035f * ScaleX());
            List()->AddLine(at(side + 0.05f, 0.55f), at(side - 0.05f, 0.65f), mark, size * 0.035f * ScaleX());
            continue;
        }
        List()->AddCircleFilled(at(side, 0.6f), size * 0.085f * ScaleX(), ToImColor(Mix(color, white, 0.4f), 90));
        List()->AddCircleFilled(at(side, 0.6f), size * 0.045f * ScaleX(), ToImColor(Mix(color, white, 0.88f)));
    }
    List()->AddCircle(ToImPos(cx, cy), size * 0.5f * ScaleX(), ToImColor(retired ? GetColor(110, 104, 130) : Gold()), 48, 2.0f * ScaleX());
}

void Tag(float x, float y, float size, u32 color, const std::string& text)
{
    const float w     = TextWidth(size, text) + size * 0.8f;
    const float left  = x - w * 0.5f;
    const float top   = y - TAG_POINT - size;
    const u32   light = Mix(color, GetColor(255, 255, 255), 0.35f);
    const u32   deep  = Mix(color, GetColor(20, 8, 50), 0.4f);
    if(IsImGui()) {
        AddGlow(left, top, w, size, size * 0.5f, color, 60);
        List()->AddTriangleFilled(ToImPos(x - TAG_POINT, y - TAG_POINT - 0.5f), ToImPos(x + TAG_POINT, y - TAG_POINT - 0.5f), ToImPos(x, y), ToImColor(Gold()));
        Gradient(top, top + size, light, deep, [&](ImDrawList* dl) { dl->AddRectFilled(ToImPos(left, top), ToImPos(left + w, top + size), IM_COL32_WHITE, size * 0.5f * ScaleX()); });
        List()->AddRect(ToImPos(left, top), ToImPos(left + w, top + size), ToImColor(Gold()), size * 0.5f * ScaleX(), 0, 1.5f * ScaleX());
    }
    else {
        Box(left, top, w, size, color);
        DrawTriangleAA((x - TAG_POINT) * ScaleX(), (y - TAG_POINT) * ScaleY(), (x + TAG_POINT) * ScaleX(), (y - TAG_POINT) * ScaleY(), x * ScaleX(), y * ScaleY(), color, TRUE);
    }
    const float inner = size * 0.9f;
    Text(x - TextWidth(inner, text) * 0.5f, top + (size - inner) * 0.5f, inner, GetColor(255, 255, 255), text);
}

void Frame(float x, float y, float w, float h, u32 color)
{
    if(IsImGui()) {
        List()->AddRect(ToImPos(x, y), ToImPos(x + w, y + h), ToImColor(color), (std::min)(ROUND, h * 0.5f) * ScaleX(), 0, 2.0f);
        return;
    }
    DrawBox(static_cast<int>(x * ScaleX()), static_cast<int>(y * ScaleY()), static_cast<int>((x + w) * ScaleX()), static_cast<int>((y + h) * ScaleY()), color, FALSE);
}

void Bar(float x, float y, float w, float h, float rate, u32 color, u32 back_color)
{
    Box(x, y, w, h, back_color);
    rate            = std::clamp(rate, 0.0f, 1.0f);
    const float len = (std::max)(w * rate, h);
    if(rate <= 0.0f)
        return;
    if(!IsImGui()) {
        Box(x, y, len, h, color);
        return;
    }

    // 上を明るくして光る液体のように見せ、先端に光の粒を置く
    AddGlow(x, y, len, h, h * 0.5f, color, 36);
    Gradient(y, y + h, Mix(color, GetColor(255, 255, 255), 0.65f), color, [&](ImDrawList* dl) { dl->AddRectFilled(ToImPos(x, y), ToImPos(x + len, y + h), IM_COL32_WHITE, h * 0.5f * ScaleX()); });
    if(rate < 1.0f)
        AddStar(x + len - h * 0.3f, y + h * 0.5f, h * 0.9f, Mix(color, GetColor(255, 255, 255), 0.7f), 0.7f + 0.3f * sinf(Time() * 6.0f));
}

void Heart(float x, float y, float size, u32 color, float rate)
{
    rate = std::clamp(rate, 0.0f, 1.0f);
    if(rate <= 0.0f)
        return;

    const u32 white = GetColor(255, 255, 255);
    const u32 dark  = GetColor(40, 0, 70);
    if(IsImGui())
        List()->PushClipRect(ToImPos(x, y), ToImPos(x + size * rate, y + size), true);
    else
        SetDrawArea(static_cast<int>(x * ScaleX()), static_cast<int>(y * ScaleY()), static_cast<int>((x + size * rate) * ScaleX()), static_cast<int>((y + size) * ScaleY()));

    // 面ごとに明るさを変えて、カットした結晶に見せる
    for(const auto& facet : HEART_FACETS) {
        for(bool right : {false, true}) {
            const float light = right ? facet.right_light : facet.left_light;
            const u32   shade = Mix(color, light >= 0.0f ? white : dark, fabsf(light));
            ImVec2      points[4];
            for(int i = 0; i < facet.count; ++i) {
                // 反転すると回る向きが逆になるので、並びも逆にする
                const ImVec2& p = facet.points[right ? i : facet.count - 1 - i];
                points[i]       = ImVec2(x + size * (right ? 1.0f - p.x : p.x), y + size * p.y);
            }
            if(IsImGui()) {
                for(auto& point : points) point = ToImPos(point.x, point.y);
                List()->AddConvexPolyFilled(points, facet.count, ToImColor(shade));
                List()->AddPolyline(points, facet.count, ToImColor(Mix(color, white, 0.6f), 110), ImDrawFlags_Closed, 1.0f);
                continue;
            }
            for(int i = 1; i + 1 < facet.count; ++i)
                DrawTriangleAA(points[0].x * ScaleX(), points[0].y * ScaleY(), points[i].x * ScaleX(), points[i].y * ScaleY(), points[i + 1].x * ScaleX(), points[i + 1].y * ScaleY(), shade, TRUE);
        }
    }
    if(!IsImGui()) {
        SetDrawAreaFull();
        return;
    }
    List()->PopClipRect();
}

void HeartGlint(float x, float y, float size)
{
    if(!IsImGui())
        return;
    // 左のハートから順に光が走るように、場所でずらす
    const float phase = Time() / GLINT_CYCLE - x / DESIGN_W;
    const float light = (phase - floorf(phase)) / GLINT_SHARE;
    if(light < 1.0f)
        AddStar(x + size * 0.24f, y + size * 0.2f, size * 0.42f * sinf(light * DX_PI_F), GetColor(255, 255, 255), sinf(light * DX_PI_F));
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
