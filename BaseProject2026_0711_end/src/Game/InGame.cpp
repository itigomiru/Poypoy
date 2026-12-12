//---------------------------------------------------------------------------
//!	@file	InGame.cpp
//! @brief	InGame
//---------------------------------------------------------------------------
#include "InGame.h"
#include "PoyPoy_GameOver.h"

#include "PoyPoy_Player.h"
#include "PoyPoy_Dummy.h"
#include "PoyPoy_NPC.h"
#include "PoyPoy_Ground.h"
#include "PoyPoy_Camera.h"
#include "PoyPoy_ThrowableObject.h"
#include <Game/Component/ComponentAIInput.h>
#include "PoyPoy_UI.h"
#include "PoyPoy_Crystal.h"
#include "PoyPoy_Spawner.h"
#include "PoyPoy_Bomb.h"
#include "PoyPoy_Rock.h"
#include "PoyPoy_Crate.h"
#include "Component/ComponentPickUp.h"
#include "Component/ComponentStateIdleWalk.h"
#include "Component/ComponentThrowable.h"
#include <System/Component/ComponentTransform.h>
#include <cstdio>
#include <cstdarg>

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

// 参加ID: 1=Player 2=Player2 3=Dummy 4=NPC0 5=NPC1 6=NPC2 (InGame::Init の生成順)
const u32 g_t1_seq_win[]     = {6, 5, 4, 3, 2};
const u32 g_t1_seq_npcwin[]  = {1, 2, 3, 5, 6};
const u32 g_t1_seq_alldraw[] = {1, 2, 3, 4, 5, 6};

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

namespace {

//! @brief 試合に参加するキャラクターの一覧
//! @details controlを変えるだけで、同じキャラクターをPlayer・AIのどちらにも割り当てられます。
//!          1体目はカメラが追う対象になるのでPlayer操作のキャラを先に置いてください。
//!          defend_key/dodge_key/skill_key は 0 で無効(対応する行動の状態側が未実装)。
const CharacterConfig characters[] = {
    {float3(-10.0f, 5.0f, 0.0f), ControlType::Player}, // 自機
    { float3(10.0f, 5.0f, 0.0f),     ControlType::AI}, // AI機
};

}    // namespace

