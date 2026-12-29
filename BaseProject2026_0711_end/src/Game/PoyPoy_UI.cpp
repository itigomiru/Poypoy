//---------------------------------------------------------------------------
//!	@file	PoyPoy_UI.cpp
//! @brief	PoyPoy_UI
//---------------------------------------------------------------------------
#include "PoyPoy_UI.h"
#include "InGame.h"
#include "PoyPoy_Player.h"
#include "PoyPoy_UIDraw.h"
#include "PoyPoy_MatchSetup.h"
#include "PoyPoy_Params.h"
#include "Component/ComponentPickUp.h"
#include "Component/ComponentDodge.h"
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
constexpr float DESIGN_W = 1280.0f;
constexpr float DESIGN_H = 720.0f;

constexpr float TIMER_W    = 168.0f;    //!< 残り時間の枠の幅
constexpr float TIMER_H    = 58.0f;     //!< 残り時間の枠の高さ
constexpr float TIMER_Y    = 12.0f;     //!< 残り時間の枠の上端
constexpr float TIMER_TEXT = 46.0f;     //!< 残り時間の文字の大きさ
constexpr float TIME_WARN  = 30.0f;     //!< 残り時間を黄色にする秒数
constexpr float TIME_LAST  = 10.0f;     //!< 残り時間を赤くして、1秒ごとに大きくする秒数
constexpr float TIME_POP   = 0.18f;     //!< 残りわずかなとき、1秒ごとに大きくする割合
constexpr float NOTICE_Y   = 78.0f;     //!< 調整用ファイルのお知らせの上端

constexpr float PANEL_MARGIN  = 24.0f;     //!< 枠と画面の端のすき間
constexpr float PANEL_GAP     = 16.0f;     //!< 枠どうしのすき間
constexpr float PANEL_H       = 102.0f;    //!< 枠の高さ
constexpr float PANEL_W       = (DESIGN_W - PANEL_MARGIN * 2.0f - PANEL_GAP * (UI_MAX_PLAYERS - 1)) / UI_MAX_PLAYERS;    //!< 枠の幅
constexpr float PANEL_PADDING = 14.0f;     //!< 枠の内側の余白
constexpr float FACE_SIZE     = 58.0f;     //!< 顔アイコンの大きさ
constexpr float CIRCLE_RATE   = 0.68f;     //!< 必殺技が満タンのときの魔法陣の半径(顔アイコンの大きさに対する割合)
constexpr float INFO_X        = 88.0f;     //!< 体力などの左端(枠の左端から)
constexpr float HEART_Y       = 36.0f;     //!< ハートの上端(枠の上端から)
constexpr float PSY_Y         = 64.0f;     //!< 必殺技の名前の上端(枠の上端から)
constexpr float PSY_BAR_Y     = 83.0f;     //!< 必殺技のゲージの上端(枠の上端から)
constexpr float PSY_BAR_H     = 9.0f;      //!< 必殺技のゲージの高さ
constexpr float FONT_NUMBER   = 26.0f;     //!< プレイヤー番号の文字の大きさ
constexpr float FONT_POINT    = 28.0f;     //!< 得点の文字の大きさ
constexpr float FONT_SMALL    = 16.0f;     //!< 小さい文字の大きさ
constexpr float FONT_NOTICE   = 22.0f;     //!< お知らせの文字の大きさ
constexpr float FONT_KO       = 38.0f;     //!< 倒れたときの文字の大きさ

constexpr float HURT_TIME  = 0.35f;    //!< ダメージを受けて枠が光る時間(秒)
constexpr float HURT_SHAKE = 5.0f;     //!< ダメージを受けて枠が揺れる幅
constexpr float HURT_SPEED = 70.0f;    //!< ダメージを受けて枠が揺れる速さ
constexpr float POP_TIME   = 0.3f;     //!< 得点が増えて数字が大きくなる時間(秒)
constexpr float POP_SIZE   = 0.5f;     //!< 得点が増えて数字が大きくなる割合
constexpr float LOW_HP     = 0.3f;     //!< 体力がこの割合以下になったら、ハートを点滅させる
constexpr float PULSE      = 7.0f;     //!< 点滅の速さ

