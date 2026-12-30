//---------------------------------------------------------------------------
//!	@file	InGame.cpp
//! @brief	InGame
//---------------------------------------------------------------------------
#include "InGame.h"
#include "PoyPoy_DebugKeys.h"
#include "PoyPoy_GameOver.h"
#include "PoyPoy_HitFeel.h"
#include "PoyPoy_PauseMenu.h"
#include "PoyPoy_Sound.h"
#include "PoyPoy_Transition.h"
#include "PoyPoy_UIDraw.h"
#include "Component/ComponentAIInput.h"
#include "PoyPoy_KeyBinds.h"
#include "PoyPoy_Params.h"

#include "PoyPoy_Player.h"
#include "PoyPoy_Dummy.h"
#include "PoyPoy_NPC.h"
#include "PoyPoy_Ground.h"
#include "PoyPoy_Ring.h"
#include "PoyPoy_Sky.h"
#include "Component/ComponentBodyMotion.h"
#include "Component/ComponentCameraAutoFocus.h"
#include "Component/ComponentKnockback.h"
#include "PoyPoy_Camera.h"
#include "PoyPoy_ThrowableObject.h"
#include "PoyPoy_UI.h"
#include "PoyPoy_Crystal.h"
#include "PoyPoy_Spawner.h"
#include "PoyPoy_Bomb.h"
#include "PoyPoy_Rock.h"
#include "PoyPoy_Crate.h"
#include "Component/ComponentCrouch.h"
#include "Component/ComponentDodge.h"
#include "Component/ComponentPickUp.h"
#include "Component/ComponentPlayerState.h"
#include "Component/ComponentStateIdleWalk.h"
#include "Component/ComponentThrowable.h"
#include <random>
#include <System/Component/ComponentTransform.h>
#include <cstdio>
#include <cstdarg>
#include <algorithm>
#include <format>

