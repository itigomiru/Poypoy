//---------------------------------------------------------------------------
//!	@file	PoyPoy_GameOver.cpp
//! @brief	PoyPoy_GameOver
//---------------------------------------------------------------------------
#include "PoyPoy_GameOver.h"
#include "InGame.h"
#include "GameManager.h"

#include <System/Scene.h>
#include <array>
#include <System/Component/ComponentModel.h>
#include <System/Component/ComponentObjectController.h>
#include <System/Component/ComponentCollisionCapsule.h>
#include <System/Component/ComponentCollisionModel.h>
#include <System/Component/ComponentSpringArm.h>
#include "PoyPoy_Title.h"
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

constexpr float TABLE_X     = 190.0f;    //!< 成績表の左端
constexpr float TABLE_Y     = 330.0f;    //!< 成績表の上端
constexpr float TABLE_W     = 900.0f;    //!< 成績表の幅
constexpr float TABLE_ROW_H = 52.0f;     //!< 成績表の1行の高さ
constexpr float TABLE_TEXT  = 32.0f;     //!< 成績表の文字の高さ

//! @brief 全参加者の成績表を描く
void DrawStandings()
{
    const auto& result = GameManager::GetLastResult();
    if(!result.valid)
        return;

    const u32 white  = GetColor(255, 255, 255);
    const u32 gray   = GetColor(140, 180, 255);
    const u32 yellow = GetColor(255, 200, 40);

    // 列の中央位置(名前・命中・ラッキー・順位・合計)
    constexpr float COLUMNS[] = {150.0f, 370.0f, 520.0f, 670.0f, 810.0f};
    auto drawRow = [&](float y, u32 color, const std::array<std::string, std::size(COLUMNS)>& cells) {
        for(size_t i = 0; i < cells.size(); ++i) UIDraw::TextCenter(TABLE_X + COLUMNS[i], y, TABLE_TEXT, color, cells[i]);
    };

    UIDraw::Box(TABLE_X, TABLE_Y, TABLE_W, TABLE_ROW_H * (result.standings.size() + 1) + 16.0f, GetColor(16, 24, 64));

    float y = TABLE_Y + 12.0f;
    drawRow(y, gray, {"NAME", "HIT", "LUCKY", "ROUND", "TOTAL"});
    for(const auto& s : result.standings) {
        y += TABLE_ROW_H;
        drawRow(y, s.id == result.winner_id ? yellow : white,
                {s.name, std::to_string(s.direct_points), std::to_string(s.lucky_points), std::to_string(s.round_points), std::to_string(s.Total())});
    }
}

}    // namespace

bool PoyPoy_GameOver::Init()
{
    // 最初に1回動作する
    // ただし trueを返さなければ Initに何回も来る仕様。
    auto camera = Scene::Object::Create<Object>("Camera");

    camera
        ->AddComponent<ComponentCamera>()    //
        ->SetPositionAndTarget({0, 20, -50}, {0, 10, 0});

    auto ground = Scene::Object::Create<Object>("Ground");
    ground->AddComponent<ComponentModel>("data/Sample/SwordBout/Stage/Stage00.mv1");
    ground->AddComponent<ComponentCollisionModel>()->AttachToModel();
    return true;
}

void PoyPoy_GameOver::Update()
{
    // 成績を読む時間を取りつつ、少し待てばSPACEで飛ばせる(試合中の連打で飛ばさないように)
    const bool skip = GetSceneTime() >= SKIP_WAIT_TIME && Input::IsKeyDown(KEY_INPUT_SPACE);
    if(skip || GetSceneTime() >= SHOW_TIME)
        Scene::Change(Scene::GetScene<PoyPoy_Title>());
}

void PoyPoy_GameOver::LateDraw()
{
    const u32 white = GetColor(255, 255, 255);
    UIDraw::TextCenter(static_cast<float>(x_), static_cast<float>(y_), static_cast<float>(size_), white, "GameOver");

    // 勝敗結果行(GameManager の直近試合結果。ASCIIのみ=HUDフォントグリフ範囲)
    UIDraw::TextCenter(static_cast<float>(x_), static_cast<float>(y_ + size_ + 6), 60.0f, white, FormatMatchResultLine());

    DrawStandings();

    if(GetSceneTime() >= SKIP_WAIT_TIME)
        UIDraw::TextCenter(static_cast<float>(x_), 660.0f, 30.0f, white, "Press SPACE");
}

void PoyPoy_GameOver::GUI()
{
    ImGui::DragInt("Left", &x_);
    ImGui::DragInt("Top", &y_);
    ImGui::DragInt("Size", &size_);
}

}    // namespace PoyPoy