const Param HEART_HP("UI", "HeartHP", 20.0f, 1.0f);           //!< ハート1つぶんの体力(人によって半端が出ないよう、近い数に合わせる)
const Param HEART_DRAIN("UI", "HeartDrain", 30.0f, 1.0f);    //!< 減ったぶんのハートが消えていく速さ(1秒あたりの体力)
constexpr float HEART_SIZE = 25.0f;    //!< ハートの幅(数が多いときは、枠に収まるよう小さくする)
constexpr float HEART_GAP  = 3.0f;     //!< ハートの間のすき間

constexpr float MARK_TEXT   = 22.0f;    //!< 頭上の札の文字の大きさ
constexpr float MARK_TOP    = 36.0f;    //!< 頭上の札を出す、一番上の高さ
constexpr float AIM_RADIUS  = 7.0f;     //!< 落下地点の目印の半径(ワールド座標)
constexpr int   AIM_PATH_POINTS = 24;  //!< 飛ぶ道筋の矢印を作る点の数
constexpr float DODGE_W     = 38.0f;    //!< 前転の待ち時間のゲージの幅
constexpr float DODGE_H     = 6.0f;     //!< 前転の待ち時間のゲージの高さ
constexpr float DODGE_GAP   = 4.0f;     //!< 番号の札の先から、前転の待ち時間のゲージまでの間隔
constexpr float LOCK_HEIGHT = 7.0f;     //!< 狙っている相手に出すカーソルの高さ(足元から。ワールド座標)
constexpr float LOCK_RADIUS = 44.0f;    //!< 狙っている相手に出すカーソルの半径
constexpr float LOCK_STEP   = 9.0f;     //!< 同じ相手を何人かで狙ったときに、カーソルを広げる幅
constexpr float AIM_NUMBER_GAP  = 4.0f;    //!< 落下地点の目印と番号のすき間
constexpr float JUST_TEXT   = 40.0f;    //!< ジャスト溜めの文字の大きさ
constexpr float JUST_RISE   = 40.0f;    //!< ジャスト溜めの文字が、消えるまでに上がる高さ
constexpr float MARK_HEIGHT = 34.0f;    //!< 1P/2Pの目印を出す高さ(足元から。頭上に持った物より上)
constexpr float HELD_MARK_RISE = 12.0f;    //!< 持たれている間、番号を上へずらす高さ

//! @brief 0～1の間をなめらかに往復する値の取得
float Pulse(float time)
{
    return 0.5f + 0.5f * sinf(time * PULSE);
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
}    // namespace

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
    const float dt  = GetDeltaTime();
    time_          += dt;
    if(auto* ingame = Scene::GetCurrentScene<InGame>()) {
        timer_ = ingame->GetGameManager().GetRemainingTime();

        // 枠は参加者の登録順で固定する(誰かが倒れて消えても、ほかの人の枠がずれないように)
        const int count = static_cast<int>((std::min)(ingame->GetParticipantCount(), static_cast<size_t>(UI_MAX_PLAYERS)));
        characters_.assign(count, {});
        for(int i = 0; i < count; ++i) {
            auto character      = ingame->GetParticipant(i);
            characters_[i]      = character;

            // 得点が増えたら数字を、体力が減ったら枠を、少しの間だけ目立たせる
            const auto& score = ingame->GetParticipantScore(i);
            const int   point = score.direct_hits + score.lucky_points;
            players_[i].hurt_ = (std::max)(players_[i].hurt_ - dt, 0.0f);
            players_[i].pop_  = point > players_[i].last_pt_ ? POP_TIME : (std::max)(players_[i].pop_ - dt, 0.0f);
            players_[i].last_pt_ = point;
            players_[i].retire_ = !character || !character->IsAlive();
            if(character) {
                players_[i].color_    = UIDraw::FromLinear(character->GetBodyColor());
                players_[i].shown_hp_ = (std::max)(players_[i].shown_hp_ - HEART_DRAIN * dt, character->GetHP());
                if(character->GetHP() < players_[i].last_hp_)
                    players_[i].hurt_ = HURT_TIME;
                players_[i].last_hp_ = character->GetHP();
            }
        }
        return;
    }
    else {
        // タイトルなど非試合シーン: 従来どおりローカルカウント(表示のみ)
        timer_ -= dt;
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
    // 頭上の札などは、枠の下に隠れるよう先に描く
    drawAimMarks();
    drawPlayerMarks();
    for(int i = 0; i < UI_MAX_PLAYERS; ++i) drawPlayerPanel(i);
    drawTimer();
    drawParamsNotice();

    // フォントサイズを元に戻す
    SetFontSize(16);
}