namespace {

// e1.3 dev hook (`--e13-test`, default OFF). Press KEY_INPUT_B in InGame to spawn a
// live PoyPoy::Bomb and call its REAL Bomb::Explode() handler -- which itself runs
// Blast::Spawn + ComponentEffect::Object::Create("hanabi.efkefc") -> ComponentEffect::Play
// -> NativeEffects. This exercises the real game-event path, NOT a direct particle/effect
// call. Dev-only: inert when the flag is absent, so normal gameplay is unaffected. The
// blast's damage/knockback to nearby characters is the genuine (expected) side effect.
bool g_e13_test = [] {
    const wchar_t* cl = GetCommandLineW();
    return cl != nullptr && wcsstr(cl, L"--e13-test") != nullptr;
}();

// Independent dev log (separate file so it never clashes with NativeEffects' handle).
void e13Log(const char* fmt, ...)
{
    if(!g_e13_test)
        return;
    static FILE* f = nullptr;
    if(f == nullptr && fopen_s(&f, "e13_bomb.log", "at") != 0)
        return;
    if(f == nullptr)
        return;
    va_list ap;
    va_start(ap, fmt);
    vfprintf(f, fmt, ap);
    va_end(ap);
    fflush(f);
}

// T1 dev verification hooks (`--t1-test[=mode]`, default OFF).
// These only stand in for "player knocks out participants" (which needs real thrower
// input the engine reads via DirectInput, unavailable headless). Everything after the
// kill -- IsAlive -> InGame polling -> GameManager::OnPlayerDeath -> win/lose ->
// GameOver transition -- is the genuine production path. Inert without the flag
// (no log file, no state changes).
enum class T1Mode {
    None,    //!< フラグ無し(不活性)
    Win,     //!< Playerが最終生存(残りを倒す)
    NpcWin,  //!< NPC0が最終生存(Player/Dummy/他NPCを倒す)
    AllDraw, //!< 全員死亡(引き分け)
    TimeUp,  //!< 戦闘なしで試合時間を短縮してタイムアップ
    Log,     //!< 登録/初期化ログのみ(シーン再入場確認用)
};

constexpr float kT1KillIntervalSec = 1.2f;    //!< T1:ノックアウト間隔(秒)
constexpr float kT1KillDamage      = 9999.0f;    //!< T1:確定殺傷量
constexpr float kT1TimeupMatchSec  = 12.0f;    //!< T1:タイムアップモードの短縮試合時間(秒)

// 参加ID: 1=1P 2=2P(不参加ならNPC) 3=NPC 4=NPC (InGame::Init の生成順)
const u32 g_t1_seq_win[]     = {4, 3, 2};
const u32 g_t1_seq_npcwin[]  = {1, 2, 4};
const u32 g_t1_seq_alldraw[] = {1, 2, 3, 4};

//! 動かない練習用ダミーを置くか(`--with-dummy`。既定OFF。試合の参加者には数えない)
const bool g_with_dummy = [] {
    const wchar_t* cl = GetCommandLineW();
    return cl != nullptr && wcsstr(cl, L"--with-dummy") != nullptr;
}();

//! 参加者の開始位置(1P～4Pの枠の順。カプセル半径5なので互いに離す)
const float3 START_POSITIONS[PoyPoy::MatchSetup::PARTICIPANTS] = {
    {-32.0f, 5.0f,   0.0f},
    { 36.0f, 5.0f,   0.0f},
    {  0.0f, 5.0f, -32.0f},
    {  0.0f, 5.0f,  32.0f},
};

//! 拾える投げ物を目立たせる色(1P～4P。画面UIのプレイヤーカラーを、物の色に埋もれないよう鮮やかにした色)
const float3 HIGHLIGHT_COLORS[PoyPoy::MatchSetup::PARTICIPANTS] = {
    {1.0f, 0.10f, 0.10f},
    {0.10f, 0.25f, 1.0f},
    {0.10f, 1.0f, 0.20f},
    {1.0f, 0.60f, 0.05f},
};

const PoyPoy::Param MATCH_TIME("Match", "Time", 120.0f, 1.0f);              //!< 試合時間(秒)
const PoyPoy::Param ROUND_POINT_RATE("Match", "RankPointRate", 2.0f);    //!< 生き残った順位の点の倍率

const PoyPoy::Param COUNTDOWN("Match", "Countdown", 3.0f, 0.0f, 10.0f);    //!< 試合開始前に数える秒数(0ですぐ始まる)
constexpr float     GO_TIME        = 0.8f;                              //!< 「GO!」を出しておく時間(秒)
constexpr float     COUNT_MAX_STEP = 0.1f;                              //!< 1フレームに進める時間の上限(秒。読み込み直後に数字が飛ばないように)
constexpr float     COUNT_X        = 640.0f;                            //!< 数字の中央
constexpr float     COUNT_Y        = 170.0f;                            //!< 数字の上端
constexpr float     COUNT_SIZE     = 220.0f;                            //!< 数字の高さ

const PoyPoy::Param FINISH_TIME("Match", "FinishTime", 3.6f, 0.5f, 10.0f);    //!< 試合が決まってから、結果画面へ移るまでの時間(秒)
constexpr float     CLOSE_UP_START  = 1.0f;      //!< 試合が決まってから、勝者に寄り始めるまでの時間(秒)
constexpr float     CHEER_START     = 1.4f;      //!< 試合が決まってから、勝者が喜び始めるまでの時間(秒)
constexpr float     CLOSE_UP_FRONT  = 100.0f;    //!< 勝者に寄ったとき、手前の物を隠す奥行き(カメラまでの距離より長くする)
constexpr float     CLOSE_UP_SIDE   = 30.0f;     //!< 勝者に寄ったとき、手前の物を隠す左右の幅
constexpr float     FINISH_POP      = 0.18f;     //!< 文字が大きく現れてから、元の大きさになるまでの時間(秒)
constexpr float     FINISH_POP_SIZE = 1.0f;      //!< 現れた瞬間に大きくする割合
constexpr float     WINNER_Y        = 78.0f;     //!< 勝者を知らせる文字の上端
constexpr float     WINNER_SIZE     = 110.0f;    //!< 勝者を知らせる文字の高さ
constexpr float     FINISH_SAFE     = 60.0f;     //!< 勝者を無敵にする時間(秒。結果画面へ移るまで続けばよい)
constexpr float     CHEER_POSE_TIME = 1.46f;     //!< 持ち上げアニメーションの中で、両腕が一番高く挙がる時刻(秒)
constexpr float     CHEER_POSE_FADE = 0.3f;      //!< 両腕を挙げきるまでの時間(秒)
const std::vector<std::string> CHEER_JOINTS = {"mixamorig:Spine"};    //!< 両腕を挙げるときに固定する関節
const float3        EARTH_DIRECTION = {-0.42f, 0.20f, -1.0f};    //!< 地球が見える方向(カメラが向く側の空)

int g_t1_kill_step  = 0;        // 現在適用中のノックアウト進行
float g_t1_kill_time = 0.0f;    // ノックアウト間隔タイマ(秒)

T1Mode ParseT1Mode()
{
    const wchar_t* cl = GetCommandLineW();
    if(cl == nullptr)
        return T1Mode::None;
    const wchar_t* p = wcsstr(cl, L"--t1-test");
    if(p == nullptr)
        return T1Mode::None;
    p += 9;    // "--t1-test"
    if(*p != L'=')
        return T1Mode::Win;
    ++p;
    if(_wcsnicmp(p, L"npcwin", 6) == 0)
        return T1Mode::NpcWin;
    if(_wcsnicmp(p, L"alldraw", 7) == 0)
        return T1Mode::AllDraw;
    if(_wcsnicmp(p, L"timeup", 6) == 0)
        return T1Mode::TimeUp;
    if(_wcsnicmp(p, L"log", 3) == 0)
        return T1Mode::Log;
    return T1Mode::Win;
}

T1Mode g_t1_mode = ParseT1Mode();

// T1専用devログ(フラグ無しでは一切開かない)
void t1Log(const char* fmt, ...)
{
    if(g_t1_mode == T1Mode::None)
        return;
    static FILE* f = nullptr;
    if(f == nullptr && fopen_s(&f, "t1_test.log", "at") != 0)
        return;
    if(f == nullptr)
        return;
    va_list ap;
    va_start(ap, fmt);
    vfprintf(f, fmt, ap);
    va_end(ap);
    fflush(f);
}

// T2 dev verification hooks (`--t2-test`, default OFF).
// DirectInput 入力を注入できないため、入力そのものは検証できない範囲を補うdev実演:
//  (1) 初期化時に1P/2Pの各コンポーネントへ設定済みのキーIDを読み取り(設定反映の証明)
//  (2) walkと同じ AddTranslate 経路で1Pと2Pを同時移動(インスタンス独立移動の証明)
//  (3) 両者の ComponentPickUp を同一フレームで ExecutePickUp/ExecuteThrow(同時拾得・投擲の証明)
//  (4) 2Pのみにダメージを与え双方のHPを記録(HP/HUD分離の証明)
// 死亡検知・勝敗判定・シーン遷移などの以後の経路はそのまま本番コードが通る。
bool g_t2_test = [] {
    const wchar_t* cl = GetCommandLineW();
    return cl != nullptr && wcsstr(cl, L"--t2-test") != nullptr;
}();

// T2専用devログ(フラグ無しでは一切開かない)
void t2Log(const char* fmt, ...)
{
    if(!g_t2_test)
        return;
    static FILE* f = nullptr;
    if(f == nullptr && fopen_s(&f, "t2_test.log", "at") != 0)
        return;
    if(f == nullptr)
        return;
    va_list ap;
    va_start(ap, fmt);
    vfprintf(f, fmt, ap);
    va_end(ap);
    fflush(f);
}

}    // namespace

