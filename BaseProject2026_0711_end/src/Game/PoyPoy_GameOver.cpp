//---------------------------------------------------------------------------
//!	@file	PoyPoy_GameOver.cpp
//! @brief	PoyPoy_GameOver
//---------------------------------------------------------------------------
#include "PoyPoy_GameOver.h"
#include "PoyPoy_KeyBinds.h"
#include "InGame.h"
#include "GameManager.h"

#include <System/Scene.h>
#include <array>
#include "PoyPoy_MenuStage.h"
#include "PoyPoy_Sound.h"
#include "PoyPoy_Title.h"
#include "PoyPoy_Transition.h"
#include "PoyPoy_UIDraw.h"

namespace PoyPoy {

namespace {

//! @brief 直近の試合結果の表示行を作る(結果なしなら空文字)
//! @return 結果行テキスト(ASCIIのみ。imguiフォントのグリフ範囲内)
std::string FormatMatchResultLine()
{
    const GameManager::MatchResult& result = GameManager::GetLastResult();
    if(!result.valid)
        return std::string();

    if(result.winner_id != GameManager::InvalidPlayerID)
        return "Winner: " + result.winner_name;
    if(result.time_up)
        return "Time Up - Draw";
    return "Draw";
}

constexpr float SHOW_TIME      = 12.0f;    //!< 結果を表示する時間(秒)
constexpr float SKIP_WAIT_TIME = 1.0f;     //!< SPACEで飛ばせるようになるまでの時間(秒)

constexpr float TABLE_X     = 190.0f;    //!< 成績表の左端(引き分けのとき)
constexpr float TABLE_WIN_X = 350.0f;    //!< 成績表の左端(勝者を左に立たせるとき)
constexpr float TABLE_Y     = 330.0f;    //!< 成績表の上端
constexpr float TABLE_W     = 900.0f;    //!< 成績表の幅
constexpr float TABLE_ROW_H = 52.0f;     //!< 成績表の1行の高さ
constexpr float TABLE_TEXT  = 28.0f;     //!< 成績表の文字の高さ

const float3    WINNER_POSITION = {-34.0f, 0.0f, -18.0f};    //!< 勝者を立たせる位置(成績表の左)
constexpr float CHEER_START     = 0.4f;     //!< 勝者が両腕を挙げ始める時間(秒)
constexpr float CHEER_FADE      = 0.35f;    //!< 両腕を挙げきるまでの時間(秒)
constexpr float CHEER_POSE_TIME = 1.46f;    //!< 持ち上げアニメーションの中で、両腕が一番高く挙がる時刻(秒)
const std::vector<std::string> CHEER_JOINTS = {"mixamorig:Spine"};    //!< 両腕を挙げるときに固定する関節

//! @brief 全参加者の成績表を描く
void DrawStandings()
{
    const auto& result = GameManager::GetLastResult();
    if(!result.valid)
        return;

    const float table_x = result.winner_id != GameManager::InvalidPlayerID ? TABLE_WIN_X : TABLE_X;

    const u32 white  = GetColor(255, 255, 255);
    const u32 gray   = GetColor(236, 204, 128);
    const u32 yellow = GetColor(255, 200, 40);

    // 列の中央位置(名前・命中・ラッキー・順位・合計)
    constexpr float COLUMNS[] = {150.0f, 370.0f, 520.0f, 670.0f, 810.0f};
    auto drawRow = [&](float y, u32 color, const std::array<std::string, std::size(COLUMNS)>& cells) {
        for(size_t i = 0; i < cells.size(); ++i) UIDraw::TextCenter(table_x + COLUMNS[i], y, TABLE_TEXT, color, cells[i]);
    };

    UIDraw::Panel(table_x, TABLE_Y, TABLE_W, TABLE_ROW_H * (result.standings.size() + 1) + 16.0f, yellow);

    float y = TABLE_Y + 12.0f;
    drawRow(y, gray, {"NAME", "HIT", "LUCKY", "ROUND", "TOTAL"});
    for(const auto& s : result.standings) {
        y += TABLE_ROW_H;
        if(s.id == result.winner_id)
            UIDraw::Box(table_x + 14.0f, y - 6.0f, TABLE_W - 24.0f, TABLE_ROW_H - 6.0f, yellow, 0.2f);
        drawRow(y, s.id == result.winner_id ? yellow : white,
                {s.name, std::to_string(s.direct_points), std::to_string(s.lucky_points), std::to_string(s.round_points), std::to_string(s.Total())});
    }
}

}    // namespace

bool PoyPoy_GameOver::Init()
{
    // 最初に1回動作する
    // ただし trueを返さなければ Initに何回も来る仕様。
    MenuStage::Create(false);

    winner_.reset();
    cheered_           = false;
    const auto& result = GameManager::GetLastResult();
    if(result.valid && result.winner_id != GameManager::InvalidPlayerID)
        winner_ = MenuStage::AddCharacter(WINNER_POSITION, result.winner_color);
    Sound::PlayBgm(Sound::BGM::Result);
    return true;
}

void PoyPoy_GameOver::Update()
{
    if(auto model = winner_.lock(); model && !cheered_ && GetSceneTime() >= CHEER_START) {
        cheered_ = true;
        model->HoldPose("PickUp", CHEER_POSE_TIME, CHEER_JOINTS, CHEER_FADE);
    }

    // 成績を読む時間を取りつつ、少し待てば決定キーで飛ばせる(試合中の連打で飛ばさないように)
    const bool skip = GetSceneTime() >= SKIP_WAIT_TIME && MatchSetup::FindPressedDevice() != MatchSetup::DEVICES;
    if(skip || GetSceneTime() >= SHOW_TIME)
        Transition::To(Scene::GetScene<PoyPoy_Title>());
}

void PoyPoy_GameOver::LateDraw()
{
    const u32 white = GetColor(255, 255, 255);
    UIDraw::TextCenterShadow(static_cast<float>(x_), static_cast<float>(y_), static_cast<float>(size_), white, "GameOver");

    // 勝敗結果行(GameManager の直近試合結果。ASCIIのみ=HUDフォントグリフ範囲)
    UIDraw::TextCenterShadow(static_cast<float>(x_), static_cast<float>(y_ + size_ + 6), 60.0f, GetColor(255, 200, 40), FormatMatchResultLine());

    DrawStandings();

    if(GetSceneTime() >= SKIP_WAIT_TIME)
        UIDraw::TextCenterShadow(static_cast<float>(x_), 660.0f, 30.0f, white, "Press " + KeyBinds::GetDecideHelp());
}

void PoyPoy_GameOver::GUI()
{
    ImGui::DragInt("Left", &x_);
    ImGui::DragInt("Top", &y_);
    ImGui::DragInt("Size", &size_);
}

}    // namespace PoyPoy