void PoyPoy_UI::drawPlayerPanel(int index)
{
    const PlayerUI& player = players_[index];
    const u32       white  = GetColor(255, 255, 255);
    const u32       gray   = GetColor(176, 166, 214);
    const u32       color  = player.retire_ ? GetColor(140, 132, 170) : UIDraw::PlayerColor(index);
    const float     hurt   = player.hurt_ / HURT_TIME;

    // ダメージを受けたら、枠を揺らして赤く光らせる
    const float x = PANEL_MARGIN + index * (PANEL_W + PANEL_GAP) + sinf(time_ * HURT_SPEED) * HURT_SHAKE * hurt;
    const float y = DESIGN_H - PANEL_MARGIN - PANEL_H;
    UIDraw::Panel(x, y, PANEL_W, PANEL_H, UIDraw::Mix(color, white, hurt));
    if(hurt > 0.0f)
        UIDraw::Box(x, y, PANEL_W, PANEL_H, GetColor(255, 60, 60), 0.45f * hurt);

    const float left  = x + INFO_X;
    const float right = x + PANEL_W - PANEL_PADDING;
    // 必殺技が満タンの間は、紋章のまわりに技の色の魔法陣を回す
    auto character = index < static_cast<int>(characters_.size()) ? characters_[index].lock() : nullptr;
    auto psycho    = character ? character->GetComponent<ComponentPsycho>() : nullptr;
    if(psycho && !player.retire_ && psycho->CanUse())
        UIDraw::MagicCircle(x + PANEL_PADDING + 4.0f + FACE_SIZE * 0.5f, y + PANEL_H * 0.5f, FACE_SIZE * CIRCLE_RATE, UIDraw::FromLinear(ComponentPsycho::GetTypeColor(psycho->GetType())), 0.85f, 0.9f);
    drawFace(x + PANEL_PADDING + 4.0f, y + (PANEL_H - FACE_SIZE) * 0.5f, FACE_SIZE, player.color_, player.retire_, player.faceGraph_);
    UIDraw::Text(left, y + 6.0f, FONT_NUMBER, color, std::format("{}P", index + 1));
    if(!MatchSetup::Get().entries[index].joined)
        UIDraw::Text(left + 42.0f, y + 14.0f, FONT_SMALL, gray, "NPC");

    // 当てた回数とラッキーポイント(倒れた後も表示する)
    const float pop = player.pop_ / POP_TIME;
    UIDraw::TextRight(right, y + 14.0f, FONT_SMALL, gray, "PT");
    const float point = FONT_POINT * (1.0f + POP_SIZE * pop);
    UIDraw::TextRight(right - 32.0f, y + 5.0f + FONT_POINT - point, point, UIDraw::Mix(white, GetColor(255, 200, 40), pop), std::to_string(player.last_pt_));

    if(player.retire_) {
        UIDraw::Text(left, y + 42.0f, FONT_KO, GetColor(200, 90, 100), "K.O.");
        return;
    }

    if(!character)
        return;
    drawHearts(index, left, y + HEART_Y, right - left);

    // 必殺技のエネルギー(満タンになったら、名前とゲージを技の色で光らせる)
    if(!psycho)
        return;
    const bool ready = psycho->CanUse();
    const u32  type  = UIDraw::FromLinear(ComponentPsycho::GetTypeColor(psycho->GetType()));
    const u32  glow  = UIDraw::Mix(type, white, ready ? 0.6f * Pulse(time_) : 0.0f);
    UIDraw::Text(left, y + PSY_Y, FONT_SMALL, ready ? glow : gray, ComponentPsycho::GetTypeName(psycho->GetType()));
    if(ready)
        UIDraw::TextRight(right, y + PSY_Y, FONT_SMALL, glow, "READY!");
    UIDraw::Bar(left, y + PSY_BAR_Y, right - left, PSY_BAR_H, psycho->GetEnergy() / psycho->GetMaxEnergy(), ready ? glow : UIDraw::Mix(type, GetColor(16, 20, 50), 0.45f),
                GetColor(40, 28, 82));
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
    const bool  low       = character->GetHP() <= max_hp * LOW_HP;
    const u32   color     = UIDraw::Mix(GetColor(255, 70, 90), GetColor(255, 220, 220), low ? Pulse(time_) : 0.0f);
    for(int i = 0; i < static_cast<int>(count); ++i) {
        const float left = x + pitch * i;
        const float top  = y + (HEART_SIZE - size) * 0.5f;
        UIDraw::Heart(left, top, size, GetColor(62, 46, 104));
        UIDraw::Heart(left, top, size, GetColor(255, 240, 200), shown - i);
        UIDraw::Heart(left, top, size, color, hp - i);
        if(hp > i)
            UIDraw::HeartGlint(left, top, size);
    }
}

