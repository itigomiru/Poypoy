//---------------------------------------------------------------------------
//!	@file	PoyPoy_UI.h
//! @brief	PoyPoy_UI
//---------------------------------------------------------------------------
#pragma once
#include <System/Scene.h>
#include <System/ImGui.h>    // Stage4 E1: ImGui background draw list UI
#include "PoyPoy_Character.h"

namespace PoyPoy {
USING_PTR(PoyPoy_UI);

//! @brief プレイヤー人数
static constexpr int UI_MAX_PLAYERS = 4;

//! @brief プレイヤーUI情報
struct PlayerUI
{
    bool retire_    = false;    //!< リタイア状態
    u32  color_     = 0;        //!< 顔アイコンの色(服の色)
    float shown_hp_ = 0.0f;     //!< 減っていく途中の体力(今の体力との差を、減ったぶんとして明るく見せる)
    int  faceGraph_ = -1;       //!< 顔画像グラフハンドル（-1 = 未設定）
};

//! @brief ゲーム画面に表示するUI
class PoyPoy_UI : public Object
{
public:
    BP_OBJECT_DECL(PoyPoy_UI, "PoyPoy::UI");

    //! @brief 初期化
    //! @return 初期化済み
    bool Init() override;

    void Update() override;

    void LateDraw() override;

    void GUI() override;

    void Exit() override;

private:
    //! @brief タイマー表示
    void drawTimer(float adjust_x, float adjust_y);

    //! @brief プレイヤーパネル表示
    //! @param [in]    index       プレイヤー番号(0～)
    //! @param [in]    adjust_x    X座標補正
    //! @param [in]    adjust_y    Y座標補正
    void drawPlayerPanel(int index, float adjust_x, float adjust_y);

    //! @brief 顔アイコン表示
    //! @param [in]    x       左上X座標
    //! @param [in]    y       左上Y座標
    //! @param [in]    size    アイコンサイズ
    //! @param [in]    color   アイコン色
    //! @param [in]    retire  リタイア状態
    //! @param [in]    faceGraph 顔画像グラフハンドル（-1 = プリミティブ描画）
    void drawFace(int x, int y, int size, unsigned int color, bool retire, int faceGraph);

    //! @brief 顔画像ロード
    //! @param [in]    index プレイヤーインデックス
    //! @param [in]    path  画像パス
    //! @return ロード成功可否
    bool loadFaceGraph(int index, const char* path);

    // Stage4 E1 ImGui background draw list versions (IMGUI backend path)
    void drawTimerImGui(ImDrawList* dl, float adjust_x, float adjust_y);
    void drawPlayerPanelImGui(ImDrawList* dl, int index, float adjust_x, float adjust_y);
    void drawFaceImGui(ImDrawList* dl, float x, float y, float size, unsigned int color, bool retire, int faceGraph);

    float timer_ = 83.0f;    //!< 残り時間(秒) ※開始は01:23

    PlayerUI players_[UI_MAX_PLAYERS];    //!< プレイヤー情報

    //! @brief 必殺技エネルギーと得点の表示(どちらの描画経路でも共通)
    //! @param [in]    index       プレイヤー番号(0～)
    void drawPanelExtra(int index);

    //! @brief 体力をハートで描く(減ったぶんは、明るく光ってから消えていく)
    //! @param [in]    index       プレイヤー番号(0～)
    //! @param [in]    x,y,width   描く場所の左上と幅(1280x720基準)
    void drawHearts(int index, float x, float y, float width);

    //! @brief キャラクターの頭上に 1P～4P の目印を表示する
    void drawPlayerMarks();

    //! @brief 調整用ファイルを読み直したこと、書き間違いがあることのお知らせを描く
    void drawParamsNotice();

    //! @brief 投げる力を溜めているプレイヤーの落下地点に目印を表示する
    void drawAimMarks();

    std::vector<std::weak_ptr<Character>> characters_;    //!< HP表示対象のキャラクター(毎フレーム取得)
};

}    // namespace PoyPoy
