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
constexpr float SHUTTER_OUT  = 780.0f;     //!< 画面を閉じる円の、開ききったときの半径(画面の角まで届く長さ)
constexpr float SHUTTER_SEAL = 120.0f;     //!< 閉じきったあと、中央に残す魔法陣の半径
constexpr float SHUTTER_RING = 16.0f;      //!< 中央の魔法陣から、読み込みの輪までの間隔
constexpr int   SHUTTER_RINGS  = 12;       //!< 閉じた画面のグラデーションを、中央から外へ分ける数
constexpr float SHUTTER_GLOW   = 300.0f;   //!< 閉じた画面の、中央の明るい所の広さ
constexpr int   SHUTTER_DUST   = 260;      //!< 閉じた画面に散らす、小さい星の数
constexpr int   SHUTTER_STARS  = 100;      //!< 閉じた画面に散らす、きらめく星の数
constexpr float SHUTTER_SWIRL  = 0.12f;    //!< 閉じた画面の星が、中央のまわりを回る速さ(ラジアン/秒)
constexpr float SHUTTER_TURN   = 1.6f;     //!< 閉じた画面の魔法陣が回る速さ(ラジアン/秒)
constexpr int   SHUTTER_DIVIDE = 96;       //!< 画面を閉じる円の分割数
constexpr int   STAR_CURVE = 8;           //!< 星の先から次の先までの曲線の分割数
constexpr float STAR_PINCH = 0.12f;       //!< 星のくびれ(小さいほど細くくびれる)
constexpr int   CIRCLE_DIVIDE = 128;       //!< 魔法陣の円の分割数
constexpr int   GLOW_DIVIDE   = 20;        //!< 星のまわりの光の円の分割数
constexpr int   CIRCLE_TICKS = 24;         //!< 魔法陣の目盛りの数

//! ハートの結晶の角1つ(幅を1としたときの長さ)
struct HeartPoint {
    float x, y;      //!< 位置
    float height;    //!< 手前への高さ(面の傾きを決める)
};
constexpr int        HEART_OUTLINE  = 12;    //!< 角のうち、外側の輪郭の数(先頭から、上のくぼみから左回り)
constexpr HeartPoint HEART_POINTS[] = {
    {0.493f, 0.273f, 0.100f}, {0.329f, 0.069f, 0.000f}, {0.190f, 0.073f, 0.000f}, {-0.002f, 0.207f, 0.000f}, {0.024f, 0.387f, 0.000f}, {0.153f, 0.644f, 0.000f},
    {0.486f, 0.939f, 0.000f}, {0.654f, 0.834f, 0.000f}, {0.931f, 0.487f, 0.000f}, {1.029f, 0.290f, 0.000f}, {0.846f, 0.095f, 0.000f}, {0.642f, 0.019f, 0.000f},
    {0.321f, 0.243f, 0.220f}, {0.472f, 0.436f, 0.205f}, {0.703f, 0.280f, 0.176f}, {0.257f, 0.466f, 0.229f}, {0.731f, 0.514f, 0.293f}, {0.468f, 0.739f, 0.211f},
};
//! ハートの結晶の面(HEART_POINTS の番号3つずつ)
constexpr int HEART_FACETS[][3] = {
    {0, 1, 12}, {1, 2, 12},  {2, 3, 12},  {3, 15, 12},  {3, 4, 15},  {4, 5, 15},   {5, 17, 15},  {5, 6, 17},   {6, 7, 17},   {7, 16, 17},  {7, 8, 16},
    {8, 9, 16}, {9, 14, 16}, {9, 10, 14}, {10, 11, 14}, {11, 0, 14}, {0, 13, 14},  {0, 12, 13},  {12, 15, 13}, {15, 17, 13}, {17, 16, 13}, {16, 14, 13},
};
constexpr float HEART_FLAT   = 0.57f;     //!< 正面を向いた面の明るさ(これより明るい面は白へ、暗い面は影の色へ寄せる)
constexpr float HEART_SHINE  = 1.5f;      //!< 面の傾きによる明るさの差の強さ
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
bool g_front = false;    //!< ほかのUIより手前に描くか