void PoyPoy_UI::drawTimer()
{
    const u32 white  = GetColor(255, 255, 255);
    const u32 yellow = GetColor(255, 200, 40);
    const u32 red    = GetColor(255, 70, 70);

    // 終わりが近いことを色で知らせ、最後は1秒ごとに数字を大きくする
    const bool  last  = timer_ <= TIME_LAST;
    const u32   color = last ? red : timer_ <= TIME_WARN ? yellow : white;
    const float beat  = last && timer_ > 0.0f ? timer_ - floorf(timer_) : 0.0f;
    const float size  = TIMER_TEXT * (1.0f + TIME_POP * beat * beat);
    const int   total = static_cast<int>(timer_);
    UIDraw::Panel((DESIGN_W - TIMER_W) * 0.5f, TIMER_Y, TIMER_W, TIMER_H, last ? red : timer_ <= TIME_WARN ? yellow : GetColor(236, 204, 128));
    UIDraw::TextCenter(DESIGN_W * 0.5f, TIMER_Y + (TIMER_H - size) * 0.5f, size, color, std::format("{}:{:02d}", total / 60, total % 60));
}

void PoyPoy_UI::drawParamsNotice()
{
    const std::string notice = Params::GetNotice();
    if(!notice.empty())
        UIDraw::TextCenterShadow(DESIGN_W * 0.5f, NOTICE_Y, FONT_NOTICE, GetColor(255, 255, 255), notice);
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
            // 画面の上へはみ出したり、残り時間の枠に隠れたりしないよう、下げて出す
            const bool under_timer = fabsf(x - DESIGN_W * 0.5f) < TIMER_W * 0.5f + MARK_TEXT;
            y                      = (std::max)(y, MARK_TOP + (under_timer ? TIMER_Y + TIMER_H : 0.0f));
            UIDraw::Tag(x, y, MARK_TEXT, UIDraw::PlayerColor(i), std::format("{}P", i + 1));

            // 前転のあと、次にできるようになるまでの間だけ、番号の下に短いゲージを出す
            if(auto dodge = player->GetComponent<ComponentDodge>(); dodge && dodge->GetReadyRate() < 1.0f)
                UIDraw::Bar(x - DODGE_W * 0.5f, y + DODGE_GAP, DODGE_W, DODGE_H, dodge->GetReadyRate(), GetColor(140, 226, 255), GetColor(24, 18, 58));

            // ジャスト溜めで投げたことを、番号の上に少しの間だけ出す
            auto pick_up = player->GetComponent<ComponentPickUp>();
            if(const float notice = pick_up ? pick_up->GetJustNotice() : 0.0f; notice > 0.0f)
                UIDraw::TextCenterShadow(x, y - MARK_TEXT - JUST_TEXT - JUST_RISE * (1.0f - notice), JUST_TEXT, GetColor(255, 200, 40), "JUST!");
        }
    }
}

