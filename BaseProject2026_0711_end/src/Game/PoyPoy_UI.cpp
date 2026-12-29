//---------------------------------------------------------------------------
//!	@file	PoyPoy_UI.cpp
//! @brief	PoyPoy_UI
//---------------------------------------------------------------------------
#include "PoyPoy_UI.h"
#include "InGame.h"
#include "PoyPoy_Player.h"
#include "PoyPoy_UIDraw.h"
#include "PoyPoy_Params.h"
#include "Component/ComponentPickUp.h"
#include "Component/ComponentKnockback.h"
#include "Component/ComponentPsycho.h"

#include <System/Scene.h>
#include <System/SystemMain.h>
#include <System/Utils/UIBackend.h>
#include <unordered_map>
#include <limits>

namespace PoyPoy {

namespace {
//! 表示基準解像度
constexpr int DESIGN_W = 1280;
constexpr int DESIGN_H = 720;

//! タイマー表示位置/サイズ
constexpr int TIMER_X = 24;
constexpr int TIMER_Y = 20;
constexpr int TIMER_W = 160;
constexpr int TIMER_H = 76;

//! プレイヤーパネルの余白/間隔
constexpr int PANEL_MARGIN = 28;
constexpr int PANEL_GAP    = 24;
constexpr int PANEL_H      = 108;

//! パネル内要素サイズ
constexpr int FACE_SIZE = 60;    //!< 顔アイコンサイズ

//! パネル内余白
constexpr int PANEL_PADDING = 14;

//! 文字サイズ
constexpr int FONT_TIME   = 40;    //!< 残り時間
constexpr int FONT_LABEL  = 22;    //!< 残り時間/プレイヤー番号
constexpr int FONT_HP     = 26;    //!< HP数値
constexpr int FONT_RETIRE = 22;    //!< リタイア文字

//! パネル地色
const u32 COLOR_PANEL      = GetColor(16, 24, 64);
const u32 COLOR_PANEL_LINE = GetColor(220, 228, 255);
const u32 COLOR_TIME       = GetColor(255, 255, 255);
const u32 COLOR_TIME_CAP   = GetColor(140, 180, 255);
const u32 COLOR_LABEL      = GetColor(255, 200, 40);
const u32 COLOR_RETIRE     = GetColor(220, 80, 255);
const u32 COLOR_WHITE      = GetColor(255, 255, 255);

const u32 COLOR_PSY_READY  = GetColor(80, 220, 255);
const u32 COLOR_PSY_LOW    = GetColor(50, 100, 150);
const u32 COLOR_PSY_BACK   = GetColor(40, 48, 90);

const Param HEART_HP("UI", "HeartHP", 20.0f, 1.0f);           //!< ハート1つぶんの体力(人によって半端が出ないよう、近い数に合わせる)
const Param HEART_DRAIN("UI", "HeartDrain", 30.0f, 1.0f);    //!< 減ったぶんのハートが消えていく速さ(1秒あたりの体力)
constexpr float HEART_SIZE = 26.0f;    //!< ハートの幅(数が多いときは、枠に収まるよう小さくする)
constexpr float HEART_GAP  = 3.0f;     //!< ハートの間のすき間
constexpr float HEART_Y    = 46.0f;    //!< ハートの上端(枠の上端から)
const u32 COLOR_HEART      = GetColor(255, 70, 90);
const u32 COLOR_HEART_LOST = GetColor(255, 240, 200);
const u32 COLOR_HEART_BACK = GetColor(48, 40, 74);

constexpr float PSY_BAR_H   = 10.0f;    //!< 必殺技エネルギーのゲージの高さ
constexpr float MARK_SHADOW = 2.0f;     //!< 目印の影のずれ
constexpr float AIM_RADIUS  = 7.0f;     //!< 落下地点の目印の半径(ワールド座標)
constexpr int   AIM_PATH_POINTS = 24;  //!< 飛ぶ道筋の矢印を作る点の数
constexpr float AIM_NUMBER_GAP  = 4.0f;    //!< 落下地点の目印と番号のすき間
constexpr float JUST_TEXT   = 40.0f;    //!< ジャスト溜めの文字の大きさ
constexpr float JUST_RISE   = 40.0f;    //!< ジャスト溜めの文字が、消えるまでに上がる高さ
constexpr float MARK_HEIGHT = 34.0f;    //!< 1P/2Pの目印を出す高さ(足元から。頭上に持った物より上)
constexpr float HELD_MARK_RISE = 12.0f;    //!< 持たれている間、番号を上へずらす高さ

//! @brief 「1P」などの番号をプレイヤーの色で描く(地面の色に埋もれないよう影を付ける)
//! @param x,y   文字の中央上
//! @param index 枠の番号(0から)
void drawPlayerNumber(float x, float y, size_t index)
{
    const auto  text = std::format("{}P", index + 1);
    const float size = static_cast<float>(FONT_HP);
    UIDraw::TextCenter(x + MARK_SHADOW, y + MARK_SHADOW, size, GetColor(0, 0, 0), text);
    UIDraw::TextCenter(x, y, size, UIDraw::PlayerColor(index), text);
}

// Stage4 E1 imgui UI helpers (IMGUI backend path)
std::unordered_map<int, ID3D11ShaderResourceView*> g_faceSrvCache;

// Convert a DxLib graph handle to an imgui-compatible SRV (cached; released in Exit()).
ID3D11ShaderResourceView* faceSrv(int handle)
{
    auto it = g_faceSrvCache.find(handle);
    if(it != g_faceSrvCache.end())
        return it->second;

    auto* texture = reinterpret_cast<ID3D11Texture2D*>(const_cast<void*>(GetGraphID3D11Texture2D(handle)));
    if(texture == nullptr)
        return nullptr;

    auto* device = static_cast<ID3D11Device*>(const_cast<void*>(GetUseDirect3D11Device()));
    ID3D11ShaderResourceView* srv = nullptr;
    if(device == nullptr || FAILED(device->CreateShaderResourceView(texture, nullptr, &srv)))
        return nullptr;

    g_faceSrvCache[handle] = srv;
    return srv;
}

inline ImU32 toImU32(unsigned int color)
{
    int r = 0, g = 0, b = 0;
    GetColor2(color, &r, &g, &b);
    return IM_COL32(static_cast<ImU8>(r), static_cast<ImU8>(g), static_cast<ImU8>(b), 255);
}

inline ImFont* uiFont(float px)
{
    return (px > 200.0f) ? GetUIFontTitle() : GetUIFontHud();
}}    // namespace

bool PoyPoy_UI::Init()
{
    // 最初に1回動作する
    // ただし trueを返さなければ Initに何回も来る仕様。
    Super::Init();

    SetName("UI");

    for(int i = 0; i < UI_MAX_PLAYERS; ++i) {
        auto path = std::format("data/Game/UI/face{}.png", i + 1);
        loadFaceGraph(i, path.c_str());
    }

    return true;
}

void PoyPoy_UI::Exit()
{
    // Stage4 E1: release imgui SRV mirrors before deleting DxLib graphs
    for(auto& kv : g_faceSrvCache)
        kv.second->Release();
    g_faceSrvCache.clear();

    for(int i = 0; i < UI_MAX_PLAYERS; ++i) {
        if(players_[i].faceGraph_ >= 0) {
            DeleteGraph(players_[i].faceGraph_);
            players_[i].faceGraph_ = -1;
        }
    }

    Super::Exit();
}

void PoyPoy_UI::Update()
{
    // InGame中は GameManager の残り時間が表示元(勝敗判定と同一の時刻)。
    // GameManager 側で0以下にはならないため、ここで負数クランプする必要はない。
    if(auto* ingame = Scene::GetCurrentScene<InGame>()) {
        timer_ = ingame->GetGameManager().GetRemainingTime();

        // 枠は参加者の登録順で固定する(誰かが倒れて消えても、ほかの人の枠がずれないように)
        const int count = static_cast<int>((std::min)(ingame->GetParticipantCount(), static_cast<size_t>(UI_MAX_PLAYERS)));
        characters_.assign(count, {});
        for(int i = 0; i < count; ++i) {
            auto character      = ingame->GetParticipant(i);
            characters_[i]      = character;
            players_[i].retire_ = !character || !character->IsAlive();
            if(character) {
                players_[i].color_    = UIDraw::FromLinear(character->GetBodyColor());
                players_[i].shown_hp_ = (std::max)(players_[i].shown_hp_ - HEART_DRAIN * GetDeltaTime(), character->GetHP());
            }
        }
        return;
    }
    else {
        // タイトルなど非試合シーン: 従来どおりローカルカウント(表示のみ)
        timer_ -= GetDeltaTime();
        if(timer_ < 0.0f)
            timer_ = 0.0f;
    }

    // HP表示対象のキャラクターを毎フレーム取得(明示的なプレイヤー識別)
    // Player(人間コントローラ)を優先して 1P,2P,... 枠へ紐付け、
    // 残りの枠は従来どおりシーン順(Dummy/NPC...)で埋める
    characters_.clear();
    for(auto& player : Scene::Object::GetArray<Player>()) {
        if(characters_.size() >= UI_MAX_PLAYERS)
            break;
        characters_.push_back(player);
    }
    for(auto& character : Scene::Object::GetArray<Character>()) {
        if(characters_.size() >= UI_MAX_PLAYERS)
            break;
        if(std::dynamic_pointer_cast<Player>(character) != nullptr)
            continue;    // Player枠は上記で既に割当て済み
        characters_.push_back(character);
    }
}

void PoyPoy_UI::LateDraw()
{
    float ADJUST_X = (WINDOW_W / (float)DESIGN_W);
    float ADJUST_Y = (WINDOW_H / (float)DESIGN_H);

    // Stage4 E1: IMGUI backend path (default). DxLib path below kept for A/B.
    if(GetUIBackend() == UIBackend::IMGUI) {
        ImDrawList* dl = ImGui::GetBackgroundDrawList();
        for(int i = 0; i < UI_MAX_PLAYERS; ++i) drawPlayerPanelImGui(dl, i, ADJUST_X, ADJUST_Y);
        drawTimerImGui(dl, ADJUST_X, ADJUST_Y);
        for(int i = 0; i < UI_MAX_PLAYERS; ++i) drawPanelExtra(i);
        drawAimMarks();
        drawPlayerMarks();
        drawParamsNotice();
        return;
    }

    // Timer
    drawTimer(ADJUST_X, ADJUST_Y);

    // プレイヤーパネル
    for(int i = 0; i < UI_MAX_PLAYERS; ++i) drawPlayerPanel(i, ADJUST_X, ADJUST_Y);

    for(int i = 0; i < UI_MAX_PLAYERS; ++i) drawPanelExtra(i);
    drawAimMarks();
    drawPlayerMarks();
    drawParamsNotice();

    // フォントサイズを元に戻す
    SetFontSize(16);
}

void PoyPoy_UI::drawPanelExtra(int index)
{
    auto* ingame = Scene::GetCurrentScene<InGame>();
    if(!ingame || index >= static_cast<int>(ingame->GetParticipantCount()))
        return;

    // パネル位置は drawPlayerPanel と同じ計算(1280x720基準)
    const float panel_w = (DESIGN_W - PANEL_MARGIN * 2 - PANEL_GAP * (UI_MAX_PLAYERS - 1)) / static_cast<float>(UI_MAX_PLAYERS);
    const float px      = PANEL_MARGIN + index * (panel_w + PANEL_GAP);
    const float py      = static_cast<float>(DESIGN_H - PANEL_MARGIN - PANEL_H);

    // 当てた回数とラッキーポイント(倒れた後も表示する)
    const auto& score = ingame->GetParticipantScore(index);
    UIDraw::Text(px + panel_w - 92.0f, py + 8.0f, static_cast<float>(FONT_LABEL), COLOR_WHITE,
                 std::format("{} PT", score.direct_hits + score.lucky_points));

    // 必殺技エネルギー(1回ぶん溜まっていれば明るい色にする)
    auto character = characters_.size() > static_cast<size_t>(index) ? characters_[index].lock() : nullptr;
    if(character && character->IsAlive())
        drawHearts(index, px + PANEL_PADDING + FACE_SIZE + 14.0f, py + HEART_Y, panel_w - PANEL_PADDING * 2 - FACE_SIZE - 14.0f);

    auto psycho    = character && character->IsAlive() ? character->GetComponent<ComponentPsycho>() : nullptr;
    if(!psycho)
        return;

    const float bar_x = px + PANEL_PADDING + FACE_SIZE + 14.0f;
    const bool  ready = psycho->GetEnergy() >= psycho->GetCost();
    UIDraw::Bar(bar_x, py + PANEL_H - 22.0f, px + panel_w - PANEL_PADDING - bar_x, PSY_BAR_H, psycho->GetEnergy() / psycho->GetMaxEnergy(),
                ready ? COLOR_PSY_READY : COLOR_PSY_LOW, COLOR_PSY_BACK);
}

void PoyPoy_UI::drawHearts(int index, float x, float y, float width)
{
    auto        character = characters_[index].lock();
    const float max_hp    = character->GetMaxHP();
    const float count     = (std::max)(roundf(max_hp / HEART_HP), 1.0f);
    const float hp        = character->GetHP() / max_hp * count;                 // 残っているハートの数
    const float shown     = players_[index].shown_hp_ / max_hp * count;    // 減っていく途中のハートの数
    const float pitch     = (std::min)(HEART_SIZE + HEART_GAP, width / count);
    const float size      = pitch - HEART_GAP;
    for(int i = 0; i < static_cast<int>(count); ++i) {
        const float left = x + pitch * i;
        const float top  = y + (HEART_SIZE - size) * 0.5f;
        UIDraw::Heart(left, top, size, COLOR_HEART_BACK);
        UIDraw::Heart(left, top, size, COLOR_HEART_LOST, shown - i);
        UIDraw::Heart(left, top, size, COLOR_HEART, hp - i);
    }
}

void PoyPoy_UI::drawParamsNotice()
{
    const std::string notice = Params::GetNotice();
    if(!notice.empty())
        UIDraw::TextCenter(DESIGN_W * 0.5f, static_cast<float>(TIMER_Y), static_cast<float>(FONT_LABEL), COLOR_WHITE, notice);
}

void PoyPoy_UI::drawPlayerMarks()
{
    // 試合が決まったあとは、勝者の表示と重なるので出さない
    if(auto* ingame = Scene::GetCurrentScene<InGame>(); ingame && ingame->IsFinished())
        return;

    for(size_t i = 0; i < characters_.size(); ++i) {
        // 服の色は能力の種類で決まり、同じ色の人が並ぶことがあるので、NPCにも番号を出す
        auto player = characters_[i].lock();
        if(!player || !player->IsAlive())
            continue;

        float  x = 0.0f, y = 0.0f;
        float3 head = player->GetWorldMatrix().translate();
        head.y      = head.y + MARK_HEIGHT;
        // 持たれている間は持っている人と同じ場所にいるので、番号が重ならないよう上へずらす
        if(auto knock = player->GetComponent<ComponentKnockback>(); knock && knock->IsHeld())
            head.y = head.y + HELD_MARK_RISE;
        if(UIDraw::WorldToScreen(head, &x, &y)) {
            drawPlayerNumber(x, y - FONT_HP, i);

            // ジャスト溜めで投げたことを、番号の上に少しの間だけ出す
            auto pick_up = player->GetComponent<ComponentPickUp>();
            if(const float notice = pick_up ? pick_up->GetJustNotice() : 0.0f; notice > 0.0f) {
                const float top = y - FONT_HP - JUST_TEXT - JUST_RISE * (1.0f - notice);
                UIDraw::TextCenter(x + MARK_SHADOW, top + MARK_SHADOW, JUST_TEXT, GetColor(0, 0, 0), "JUST!");
                UIDraw::TextCenter(x, top, JUST_TEXT, COLOR_LABEL, "JUST!");
            }
        }
    }
}

void PoyPoy_UI::drawAimMarks()
{
    // 試合が決まったあとは、勝者の表示と重なるので出さない
    if(auto* ingame = Scene::GetCurrentScene<InGame>(); ingame && ingame->IsFinished())
        return;

    for(size_t i = 0; i < characters_.size(); ++i) {
        auto character = characters_[i].lock();
        auto pick_up   = character ? character->GetComponent<ComponentPickUp>() : nullptr;

        float3 point{0.0f, 0.0f, 0.0f};
        if(!pick_up || !pick_up->GetAimPoint(&point))
            continue;
        if(pick_up->IsAimLanding())
            UIDraw::GroundMark(point, AIM_RADIUS, UIDraw::PlayerColor(i));

        // 誰のカーソルか分かるよう、投げる人から飛ぶ道筋どおりの矢印を伸ばし、手前に番号を付ける
        std::vector<float3> path(AIM_PATH_POINTS);
        for(int k = 0; k < AIM_PATH_POINTS; ++k) pick_up->GetAimPoint(&path[k], k / static_cast<float>(AIM_PATH_POINTS - 1));
        UIDraw::ArrowPath(path, UIDraw::PlayerColor(i), pick_up->IsPsychoAiming());

        float x = 0.0f, y = 0.0f;
        if(UIDraw::WorldToScreen(point + float3(0.0f, 0.0f, AIM_RADIUS), &x, &y))
            drawPlayerNumber(x, y + AIM_NUMBER_GAP, i);
    }
}

void PoyPoy_UI::drawTimer(float adjust_x, float adjust_y)
{
    int x = static_cast<int>(TIMER_X * adjust_x);
    int y = static_cast<int>(TIMER_Y * adjust_y);
    int w = static_cast<int>(TIMER_W * adjust_x);
    int h = static_cast<int>(TIMER_H * adjust_y);

    // パネル
    DrawRoundRect(x, y, x + w, y + h, 12, 12, COLOR_PANEL, TRUE);
    DrawRoundRect(x, y, x + w, y + h, 12, 12, COLOR_PANEL_LINE, FALSE);

    // 残り時間 (MM:SS)
    int  total = static_cast<int>(timer_);
    int  min   = total / 60;
    int  sec   = total % 60;
    auto text  = std::format("{:02d}:{:02d}", min, sec);

    SetFontSize(static_cast<int>(FONT_TIME * adjust_x));
    DrawString(x + static_cast<int>(16 * adjust_x), y + static_cast<int>(8 * adjust_y), text.c_str(), COLOR_TIME, COLOR_PANEL);

    // "TIME" 表示
    SetFontSize(static_cast<int>(FONT_LABEL * adjust_x));
    DrawString(x + static_cast<int>(16 * adjust_x), y + static_cast<int>(50 * adjust_y), "TIME", COLOR_TIME_CAP, COLOR_PANEL);
}

void PoyPoy_UI::drawPlayerPanel(int index, float adjust_x, float adjust_y)
{
    int panel_w = (WINDOW_W - static_cast<int>(PANEL_MARGIN * adjust_x) * 2 - static_cast<int>(PANEL_GAP * adjust_x) * (UI_MAX_PLAYERS - 1)) / UI_MAX_PLAYERS;
    int panel_h = static_cast<int>(PANEL_H * adjust_y);

    int px = static_cast<int>(PANEL_MARGIN * adjust_x) + index * (panel_w + static_cast<int>(PANEL_GAP * adjust_x));
    int py = WINDOW_H - static_cast<int>(PANEL_MARGIN * adjust_y) - panel_h;

    const PlayerUI& player = players_[index];

    // パネル
    DrawRoundRect(px, py, px + panel_w, py + panel_h, 14, 14, COLOR_PANEL, TRUE);
    DrawRoundRect(px, py, px + panel_w, py + panel_h, 14, 14, COLOR_PANEL_LINE, FALSE);

    // プレイヤー番号
    SetFontSize(static_cast<int>(FONT_LABEL * adjust_x));
    auto label = std::format("{}P", index + 1);
    DrawString(px + static_cast<int>(PANEL_PADDING * adjust_x), py + static_cast<int>(8 * adjust_y), label.c_str(), COLOR_LABEL, COLOR_PANEL);

    // 顔アイコン
    int face_size = static_cast<int>(FACE_SIZE * adjust_x);
    int face_x    = px + static_cast<int>(PANEL_PADDING * adjust_x);
    int face_y    = py + static_cast<int>(34 * adjust_y);
    drawFace(face_x, face_y, face_size, player.color_, player.retire_, player.faceGraph_);

    // リタイア表示(体力のハートは drawHearts で描く)
    int info_x = face_x + face_size + static_cast<int>(14 * adjust_x);
    int info_y = face_y;

    if(player.retire_) {
        // リタイアは文字と×表示
        SetFontSize(static_cast<int>(FONT_RETIRE * adjust_x));
        DrawString(info_x, info_y, "RETIRE!", COLOR_RETIRE, COLOR_PANEL);
    }
}

void PoyPoy_UI::drawFace(int x, int y, int size, unsigned int color, bool retire, int faceGraph)
{
    if(faceGraph >= 0) {
        DrawExtendGraph(x, y, x + size, y + size, faceGraph, TRUE);
    }
    else {
        // 顔アイコン
        DrawRoundRect(x, y, x + size, y + size, size / 6, size / 6, color, TRUE);

        // 目
        int eye = size / 9;
        DrawCircle(x + size / 2 - eye * 2, y + size / 2 - eye, eye, COLOR_WHITE, TRUE);
        DrawCircle(x + size / 2 + eye * 2, y + size / 2 - eye, eye, COLOR_WHITE, TRUE);

        // 口
        int mx = x + size / 2;
        int my = y + size / 2 + eye * 2;
        DrawOval(mx, my, size / 5, size / 10, COLOR_WHITE, TRUE);
    }

    if(retire) {
        // リタイアは×を表示
        int m = size / 8;
        DrawLine(x + m, y + m, x + size - m, y + size - m, COLOR_RETIRE, 4);
        DrawLine(x + size - m, y + m, x + m, y + size - m, COLOR_RETIRE, 4);
    }
}

bool PoyPoy_UI::loadFaceGraph(int index, const char* path)
{
    int handle = LoadGraph(path);
    if(handle >= 0) {
        players_[index].faceGraph_ = handle;
        return true;
    }
    return false;
}

void PoyPoy_UI::GUI()
{
    Super::GUI();

    ImGui::DragFloat(u8"残り時間(秒)", &timer_, 1.0f, 0.0f, 3600.0f);

    for(int i = 0; i < UI_MAX_PLAYERS; ++i) {
        std::string name = std::format("{}P", i + 1);
        if(ImGui::TreeNode(name.c_str())) {
            if(i < static_cast<int>(characters_.size())) {
                if(auto character = characters_[i].lock()) {
                    ImGui::Text(u8"HP %.0f / %.0f", character->GetHP(), character->GetMaxHP());
                }
                else {
                    ImGui::Text(u8"HP - / -");
                }
            }
            else {
                ImGui::Text(u8"HP - / -");
            }
            ImGui::Checkbox(u8"リタイア", &players_[i].retire_);
            ImGui::TreePop();
        }
    }
}

//---------------------------------------------------------------------------
//!	Stage4 E1 ImGui background draw list UI (IMGUI backend path)
//---------------------------------------------------------------------------
void PoyPoy_UI::drawTimerImGui(ImDrawList* dl, float adjust_x, float adjust_y)
{
    const ImVec2 vp = ImGuiViewportOrigin();
    float x = TIMER_X * adjust_x + vp.x;
    float y = TIMER_Y * adjust_y + vp.y;
    float w = TIMER_W * adjust_x;
    float h = TIMER_H * adjust_y;

    // Panel fill + border (same geometry/colors as DxLib path)
    dl->AddRectFilled(ImVec2(x, y), ImVec2(x + w, y + h), toImU32(COLOR_PANEL), 12.0f);
    dl->AddRect(ImVec2(x, y), ImVec2(x + w, y + h), toImU32(COLOR_PANEL_LINE), 12.0f, 0, 1.0f);

    // Remaining time (MM:SS)
    int  total = static_cast<int>(timer_);
    int  min   = total / 60;
    int  sec   = total % 60;
    auto text  = std::format("{:02d}:{:02d}", min, sec);

    float fs_time = FONT_TIME * adjust_x;
    dl->AddText(uiFont(fs_time), fs_time, ImVec2(x + 16.0f * adjust_x, y + 8.0f * adjust_y), toImU32(COLOR_TIME), text.c_str());

    // "TIME" label
    float fs_label = FONT_LABEL * adjust_x;
    dl->AddText(uiFont(fs_label), fs_label, ImVec2(x + 16.0f * adjust_x, y + 50.0f * adjust_y), toImU32(COLOR_TIME_CAP), "TIME");
}

void PoyPoy_UI::drawPlayerPanelImGui(ImDrawList* dl, int index, float adjust_x, float adjust_y)
{
    const ImVec2 vp = ImGuiViewportOrigin();
    float panel_w = (static_cast<float>(WINDOW_W) - PANEL_MARGIN * adjust_x * 2.0f - PANEL_GAP * adjust_x * (UI_MAX_PLAYERS - 1)) / UI_MAX_PLAYERS;
    float panel_h = PANEL_H * adjust_y;

    float px = PANEL_MARGIN * adjust_x + index * (panel_w + PANEL_GAP * adjust_x) + vp.x;
    float py = static_cast<float>(WINDOW_H) - PANEL_MARGIN * adjust_y - panel_h + vp.y;

    const PlayerUI& player = players_[index];

    // Panel fill + border
    dl->AddRectFilled(ImVec2(px, py), ImVec2(px + panel_w, py + panel_h), toImU32(COLOR_PANEL), 14.0f);
    dl->AddRect(ImVec2(px, py), ImVec2(px + panel_w, py + panel_h), toImU32(COLOR_PANEL_LINE), 14.0f, 0, 1.0f);

    // Player number
    float  fs_label = FONT_LABEL * adjust_x;
    auto   label    = std::format("{}P", index + 1);
    dl->AddText(uiFont(fs_label), fs_label, ImVec2(px + PANEL_PADDING * adjust_x, py + 8.0f * adjust_y), toImU32(COLOR_LABEL), label.c_str());

    // Face icon
    float face_size = FACE_SIZE * adjust_x;
    float face_x    = px + PANEL_PADDING * adjust_x;
    float face_y    = py + 34.0f * adjust_y;
    drawFaceImGui(dl, face_x, face_y, face_size, player.color_, player.retire_, player.faceGraph_);

    // RETIRE (the hearts are drawn by drawHearts)
    float info_x = face_x + face_size + 14.0f * adjust_x;
    float info_y = face_y;

    if(player.retire_) {
        float fs = FONT_RETIRE * adjust_x;
        dl->AddText(uiFont(fs), fs, ImVec2(info_x, info_y), toImU32(COLOR_RETIRE), "RETIRE!");
    }
}

void PoyPoy_UI::drawFaceImGui(ImDrawList* dl, float x, float y, float size, unsigned int color, bool retire, int faceGraph)
{
    auto drawRetireMark = [&] {
        float m = size / 8.0f;
        dl->AddLine(ImVec2(x + m, y + m), ImVec2(x + size - m, y + size - m), toImU32(COLOR_RETIRE), 4.0f);
        dl->AddLine(ImVec2(x + size - m, y + m), ImVec2(x + m, y + size - m), toImU32(COLOR_RETIRE), 4.0f);
    };

    if(faceGraph >= 0) {
        if(ID3D11ShaderResourceView* srv = faceSrv(faceGraph)) {
            dl->AddImage(reinterpret_cast<ImTextureID>(srv), ImVec2(x, y), ImVec2(x + size, y + size));
            if(retire)
                drawRetireMark();
            return;
        }
    }

    // Primitive face fallback (data/Game/UI/face*.png not shipped -> this is the live path)
    dl->AddRectFilled(ImVec2(x, y), ImVec2(x + size, y + size), toImU32(color), size / 6.0f);

    float eye = size / 9.0f;
    dl->AddCircleFilled(ImVec2(x + size / 2.0f - eye * 2.0f, y + size / 2.0f - eye), eye, toImU32(COLOR_WHITE));
    dl->AddCircleFilled(ImVec2(x + size / 2.0f + eye * 2.0f, y + size / 2.0f - eye), eye, toImU32(COLOR_WHITE));

    // Mouth: DxLib DrawOval(cx,cy,size/5,size/10) approximated with a capsule
    // (AddEllipseFilled does not exist in the vendored imgui 1.89.6 snapshot)
    float mx = x + size / 2.0f;
    float my = y + size / 2.0f + eye * 2.0f;
    dl->AddRectFilled(ImVec2(mx - size / 10.0f, my - size / 20.0f), ImVec2(mx + size / 10.0f, my + size / 20.0f), toImU32(COLOR_WHITE), size / 20.0f);

    if(retire)
        drawRetireMark();
}

}    // namespace PoyPoy