namespace PoyPoy {

//! @brief 初期化
//! @return 初期化済み
bool InGame::Init()
{
    // 調整用の数値を、物を作る前に読む
    Params::Update();

    // 最初に1回動作する
    // ただし trueを返さなければ Initに何回も来る仕様。

    // シーン再入場時に常に新しい試合として初期化する
    game_manager_ = GameManager();
    players_.fill({});
    participants_.clear();
    finished_ = false;
    finish_time_ = 0.0f;
    finish_text_ = "DRAW!";
    celebrated_  = false;
    winner_.reset();
    GameManager::SetLastResult(GameManager::MatchResult{});
    g_t1_kill_step = 0;
    g_t1_kill_time = 0.0f;

    Scene::Object::Create<Ground>();

    // ステージの外周を囲むエネルギーの壁
    Scene::Object::Create<Ring>();

    // 選択画面でPLAYERにした枠はプレイヤー、残りの枠はNPCにする
    static std::mt19937 rng{std::random_device{}()};
    const auto& entries = MatchSetup::Get().entries;
    for(u32 i = 0; i < MatchSetup::PARTICIPANTS; ++i) {
        if(entries[i].joined) {
            auto player = Scene::Object::Create<Player>();
            player->SetName(std::format("Player{}", i + 1));
            player->SetTranslate(START_POSITIONS[i]);
            player->ApplySpec(GetCharacterSpecs()[entries[i].character], entries[i].psycho);
            RegisterParticipant(player, "Player");
            players_[i] = player;
        }
        else {
            auto npc = Scene::Object::Create<NPC>();
            npc->SetName(std::format("NPC{}", i + 1));
            npc->SetTranslate(START_POSITIONS[i]);

            // キャラクターと必殺技は試合ごとに変える
            const auto specs = GetCharacterSpecs();
            std::uniform_int_distribution<size_t> character(0, specs.size() - 1);
            std::uniform_int_distribution<u32>    psycho(0, static_cast<u32>(PsychoType::Max) - 1);
            npc->ApplySpec(specs[character(rng)], static_cast<PsychoType>(psycho(rng)));
            RegisterParticipant(npc, "NPC");
        }
    }

    // キー割当てはコンポーネントの正式昇格に依存するため
    // ここ(Init中)では適用せず、最初のUpdateでApplyControlsOnce()が1回適用する
    controls_applied_ = false;

    if(g_with_dummy)
        Scene::Object::Create<Dummy>();

    // 最初の物は、開始直後の取り合いにならないよう、並んだプレイヤーたちの外側(斜め方向)に置く
    // 拾って投げると導火線で爆発する爆弾(近接範囲ダメージ)
    Scene::Object::Create<Bomb>()->SetTranslate(float3(45.0f, 5.0f, -45.0f));

    // 小さい爆弾(爆風が小さく軽い。爆風がボムに当たると誘爆する)
    Scene::Object::Create<SmallBomb>()->SetTranslate(float3(-45.0f, 3.0f, 45.0f));

    // 岩石の投げ物(スフィアコリジョン・重くて転がらない)
    Scene::Object::Create<Rock>()->SetTranslate(float3(-45.0f, 5.0f, -45.0f));

    // 投げると当たった瞬間に壊れて中身のバフ・デバフアイテムが出てくる木箱
    Scene::Object::Create<Crate>()->SetTranslate(float3(45.0f, 5.0f, 45.0f));

    // バフ・デバフアイテムは箱からしか入手できないためここでは配置しない

    Scene::Object::Create<Camera>();

    Scene::Object::Create<Crystal>()->SetTranslate(float3(0, 50.0f, -75.0f));

    // 飛び回って投げ物のプールを常に一定数保つスポーン源(壊れたぶん次を生成する)
    Scene::Object::Create<Spawner>()->SetTranslate(float3(0, 34.0f, -95.0f));

    // ゲーム画面にUIを表示する
    Scene::Object::Create<PoyPoy_UI>();
    Scene::Object::Create<Sky>()->SetEarthDirection(EARTH_DIRECTION);
    Scene::Object::Create<PauseMenu>();

    // 開発用のキーは、最初のPLAYERが使う(全員NPCなら作らない)
    const auto debug_player = std::find_if(players_.begin(), players_.end(), [](const auto& player) { return !player.expired(); });
    if(IsDebugKeys() && debug_player != players_.end())
        Scene::Object::Create<DebugKeys>()->SetPlayer(debug_player->lock());

    // 試合進行: Finished 時に勝敗結果を保存して GameOver へ遷移する
    game_manager_.OnGameStateChanged = [this](GameManager::GameState state, u32 winner_id) {
        if(state == GameManager::GameState::Finished)
            OnMatchFinished(winner_id);
    };
    game_manager_.TimeoutRule = [this](const std::vector<GameManager::PlayerInfo>&) { return ResolveTimeUp(); };

    game_manager_.SetMatchTime(MATCH_TIME);
    if(g_t1_mode == T1Mode::TimeUp)
        game_manager_.SetMatchTime(kT1TimeupMatchSec);

    // 3、2、1 の後に始める(自動テストのときはすぐ始める)
    go_time_   = 0.0f;
    countdown_ = g_t1_mode != T1Mode::None || g_t2_test ? 0.0f : COUNTDOWN.Get();
    if(countdown_ <= 0.0f)
        game_manager_.StartGame();
    Sound::PlayBgm(Sound::BGM::Battle);

    t1Log("init: match start mode=%d players=%u match_time=%.1f remaining=%.1f\n",
          static_cast<int>(g_t1_mode), game_manager_.GetPlayerCount(), game_manager_.GetMatchTime(), game_manager_.GetRemainingTime());

    // T2 dev: 設定読み取りはApplyControlsOnce()(正式昇格後)で行うためここでは初期化のみ
    if(g_t2_test) {
        t2_time_  = 0.0f;
        t2_stage_ = 0;
    }

    return true;
}

//! @brief キー割当てを1回適用する
//! @details walk等はComponentPlayerState::Init内で生成され、pre_components_から正式昇格するのは
//! @details 最初のScene::PreUpdate以降。よってUpdate内で適用することで黙殺を確実に防ぐ。
//! @details キーの割当ては MatchSetup::GetKeys() にまとめてある
void InGame::ApplyControlsOnce()
{
    if(controls_applied_)
        return;
    const auto& entries = MatchSetup::Get().entries;
    for(const auto& participant : participants_) {
        auto player = participant.character_.lock();
        if(player && player->GetComponent<ComponentStateIdleWalk>() == nullptr)
            return;    // まだ正式昇格前(最初のUpdateには昇格済みのはず)
    }

    for(u32 i = 0; i < players_.size(); ++i) {
        // NPCも同じ操作の仕組みで動くので、仮想パッドのキーを割り当てる
        auto player = std::dynamic_pointer_cast<Player>(participants_[i].character_.lock());
        if(!player)
            continue;
        player->ConfigureControls(entries[i].joined ? MatchSetup::GetKeys(entries[i].device) : KeyBinds::GetVirtualPad(static_cast<int>(i)));
        player->GetComponent<ComponentPickUp>()->SetHighlightColor(HIGHLIGHT_COLORS[i]);
        if(auto ai = player->GetComponent<ComponentAIInput>())
            ai->SetPad(static_cast<int>(i));
    }
    controls_applied_ = true;

    // T2 dev: 設定の読み戻し(両インスタンスへ独立に設定が反映されたことの証明)
    auto p1 = players_[0].lock();
    auto p2 = players_[1].lock();
    if(g_t2_test && p1 != nullptr && p2 != nullptr) {
        auto logPlayer = [](const PlayerPtr& p, const char* tag) {
            auto walk = p->GetComponent<ComponentStateIdleWalk>();
            auto pick = p->GetComponent<ComponentPickUp>();
            if(walk == nullptr || pick == nullptr) {
                t2Log("config %s: MISSING components\n", tag);
                return;
            }
            t2Log("config %s owner='%.*s' walk=%p U=%d D=%d L=%d R=%d pickup=%d\n",
                  tag, static_cast<int>(p->GetName().size()), p->GetName().data(), static_cast<void*>(walk.get()),
                  walk->GetKeyUp(), walk->GetKeyDown(), walk->GetKeyLeft(), walk->GetKeyRight(), pick->GetActionKey());
        };
        logPlayer(p1, "1P");
        logPlayer(p2, "2P");
    }
}

void InGame::SetCanAct(bool can_act)
{
    auto set = [can_act](const ComponentPtr& component) {
        if(component)
            component->SetStatus(Component::StatusBit::Enable, can_act);
    };
    for(const auto& participant : participants_) {
        auto character = participant.character_.lock();
        if(!character)
            continue;
        // 前転の途中で止めると、転がった姿勢のまま固まるので、終わってから止める
        if(auto dodge = character->GetComponent<ComponentDodge>(); dodge && dodge->IsDodging() && !can_act)
            continue;
        set(character->GetComponent<ComponentPlayerState>());
        set(character->GetComponent<ComponentStateIdleWalk>());
        set(character->GetComponent<ComponentPickUp>());
        set(character->GetComponent<ComponentCrouch>());
        set(character->GetComponent<ComponentDodge>());
        set(character->GetComponent<ComponentAIInput>());

        // 止めている間は、立ちアニメーションにしておく
        if(auto model = character->GetComponent<ComponentModel>(); model && !can_act)
            model->PlayAnimationNoSame("idle", true);
    }
}

void InGame::UpdateCountdown()
{
    const float before = countdown_;
    countdown_        -= (std::min)(GetDeltaTime(), COUNT_MAX_STEP);
    if(countdown_ <= 0.0f) {
        SetCanAct(true);
        go_time_ = GO_TIME;
        game_manager_.StartGame();
        Sound::Play(Sound::SE::Go);
        return;
    }

    if(before == COUNTDOWN || ceilf(before) != ceilf(countdown_))
        Sound::Play(Sound::SE::Count);
}

void InGame::UpdateFinish()
{
    if(Scene::IsPause())
        return;
    // ゆっくりになっている間も同じ長さで進むよう、実際の時間で数える
    finish_time_ += (std::min)(GetRealDeltaTime(), COUNT_MAX_STEP);
    SetCanAct(false);

    auto winner = winner_.lock();
    if(winner && finish_time_ >= CLOSE_UP_START) {
        if(auto camera = Scene::Object::Get<Camera>())
            camera->GetComponent<ComponentCameraAutoFocus>()->CloseUp(winner);

        // カメラと勝者の間にある物は、勝者を隠してしまうので描かない(カメラは勝者の+Z側にいる)
        const float3 center = winner->GetWorldMatrix().translate();
        for(const auto& object : Scene::Object::GetArray<Object>()) {
            if(!object->GetComponent<ComponentThrowable>() || std::dynamic_pointer_cast<Character>(object))
                continue;
            const float3 offset = object->GetWorldMatrix().translate() - center;
            if(offset.z > 0.0f && offset.z < CLOSE_UP_FRONT && fabsf(offset.x) < CLOSE_UP_SIDE)
                object->SetStatus(Object::StatusBit::NoDraw, true);
        }
    }
    auto knock = winner ? winner->GetComponent<ComponentKnockback>() : nullptr;
    if(winner && !celebrated_ && finish_time_ >= CHEER_START && !(knock && knock->IsKnockingBack())) {
        celebrated_ = true;
        if(auto motion = winner->GetComponent<ComponentBodyMotion>())
            motion->Cheer(float3(0.0f, 0.0f, 1.0f));    // カメラのほうを向く
        if(auto model = winner->GetComponent<ComponentModel>())
            model->HoldPose("PickUp", CHEER_POSE_TIME, CHEER_JOINTS, CHEER_POSE_FADE);
    }

    if(finish_time_ >= FINISH_TIME)
        Transition::To(Scene::GetScene<PoyPoy_GameOver>());
}

void InGame::LateDraw()
{
    if(finished_) {
        // 決まった瞬間は「K.O.!」、勝者に寄ったら誰が勝ったかを出す
        const bool        ending = finish_time_ >= CLOSE_UP_START;
        const std::string text   = ending ? finish_text_ : time_up_ ? "TIME UP!" : "K.O.!";
        const float       age    = ending ? finish_time_ - CLOSE_UP_START : finish_time_;
        const float       pop    = 1.0f + FINISH_POP_SIZE * (std::max)(1.0f - age / FINISH_POP, 0.0f);
        const float       base   = ending ? WINNER_SIZE : time_up_ ? COUNT_SIZE * 0.7f : COUNT_SIZE;
        const float       size   = base * pop;
        const float       y      = (ending ? WINNER_Y : COUNT_Y) - (size - base) * 0.5f;
        UIDraw::TextCenterShadow(COUNT_X, y, size, ending ? GetColor(255, 200, 40) : GetColor(255, 80, 60), text);
        return;
    }
    if(countdown_ <= 0.0f && go_time_ <= 0.0f)
        return;
    const std::string text = countdown_ > 0.0f ? std::to_string(static_cast<int>(ceilf(countdown_))) : "GO!";
    UIDraw::TextCenterShadow(COUNT_X, COUNT_Y, COUNT_SIZE, GetColor(255, 200, 40), text);
}

void InGame::Exit()
{
    HitFeel::Reset();
    Super::Exit();
}

void InGame::Update()
{
    Params::Update();
    HitFeel::Update();

    // 試合開始前は、数えるだけで勝敗も残り時間も進めない
    if(countdown_ > 0.0f) {
        ApplyControlsOnce();
        // 画面が開く演出の間も動けないよう、数え始める前から止めておく
        SetCanAct(false);
        // 数字が隠れないよう、画面が開ききってから数え始める
        if(!Transition::IsPlaying())
            UpdateCountdown();
        return;
    }
    go_time_ = (std::max)(go_time_ - GetDeltaTime(), 0.0f);

    if(finished_) {
        UpdateFinish();
        return;
    }

    // 死亡検知-> GameManager 通知(勝敗判定はこの中に含まれる)
    CheckDeaths();

    // 試合タイマ(0でタイムアップ判定)
    game_manager_.Update(GetDeltaTime());

    // キー割当て(コンポーネント正式昇格後の最初の1回のみ)
    ApplyControlsOnce();

    // T1 dev hook (default OFF: フラグ無しの通常プレイでは一切何も起きない)
    if(g_t1_mode != T1Mode::None && g_t1_mode != T1Mode::Log && !finished_) {
        g_t1_kill_time += GetDeltaTime();
        if(g_t1_kill_time >= kT1KillIntervalSec) {
            g_t1_kill_time = 0.0f;

            const u32* seq     = nullptr;
            size_t     seq_len = 0;
            switch(g_t1_mode) {
            case T1Mode::Win:
                seq     = g_t1_seq_win;
                seq_len = std::size(g_t1_seq_win);
                break;
            case T1Mode::NpcWin:
                seq     = g_t1_seq_npcwin;
                seq_len = std::size(g_t1_seq_npcwin);
                break;
            case T1Mode::AllDraw:
                seq     = g_t1_seq_alldraw;
                seq_len = std::size(g_t1_seq_alldraw);
                break;
            case T1Mode::TimeUp:    // 戦闘なし。タイマ経過のみ
            case T1Mode::None:
            case T1Mode::Log:
            default:
                break;
            }

            // 引き分けは最後の2人が同じフレームで倒れたときだけ起きるので、AllDrawは残り2人をまとめて倒す
            size_t kills = 1;
            if(g_t1_mode == T1Mode::AllDraw && seq_len - g_t1_kill_step == 2)
                kills = 2;
            for(; seq != nullptr && kills > 0 && g_t1_kill_step < seq_len; --kills) {
                u32 id = seq[g_t1_kill_step++];
                for(auto& participant : participants_) {
                    if(participant.id == id) {
                        if(auto character = participant.character_.lock()) {
                            t1Log("knockout id=%u name=%s\n", id, participant.name.c_str());
                            character->ApplyDamage(kT1KillDamage);
                        }
                        else {
                            t1Log("knockout id=%u name=%s already gone\n", id, participant.name.c_str());
                        }
                        break;
                    }
                }
            }
        }
    }

    // T2 dev hook (default OFF: フラグ无しの通常プレイでは一切何も起きない)
    if(g_t2_test && !finished_) {
        t2_time_ += GetDeltaTime();
        auto p1 = players_[0].lock();
        auto p2 = players_[1].lock();
        auto getPos = [](const PlayerPtr& p) {
            if(auto tf = p->GetComponent<ComponentTransform>())
                return tf->GetTranslate();
            return float3{ 0.0f, 0.0f, 0.0f };
        };
        if(p1 != nullptr && p2 != nullptr) {
            // 補足: キャラ移動は物理キャラクタコントローラ駆動のため、devフックでtransformを
            // 直接加算しても実移動には反映されないことを開発中に確認。よって移動のスクリプト化は
            // 行わず、walkの同時移動は「要実キー入力=未検証」として正直に記録する。
            // ここでは再現可能な範囲(キー設定反映/同時拾得・投擲/HP分離のみ)を実演する。
            // (2) 同時拾得: 各プレイヤー頭上にRockを生成し同一フレームで ExecutePickUp
            if(t2_stage_ == 0 && t2_time_ >= 1.5f) {
                t2_stage_ = 1;
                auto pick1 = p1->GetComponent<ComponentPickUp>();
                auto pick2 = p2->GetComponent<ComponentPickUp>();
                if(pick1 != nullptr && pick2 != nullptr) {
                    auto r1 = Scene::Object::Create<Rock>();
                    r1->SetTranslate(getPos(p1) + float3{ 0.0f, 30.0f, 0.0f });
                    auto r2 = Scene::Object::Create<Rock>();
                    r2->SetTranslate(getPos(p2) + float3{ 0.0f, 30.0f, 0.0f });
                    pick1->ExecutePickUp(r1->GetComponent<ComponentThrowable>());
                    pick2->ExecutePickUp(r2->GetComponent<ComponentThrowable>());
                    t2_rock1_ = r1;
                    t2_rock2_ = r2;
                    t2Log("pick simultaneous: p1.key=%d p2.key=%d\n", pick1->GetActionKey(), pick2->GetActionKey());
                }
            }

            // (3) 同時投擲: 同一フレームで ExecuteThrow(投げ主が異なる2経路)
            if(t2_stage_ == 1 && t2_time_ >= 2.2f) {
                t2_stage_ = 2;
                auto pick1 = p1->GetComponent<ComponentPickUp>();
                auto pick2 = p2->GetComponent<ComponentPickUp>();
                if(pick1 != nullptr && pick2 != nullptr) {
                    pick1->ExecuteThrow();
                    pick2->ExecuteThrow();
                    t2Log("throw simultaneous\n");
                }
            }

            // (3b) 飛翔確認: 2つのRockが別起点から飛んでいる(位置が異なる)
            if(t2_stage_ == 2 && t2_time_ >= 3.5f) {
                t2_stage_ = 3;
                auto r1 = t2_rock1_.lock();
                auto r2 = t2_rock2_.lock();
                if(r1 != nullptr && r2 != nullptr) {
                    auto p = r1->GetWorldMatrix().translate();
                    auto q = r2->GetWorldMatrix().translate();
                    t2Log("rocks post-throw r1=(%.1f,%.1f,%.1f) r2=(%.1f,%.1f,%.1f)\n", (float)p.x, (float)p.y, (float)p.z, (float)q.x, (float)q.y, (float)q.z);
                }
            }

            // (4) 2Pのみにダメージ -> 双方HPを記録(HP/HUD分離の証明)
            if(t2_stage_ == 3 && t2_time_ >= 4.5f) {
                t2_stage_ = 4;
                p2->ApplyDamage(30.0f);
                t2Log("damage p2=30: p1.hp=%.0f p2.hp=%.0f\n", p1->GetHP(), p2->GetHP());
            }
        }
    }

    // Dev-only (`--e13-test`). Real-event trigger for e1.3 verification: B spawns a
    // live Bomb and calls the actual Bomb::Explode(). Cooldown (frames) stops held-key
    // / rapid re-fire from stacking many bombs+blasts in one press.
    if(!g_e13_test)
        return;

    static int s_cooldown = 0;    // frames to ignore re-press after firing
    if(s_cooldown > 0)
        --s_cooldown;

    if(Input::IsKeyDown(KEY_INPUT_B) && s_cooldown <= 0) {
        s_cooldown = 30;    // ~0.5s at 60fps
        // Placement: the InGame camera is a FIXED top-down view (ComponentCameraTopDown,
        // follow_weight=0, focus center (0,0,55) set in PoyPoy::Camera::Init). At the
        // scene-Update phase ComponentCamera::GetViewMatrix()/GetPosition() still read
        // zero (the top-down matrices are computed/pushed in PostUpdate, not through
        // these component fields), so we spawn on the camera's known forward axis
        // (the focus center, lifted above the ground characters) instead of a runtime
        // forward vector. This keeps the burst centered on-screen and away from players.
        float3 p(0.0f, 25.0f, 55.0f);
        auto bomb = Scene::Object::Create<PoyPoy::Bomb>();
        bomb->SetTranslate(p);
        e13Log("B -> spawn Bomb@(0,25,55) [top-down view axis] -> Bomb::Explode()\n");
        bomb->Explode();
    }
}

//! @brief 対戦参加者を GameManager に登録する
//! @param [in] character 参加キャラクター
//! @param [in] fallback_name 名前が未設定の場合の表示名
void InGame::RegisterParticipant(const CharacterPtr& character, const char* fallback_name)
{
    if(character == nullptr)
        return;

    Participant participant;
    participant.id = static_cast<u32>(participants_.size()) + 1;    // 生成順に1から連番
    participant.name      = std::string(character->GetName());
    if(participant.name.empty())
        participant.name = fallback_name;
    participant.character_ = character;
    participant.score_     = character->GetScore();
    participant.reported_  = false;

    participants_.push_back(participant);
    game_manager_.RegisterPlayer(participant.id);    // 同一IDは内部で無視される
}

//! @brief 参加者の死亡を検知して GameManager へ通知する(1回のみ)
void InGame::CheckDeaths()
{
    // 同じフレームで倒れた人どうしは同じ順位にするため、先に人数を数えておく
    const s32 already_dead = static_cast<s32>(std::count_if(participants_.begin(), participants_.end(), [](const Participant& p) { return p.reported_; }));

    // 通知の途中で試合が終わっても全員の順位が決まっているよう、記録と通知を分ける
    std::vector<u32> dead_ids;
    for(auto& participant : participants_) {
        if(participant.reported_)
            continue;

        auto character = participant.character_.lock();
        if(character == nullptr || !character->IsAlive()) {
            participant.reported_ = true;    // 二重通知防止
            participant.survived_ = already_dead;
            t1Log("death reported id=%u name=%s\n", participant.id, participant.name.c_str());
            dead_ids.push_back(participant.id);
        }
    }

    // 残り2人が相打ちなら勝者なしにするため、勝敗判定は全員ぶんまとめて行う
    game_manager_.OnPlayersDeath(dead_ids);
}

//! @brief 全参加者の成績を作る(合計点の高い順)
std::vector<GameManager::Standing> InGame::MakeStandings() const
{
    auto hpOf = [](const Participant& p) {
        auto character = p.character_.lock();
        return character != nullptr ? character->GetHP() : 0.0f;
    };

    std::vector<GameManager::Standing> standings;
    for(const auto& participant : participants_) {
        // 生き残った順位の点: 自分より先に倒れた人数。生存者どうしは残りHPの多い方が上
        s32 rank = participant.survived_;
        if(!participant.reported_) {
            rank = static_cast<s32>(std::count_if(participants_.begin(), participants_.end(), [&](const Participant& other) {
                return other.reported_ || hpOf(other) < hpOf(participant);
            }));
        }
        standings.push_back({participant.id, participant.name, participant.score_->direct_hits, participant.score_->lucky_points, rank * static_cast<s32>(ROUND_POINT_RATE)});
    }
    std::stable_sort(standings.begin(), standings.end(), [](const auto& a, const auto& b) { return a.Total() > b.Total(); });
    return standings;
}

//! @brief 時間切れの勝者を決める(合計点が単独で最も高い生存者)
u32 InGame::ResolveTimeUp() const
{
    u32  winner = GameManager::InvalidPlayerID;
    s32  best   = -1;
    for(const auto& standing : MakeStandings()) {
        if(!game_manager_.IsAlive(standing.id))
            continue;
        if(standing.Total() == best)
            return GameManager::InvalidPlayerID;
        if(best >= 0)
            break;    // 高い順に並んでいるので2人目が同点でなければ確定
        best   = standing.Total();
        winner = standing.id;
    }
    return winner;
}

//! @brief 試合終了時の処理(結果保存とGameOver遷移。多重遷移は無視)
//! @param [in] winner_id 勝者ID(引き分けはInvalidPlayerID)
void InGame::OnMatchFinished(u32 winner_id)
{
    if(finished_)
        return;
    finished_ = true;

    GameManager::MatchResult result;
    result.valid     = true;
    result.winner_id = winner_id;
    result.time_up   = (game_manager_.GetRemainingTime() <= 0.0f);
    result.standings = MakeStandings();
    if(winner_id != GameManager::InvalidPlayerID) {
        for(const auto& participant : participants_) {
            if(participant.id == winner_id) {
                result.winner_name = participant.name;
                if(auto character = participant.character_.lock()) {
                    result.winner_color = character->GetBodyColor();
                    winner_             = character;
                }
                finish_text_ = std::format("{}P WINS!", &participant - participants_.data() + 1);
                break;
            }
        }
    }
    GameManager::SetLastResult(result);

    // 決着の瞬間を見せてから結果画面へ移る。その間は誰も動けず、勝者はもう何も受けない
    time_up_ = result.time_up;
    if(auto winner = winner_.lock()) {
        if(auto knock = winner->GetComponent<ComponentKnockback>())
            knock->StartSilentInvincible(FINISH_SAFE);
        if(auto pick_up = winner->GetComponent<ComponentPickUp>())
            pick_up->DropHeld();
    }
    HitFeel::OnFinish();

    t1Log("match finished: winner_id=%u winner='%s' time_up=%d\n",
          winner_id, result.winner_name.c_str(), result.time_up ? 1 : 0);

}

}    // namespace PoyPoy