void PoyPoy_UI::drawAimMarks()
{
    // 試合が決まったあとは、勝者の表示と重なるので出さない
    if(auto* ingame = Scene::GetCurrentScene<InGame>(); ingame && ingame->IsFinished())
        return;

    std::vector<std::shared_ptr<Character>> locked;    // すでにカーソルを出した相手(同じ人が何度も狙われたら、その数だけ入る)
    for(size_t i = 0; i < characters_.size(); ++i) {
        auto character = characters_[i].lock();
        auto pick_up   = character ? character->GetComponent<ComponentPickUp>() : nullptr;

        float3 point{0.0f, 0.0f, 0.0f};
        if(!pick_up || !pick_up->GetAimPoint(&point))
            continue;

        // 相手を追う必殺技は、狙っている相手にカーソルを重ねる。同じ相手を何人かで狙ったら、外側へずらす
        if(auto target = pick_up->GetAimTarget()) {
            float x = 0.0f, y = 0.0f;
            if(UIDraw::WorldToScreen(target->GetWorldMatrix().translate() + float3(0.0f, LOCK_HEIGHT, 0.0f), &x, &y)) {
                const auto  rank   = static_cast<float>(std::count(locked.begin(), locked.end(), target));
                const float radius = LOCK_RADIUS + LOCK_STEP * rank;
                UIDraw::LockOn(x, y, radius, UIDraw::PlayerColor(i));
                UIDraw::TextCenterShadow(x, y + LOCK_RADIUS + LOCK_STEP * 2.0f + MARK_TEXT * rank, MARK_TEXT, UIDraw::PlayerColor(i), std::format("{}P", i + 1));
            }
            locked.push_back(target);
            continue;
        }

        if(pick_up->IsAimLanding())
            UIDraw::GroundMark(point, AIM_RADIUS, UIDraw::PlayerColor(i));

        // 誰のカーソルか分かるよう、投げる人から飛ぶ道筋どおりの矢印を伸ばし、手前に番号を付ける
        std::vector<float3> path(AIM_PATH_POINTS);
        for(int k = 0; k < AIM_PATH_POINTS; ++k) pick_up->GetAimPoint(&path[k], k / static_cast<float>(AIM_PATH_POINTS - 1));
        UIDraw::ArrowPath(path, UIDraw::PlayerColor(i), pick_up->IsPsychoAiming());

        float x = 0.0f, y = 0.0f;
        if(UIDraw::WorldToScreen(point + float3(0.0f, 0.0f, AIM_RADIUS), &x, &y))
            UIDraw::TextCenterShadow(x, y + AIM_NUMBER_GAP, MARK_TEXT, UIDraw::PlayerColor(i), std::format("{}P", i + 1));
    }
}

void PoyPoy_UI::drawFace(float x, float y, float size, unsigned int color, bool retire, int faceGraph)
{
    // 画像がなければ、体の色の紋章を描く
    if(faceGraph < 0) {
        UIDraw::Emblem(x, y, size, color, retire);
        return;
    }

    const float scale_x = WINDOW_W / DESIGN_W;
    const float scale_y = WINDOW_H / DESIGN_H;
    const int   bright  = retire ? 90 : 255;    // 倒れたら暗くする
    if(GetUIBackend() == UIBackend::IMGUI) {
        const ImVec2 origin = ImGuiViewportOrigin();
        if(ID3D11ShaderResourceView* srv = faceSrv(faceGraph))
            ImGui::GetBackgroundDrawList()->AddImage(reinterpret_cast<ImTextureID>(srv), ImVec2(x * scale_x + origin.x, y * scale_y + origin.y),
                                                     ImVec2((x + size) * scale_x + origin.x, (y + size) * scale_y + origin.y), ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f),
                                                     IM_COL32(bright, bright, bright, 255));
        return;
    }
    SetDrawBright(bright, bright, bright);
    DrawExtendGraph(static_cast<int>(x * scale_x), static_cast<int>(y * scale_y), static_cast<int>((x + size) * scale_x), static_cast<int>((y + size) * scale_y), faceGraph, TRUE);
    SetDrawBright(255, 255, 255);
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

}    // namespace PoyPoy