//! @brief 初期化
//! @return 初期化済み
bool InGame::Init()
{
    // 最初に1回動作する
    // ただし trueを返さなければ Initに何回も来る仕様。

    // シーン再入場時に常に新しい試合として初期化する
    game_manager_ = GameManager();
    participants_.clear();
    finished_ = false;
    GameManager::SetLastResult(GameManager::MatchResult{});
    g_t1_kill_step = 0;
    g_t1_kill_time = 0.0f;

    Scene::Object::Create<Ground>();

    // キャラクターを生成し、設定された操作タイプに応じた入力を割り当てる
    PlayerPtr player_controlled = nullptr;
    for(auto& config : characters) {
        auto character = Scene::Object::Create<Player>();
        character->SetTranslate(config.translate);
        if(config.control == ControlType::AI)
            character->SetName("AI");
        character->SetControlType(config.control);

        // アクションキーは入力ソース経由で渡す
        // AIの攻撃とPlayerの持ち上げ・投げは同じキーとして扱われる
        if(auto input = character->GetInput()) {
            input->SetActionKey(config.attack_key);

            if(auto ai = std::dynamic_pointer_cast<ComponentAIInput>(input))
                ai->SetActionKeys(config.attack_key, config.defend_key, config.dodge_key, config.skill_key);
        }

        // 試合参加者として GameManager に登録(勝敗判定・HUD の元)
        RegisterParticipant(character, config.control == ControlType::Player ? "Player" : "AI");

        if(config.control == ControlType::Player && !player_controlled)
            player_controlled = character;
    }

    // 1P参照を保持(T2 devフック用)。この試合は2P不在なので player2_ は空のまま
    player1_ = player_controlled;
    controls_applied_ = false;

    // 移動機能を持たないダミーのプレイヤー
    auto dummy = Scene::Object::Create<Dummy>();
    RegisterParticipant(dummy, "Dummy");

    // プレイヤー扱いで勝手に歩き回るNPC(自動追尾カメラのテスト対象も兼ねる)
    auto npc0 = Scene::Object::Create<NPC>();
    npc0->SetTranslate(float3(-20.0f, 5.0f, 10.0f));
    RegisterParticipant(npc0, "NPC");

    auto npc1 = Scene::Object::Create<NPC>();
    npc1->SetTranslate(float3(25.0f, 5.0f, -15.0f));
    RegisterParticipant(npc1, "NPC");

    auto npc2 = Scene::Object::Create<NPC>();
    npc2->SetTranslate(float3(-10.0f, 5.0f, -35.0f));
    RegisterParticipant(npc2, "NPC");

    // 拾って投げると導火線で爆発する爆弾(近接範囲ダメージ)
    Scene::Object::Create<Bomb>()->SetTranslate(float3(8.0f, 5.0f, 0));

    // 小さい爆弾(爆風が小さく軽い。爆風がボムに当たると誘爆する)
    Scene::Object::Create<SmallBomb>()->SetTranslate(float3(12.0f, 3.0f, 0));

    // 岩石の投げ物(スフィアコリジョン・重くて転がらない)
    Scene::Object::Create<Rock>()->SetTranslate(float3(16.0f, 5.0f, 0));

    // 投げると当たった瞬間に壊れて中身のバフ・デバフアイテムが出てくる木箱
    Scene::Object::Create<Crate>()->SetTranslate(float3(20.0f, 5.0f, 0));

    // バフ・デバフアイテムは箱からしか入手できないためここでは配置しない

    Scene::Object::Create<Camera>();

    Scene::Object::Create<Crystal>()->SetTranslate(float3(0, 50.0f, 0));

    // 飛び回って投げ物のプールを常に15個保つスポーン源(壊れたぶん次を生成する)
    Scene::Object::Create<Spawner>()->SetTranslate(float3(0, 25.0f, 0));

    // ゲーム画面にUIを表示する
    Scene::Object::Create<PoyPoy_UI>();

    // 試合進行: Finished 時に勝敗結果を保存して GameOver へ遷移する
    game_manager_.OnGameStateChanged = [this](GameManager::GameState state, u32 winner_id) {
        if(state == GameManager::GameState::Finished)
            OnMatchFinished(winner_id);
    };

    if(g_t1_mode == T1Mode::TimeUp)
        game_manager_.SetMatchTime(kT1TimeupMatchSec);

    game_manager_.StartGame();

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
//! @details 1P:WASD+SPACE 2P:矢印+右Shift。既存Player(1P)の既定値と同一なので1P挙動は不変
void InGame::ApplyControlsOnce()
{
    if(controls_applied_)
        return;
    auto p1 = player1_.lock();
    auto p2 = player2_.lock();
    if(p1 == nullptr || p2 == nullptr)
        return;
    if(p1->GetComponent<ComponentStateIdleWalk>() == nullptr || p2->GetComponent<ComponentStateIdleWalk>() == nullptr)
        return;    // まだ正式昇格前(最初のUpdateには昇格済みのはず)

    p1->ConfigureControls(KEY_INPUT_W, KEY_INPUT_S, KEY_INPUT_A, KEY_INPUT_D, KEY_INPUT_SPACE);
    p2->ConfigureControls(KEY_INPUT_UP, KEY_INPUT_DOWN, KEY_INPUT_LEFT, KEY_INPUT_RIGHT, KEY_INPUT_RSHIFT);
    controls_applied_ = true;

    // T2 dev: 設定の読み戻し(両インスタンスへ独立に設定が反映されたことの証明)
    if(g_t2_test) {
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

void InGame::Update()
{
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

            if(seq != nullptr && g_t1_kill_step < seq_len) {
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
        auto p1 = player1_.lock();
        auto p2 = player2_.lock();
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
                    pick1->SetThrowableObj(r1->GetComponent<ComponentThrowable>());
                    pick1->SetCanPickUp(true);
                    pick2->SetThrowableObj(r2->GetComponent<ComponentThrowable>());
                    pick2->SetCanPickUp(true);
                    pick1->ExecutePickUp();
                    pick2->ExecutePickUp();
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
                    t2Log("rocks post-throw r1=(%.1f,%.1f,%.1f) r2=(%.1f,%.1f,%.1f)\n", p.x, p.y, p.z, q.x, q.y, q.z);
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
    participant.reported_  = false;

    participants_.push_back(participant);
    game_manager_.RegisterPlayer(participant.id);    // 同一IDは内部で無視される
}

//! @brief 参加者の死亡を検知して GameManager へ通知する(1回のみ)
void InGame::CheckDeaths()
{
    for(auto& participant : participants_) {
        if(participant.reported_)
            continue;

        auto character = participant.character_.lock();
        if(character == nullptr || !character->IsAlive()) {
            participant.reported_ = true;    // 二重通知防止
            t1Log("death reported id=%u name=%s\n", participant.id, participant.name.c_str());
            game_manager_.OnPlayerDeath(participant.id);
        }
    }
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
    if(winner_id != GameManager::InvalidPlayerID) {
        for(const auto& participant : participants_) {
            if(participant.id == winner_id) {
                result.winner_name = participant.name;
                break;
            }
        }
    }
    GameManager::SetLastResult(result);

    t1Log("match finished: winner_id=%u winner='%s' time_up=%d\n",
          winner_id, result.winner_name.c_str(), result.time_up ? 1 : 0);

    Scene::Change(Scene::GetScene<PoyPoy_GameOver>());
}

}    // namespace PoyPoy