ImDrawList* List()
{
    return g_front ? ImGui::GetForegroundDrawList() : ImGui::GetBackgroundDrawList();
}

//! 画面UIを動かすための経過時間(秒)
float Time()
{
    // PCを起動してからの時間は大きく、floatの秒にすると細かい桁が消えて動きがカクつくので、最初に呼ばれてからの時間にする
    static const int start = GetNowCount();
    return (GetNowCount() - start) * 0.001f;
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

//! 番号からでたらめな値を作る(同じ番号なら、いつも同じ値)
//! @return 0.0～1.0
float Noise(float seed)
{
    const float value = sinf(seed * 12.9898f) * 43758.547f;
    return value - floorf(value);
}

//! 4つの先を持つ星(きらめき)を描く(ImGui経路だけ)
void AddStar(float x, float y, float size, u32 color, float alpha)
{
    const int a  = static_cast<int>(std::clamp(alpha, 0.0f, 1.0f) * 255.0f);
    auto*     dl = List();
    // 先から次の先まで、中央へ吸い込まれるような曲線でつなぐ
    constexpr int    COUNT  = 4 * STAR_CURVE;
    constexpr ImVec2 TIPS[] = {{0.0f, -1.0f}, {0.7f, 0.0f}, {0.0f, 1.0f}, {-0.7f, 0.0f}};
    ImVec2           points[COUNT];
    for(int i = 0; i < COUNT; ++i) {
        const ImVec2& from = TIPS[i / STAR_CURVE];
        const ImVec2& to   = TIPS[(i / STAR_CURVE + 1) % 4];
        const float   t    = static_cast<float>(i % STAR_CURVE) / STAR_CURVE;
        const float   u    = 1.0f - t;
        const float   p    = u * u * u + 3.0f * u * u * t * STAR_PINCH;
        const float   q    = t * t * t + 3.0f * u * t * t * STAR_PINCH;
        points[i]          = ToImPos(x + (from.x * p + to.x * q) * size, y + (from.y * p + to.y * q) * size);
    }

    // 中央から塗り、輪郭の外へ1ドットぶん透明にしてぎざぎざを消す
    const ImVec2 pixel  = ImGui::GetFontTexUvWhitePixel();
    const ImVec2 middle = ToImPos(x, y);
    const ImU32  solid  = ToImColor(color, a);
    const ImU32  clear  = solid & ~IM_COL32_A_MASK;
    auto         outer  = [&](int i) {
        const ImVec2& before = points[(i + COUNT - 1) % COUNT];
        const ImVec2& after  = points[(i + 1) % COUNT];
        const float   length = (std::max)(hypotf(after.x - before.x, after.y - before.y), 0.001f);
        return ImVec2(points[i].x + (after.y - before.y) / length, points[i].y - (after.x - before.x) / length);
    };
    dl->PrimReserve(GLOW_DIVIDE * 3 + COUNT * 9, GLOW_DIVIDE * 3 + COUNT * 9);

    // まわりの光は、外へ向けてなめらかに消す
    auto glow = [&](int i) {
        const float angle = 2.0f * DX_PI_F * i / GLOW_DIVIDE;
        return ToImPos(x + cosf(angle) * size * 0.8f, y + sinf(angle) * size * 0.8f);
    };
    for(int i = 0; i < GLOW_DIVIDE; ++i) {
        dl->PrimVtx(middle, pixel, ToImColor(color, a / 2));
        dl->PrimVtx(glow(i), pixel, clear);
        dl->PrimVtx(glow(i + 1), pixel, clear);
    }
    for(int i = 0; i < COUNT; ++i) {
        const int next = (i + 1) % COUNT;
        dl->PrimVtx(middle, pixel, solid);
        dl->PrimVtx(points[i], pixel, solid);
        dl->PrimVtx(points[next], pixel, solid);
        dl->PrimVtx(points[i], pixel, solid);
        dl->PrimVtx(outer(i), pixel, clear);
        dl->PrimVtx(outer(next), pixel, clear);
        dl->PrimVtx(points[i], pixel, solid);
        dl->PrimVtx(outer(next), pixel, clear);
        dl->PrimVtx(points[next], pixel, solid);
    }
}

//! @brief 魔法陣を描く(ImGui経路だけ)
//! @param turn 回っている角度(ラジアン)
void AddMagicCircle(float x, float y, float radius, u32 color, float alpha, float turn)
{
    auto*       dl    = List();
    const ImU32 c     = ToImColor(color, static_cast<int>(alpha * 255.0f));
    const ImU32 soft  = ToImColor(color, static_cast<int>(alpha * 70.0f));
    const float line  = (std::max)(radius * 0.012f, 1.0f) * ScaleX();
    auto        point = [&](float angle, float r) { return ToImPos(x + cosf(angle) * r, y + sinf(angle) * r); };

    // 外側の二重の輪と目盛り、逆に回る2つの三角、内側の輪
    dl->AddCircle(ToImPos(x, y), radius * ScaleX(), soft, CIRCLE_DIVIDE, line * 4.0f);
    dl->AddCircle(ToImPos(x, y), radius * ScaleX(), c, CIRCLE_DIVIDE, line * 1.4f);
    dl->AddCircle(ToImPos(x, y), radius * 0.86f * ScaleX(), c, CIRCLE_DIVIDE, line);
    dl->AddCircle(ToImPos(x, y), radius * 0.43f * ScaleX(), c, CIRCLE_DIVIDE, line);
    for(int i = 0; i < CIRCLE_TICKS; ++i) {
        const float angle = 2.0f * DX_PI_F * i / CIRCLE_TICKS + turn;
        dl->AddLine(point(angle, radius * (i % 4 == 0 ? 0.88f : 0.92f)), point(angle, radius * 0.98f), c, line);
    }
    for(int k = 0; k < 2; ++k) {
        const float base = DX_PI_F * k / 3.0f - turn * 0.6f;
        dl->AddTriangle(point(base, radius * 0.86f), point(base + DX_PI_F * 2.0f / 3.0f, radius * 0.86f), point(base + DX_PI_F * 4.0f / 3.0f, radius * 0.86f), c, line);
    }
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

void SetFront(bool front)
{
    g_front = front;
}

namespace {
//! @brief 閉じた画面の地の色の取得(上から紺、紫、桃色へ移り、中央ほど明るい)
//! @param x,y 場所(1280x720基準)
u32 ShutterColor(float x, float y)
{
    const float down     = std::clamp(y / DESIGN_H, 0.0f, 1.0f);
    const u32   middle   = GetColor(78, 34, 150);
    const u32   color    = down < 0.55f ? Mix(GetColor(14, 10, 58), middle, down / 0.55f) : Mix(middle, GetColor(196, 78, 164), (down - 0.55f) / 0.45f);
    const float distance = hypotf(x - DESIGN_W * 0.5f, y - DESIGN_H * 0.5f) / SHUTTER_GLOW;
    return Mix(color, GetColor(168, 122, 240), 0.55f * expf(-distance * distance));
}

//! @brief 閉じた画面の地を、円の穴を空けて塗る
//! @param hole 穴の半径
void AddShutterBack(float hole)
{
    auto*           dl    = List();
    const ImVec2    white = ImGui::GetFontTexUvWhitePixel();
    const ImDrawIdx base  = static_cast<ImDrawIdx>(dl->_VtxCurrentIdx);
    const int       line  = SHUTTER_DIVIDE + 1;
    dl->PrimReserve(SHUTTER_RINGS * SHUTTER_DIVIDE * 6, (SHUTTER_RINGS + 1) * line);
    for(int ring = 0; ring <= SHUTTER_RINGS; ++ring) {
        const float radius = hole + (SHUTTER_OUT - hole) * ring / SHUTTER_RINGS;
        for(int i = 0; i < line; ++i) {
            const float angle = 2.0f * DX_PI_F * i / SHUTTER_DIVIDE;
            const float x     = DESIGN_W * 0.5f + cosf(angle) * radius;
            const float y     = DESIGN_H * 0.5f + sinf(angle) * radius;
            dl->PrimWriteVtx(ToImPos(x, y), white, ToImColor(ShutterColor(x, y)));
        }
    }
    for(int ring = 0; ring < SHUTTER_RINGS; ++ring) {
        for(int i = 0; i < SHUTTER_DIVIDE; ++i) {
            const int a = base + ring * line + i;
            for(int index : {a, a + 1, a + line + 1, a, a + line + 1, a + line}) dl->PrimWriteIdx(static_cast<ImDrawIdx>(index));
        }
    }
}

//! @brief 閉じた画面に星を散らす(中央のまわりをゆっくり回る。穴の中には描かない)
//! @param hole 穴の半径
//! @param time 星を動かす時間(秒)
void AddShutterStars(float hole, float time)
{
    const u32 colors[] = {GetColor(255, 255, 255), GetColor(255, 226, 150), GetColor(255, 170, 226), GetColor(160, 220, 255)};
    for(int i = 0; i < SHUTTER_DUST + SHUTTER_STARS; ++i) {
        // 外側ほど広いので、平方根で均等に散らす
        const float inside = SHUTTER_SEAL + SHUTTER_RING * 2.0f;
        const float radius = sqrtf(inside * inside + (SHUTTER_OUT * SHUTTER_OUT - inside * inside) * Noise(i * 3.0f + 1.0f));
        if(radius < hole + SHUTTER_RING)
            continue;
        const float angle = 2.0f * DX_PI_F * Noise(i * 3.0f + 2.0f) + time * SHUTTER_SWIRL;
        const float x     = DESIGN_W * 0.5f + cosf(angle) * radius;
        const float y     = DESIGN_H * 0.5f + sinf(angle) * radius;
        const float light = 0.65f + 0.35f * sinf(time * 4.0f + i);
        const u32   color = colors[i % std::size(colors)];
        const float size  = Noise(i * 3.0f + 3.0f);
        if(i < SHUTTER_DUST)
            List()->AddCircleFilled(ToImPos(x, y), (1.0f + 1.6f * size) * ScaleX(), ToImColor(color, static_cast<int>(light * 200.0f)), 8);
        else
            AddStar(x, y, (9.0f + 24.0f * size * size) * light, color, light);
    }
}
}    // namespace

void Shutter(float rate, float time, float progress)
{
    if(!IsImGui() || rate <= 0.0f)
        return;
    const float x    = DESIGN_W * 0.5f;
    const float y    = DESIGN_H * 0.5f;
    const float hole = SHUTTER_OUT * (1.0f - rate);

    AddShutterBack(hole);
    AddShutterStars(hole, time);

    // ふちの魔法陣は、小さくなりきる手前で止めて、中央の紋章として残す
    AddMagicCircle(x, y, (std::max)(hole, SHUTTER_SEAL), Gold(), (std::min)(rate * 3.0f, 1.0f), time * SHUTTER_TURN);
    if(progress <= 0.0f)
        return;

    // 読み込みの輪は、上から時計回りに伸ばす。先には光を付ける
    const float  start = -DX_PI_F * 0.5f;
    const float  end   = start + DX_PI_F * 2.0f * (std::min)(progress, 1.0f);
    const float  ring  = SHUTTER_SEAL + SHUTTER_RING;
    List()->AddCircle(ToImPos(x, y), ring * ScaleX(), ToImColor(Gold(), 50), SHUTTER_DIVIDE, 4.0f * ScaleX());
    List()->PathArcTo(ToImPos(x, y), ring * ScaleX(), start, end, SHUTTER_DIVIDE);
    List()->PathStroke(ToImColor(GetColor(255, 232, 170)), 0, 4.0f * ScaleX());
    AddStar(x + cosf(end) * ring, y + sinf(end) * ring, 14.0f, GetColor(255, 255, 255), 1.0f);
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
    if(IsImGui())
        AddMagicCircle(x, y, radius, color, alpha, Time() * speed);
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
    for(int i = 0; i < count; ++i) {
        const float phase = Time() / STAR_CYCLE + Noise(i + 0.5f);
        const float cycle = fmodf(floorf(phase), 97.0f);
        const float light = sinf((phase - floorf(phase)) * DX_PI_F);
        const float seed  = i * 7.0f + cycle * 3.0f + 1.0f;
        AddStar(x + w * Noise(seed), y + h * Noise(seed + 2.3f), (3.0f + 5.0f * Noise(seed + 5.1f)) * light, color, light);
    }
}

void Check(float x, float y, float radius)
{
    // チェックの角(半径を1とした位置)
    constexpr ImVec2 MARK[] = {{-0.46f, 0.04f}, {-0.12f, 0.38f}, {0.48f, -0.32f}};
    const float      line   = radius * 0.2f * ScaleX();
    const u32        white  = GetColor(255, 255, 255);
    const u32        green  = GetColor(46, 190, 98);
    ImVec2           points[std::size(MARK)];
    if(!IsImGui()) {
        for(size_t i = 0; i < std::size(MARK); ++i) points[i] = ImVec2((x + MARK[i].x * radius) * ScaleX(), (y + MARK[i].y * radius) * ScaleY());
        DrawCircleAA(x * ScaleX(), y * ScaleY(), radius * ScaleX(), MARK_DIVIDE, green, TRUE);
        for(size_t i = 0; i + 1 < std::size(MARK); ++i) DrawLineAA(points[i].x, points[i].y, points[i + 1].x, points[i + 1].y, white, line);
        return;
    }

    for(size_t i = 0; i < std::size(MARK); ++i) points[i] = ToImPos(x + MARK[i].x * radius, y + MARK[i].y * radius);
    auto*        dl     = List();
    const ImVec2 center = ToImPos(x, y);
    for(int i = GLOW_STEPS; i > 0; --i) dl->AddCircleFilled(center, (radius + 5.0f * i) * ScaleX(), ToImColor(GetColor(90, 255, 150), 16));
    Gradient(y - radius, y + radius, GetColor(104, 236, 142), GetColor(20, 140, 78), [&](ImDrawList* list) { list->AddCircleFilled(center, radius * ScaleX(), IM_COL32_WHITE); });
    dl->AddCircle(center, radius * ScaleX(), ToImColor(Gold()), 0, 3.0f * ScaleX());

    // 線の端と角を丸くする
    dl->AddPolyline(points, static_cast<int>(std::size(points)), ToImColor(white), 0, line);
    for(const ImVec2& point : points) dl->AddCircleFilled(point, line * 0.5f, ToImColor(white));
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

    // 面の傾きと、左上から当たる光の向きで明るさを決める
    const u32 white = GetColor(255, 255, 255);
    const u32 dark  = Mix(color, GetColor(40, 0, 70), 0.75f);
    int       red = 0, green = 0, blue = 0;
    GetColor2(color, &red, &green, &blue);
    const u32 shine = Mix(color, white, (std::max)({red, green, blue}) / 255.0f);    // 光が当たった所の色(暗い色のハートは控えめに光らせる)
    auto      shade = [&](const int (&facet)[3]) {
        const HeartPoint& a      = HEART_POINTS[facet[0]];
        const HeartPoint& b      = HEART_POINTS[facet[1]];
        const HeartPoint& c      = HEART_POINTS[facet[2]];
        float3            normal = cross(float3(b.x - a.x, b.y - a.y, b.height - a.height), float3(c.x - a.x, c.y - a.y, c.height - a.height));
        if((float)normal.z < 0.0f)
            normal = -normal;
        const float light = ((float)dot(normalize(normal), normalize(float3(-0.5f, -0.7f, 0.6f))) - HEART_FLAT) * HEART_SHINE;
        return Mix(color, light >= 0.0f ? shine : dark, (std::min)(fabsf(light), 1.0f));
    };

    if(!IsImGui()) {
        SetDrawArea(static_cast<int>(x * ScaleX()), static_cast<int>(y * ScaleY()), static_cast<int>((x + size * rate) * ScaleX()), static_cast<int>((y + size) * ScaleY()));
        for(const auto& facet : HEART_FACETS) {
            const HeartPoint& a = HEART_POINTS[facet[0]];
            const HeartPoint& b = HEART_POINTS[facet[1]];
            const HeartPoint& c = HEART_POINTS[facet[2]];
            DrawTriangleAA((x + a.x * size) * ScaleX(), (y + a.y * size) * ScaleY(), (x + b.x * size) * ScaleX(), (y + b.y * size) * ScaleY(), (x + c.x * size) * ScaleX(),
                           (y + c.y * size) * ScaleY(), shade(facet), TRUE);
        }
        SetDrawAreaFull();
        return;
    }

    // 角ごとの色。左上は表面で跳ね返った光、右下は中を通り抜けた光で明るくする
    auto lit = [&](u32 base, const HeartPoint& p) {
        const float front = hypotf(p.x - 0.26f, p.y - 0.18f) / 0.26f;
        const float back  = hypotf(p.x - 0.68f, p.y - 0.64f) / 0.26f;
        return Mix(Mix(base, Mix(color, shine, 0.45f), 0.6f * expf(-back * back)), shine, 0.45f * expf(-front * front));
    };
    auto*        dl    = List();
    const ImVec2 pixel = ImGui::GetFontTexUvWhitePixel();
    auto         place = [&](const HeartPoint& p) { return ToImPos(x + p.x * size, y + p.y * size); };
    const ImVec2 heart = ToImPos(x + size * 0.5f, y + size * 0.45f);
    auto         outer = [&](const HeartPoint& p) {
        // 輪郭の外へ1ドットぶん広げた位置(ここへ向けて透明にして、ぎざぎざを消す)
        const ImVec2 at     = place(p);
        const float  length = (std::max)(hypotf(at.x - heart.x, at.y - heart.y), 1.0f);
        return ImVec2(at.x + (at.x - heart.x) / length, at.y + (at.y - heart.y) / length);
    };
    dl->PushClipRect(ToImPos(x - 2.0f, y - 2.0f), ToImPos(rate < 1.0f ? x + size * rate : x + size + 2.0f, y + size + 2.0f), true);
    for(const auto& facet : HEART_FACETS) {
        // 面どうしのすき間が線に見えないよう、ふちをぼかさずに隙間なく並べる
        const u32 base = shade(facet);
        dl->PrimReserve(3, 3);
        for(int index : facet) dl->PrimVtx(place(HEART_POINTS[index]), pixel, ToImColor(lit(base, HEART_POINTS[index])));

        const int a = facet[0];
        const int b = facet[1];
        if(a >= HEART_OUTLINE || b >= HEART_OUTLINE)
            continue;
        const ImU32 color_a = ToImColor(lit(base, HEART_POINTS[a]));
        const ImU32 color_b = ToImColor(lit(base, HEART_POINTS[b]));
        dl->PrimReserve(6, 6);
        dl->PrimVtx(place(HEART_POINTS[a]), pixel, color_a);
        dl->PrimVtx(place(HEART_POINTS[b]), pixel, color_b);
        dl->PrimVtx(outer(HEART_POINTS[b]), pixel, color_b & ~IM_COL32_A_MASK);
        dl->PrimVtx(place(HEART_POINTS[a]), pixel, color_a);
        dl->PrimVtx(outer(HEART_POINTS[b]), pixel, color_b & ~IM_COL32_A_MASK);
        dl->PrimVtx(outer(HEART_POINTS[a]), pixel, color_a & ~IM_COL32_A_MASK);
    }
    dl->PopClipRect();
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
