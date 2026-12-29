//---------------------------------------------------------------------------
//!	@file	PoyPoy_Transition.cpp
//! @brief	画面を切り替えるときの演出
//---------------------------------------------------------------------------
#include "PoyPoy_Transition.h"
#include "PoyPoy_Loading.h"
#include "PoyPoy_Params.h"
#include "PoyPoy_Sound.h"
#include "PoyPoy_UIDraw.h"
#include <System/Utils/UIBackend.h>
#include <algorithm>

namespace PoyPoy::Transition {
namespace {
const Param CLOSE_TIME("Transition", "CloseTime", 0.5f, 0.01f);     //!< 閉じるのにかける時間(秒)
const Param HOLD_TIME("Transition", "HoldTime", 0.2f);              //!< 閉じたまま見せる時間(秒)
const Param OPEN_TIME("Transition", "OpenTime", 0.55f, 0.01f);      //!< 開くのにかける時間(秒)
const Param FADE_TIME("Transition", "FadeTime", 0.15f, 0.01f);      //!< 短いフェードの、暗くする時間と戻す時間(秒)

constexpr float BAR_SPEED = 12.0f;    //!< 読み込みの輪が、実際の進み具合に追いつく速さ(毎秒の割合)
constexpr float BAR_FULL  = 0.99f;    //!< 読み込みの輪が1周したとみなす割合
constexpr float SPIN_EASE = 20.0f;    //!< 魔法陣が止まるときと回り出すときの速さ(毎秒の割合)
constexpr float SPIN_STOP = 0.05f;    //!< 魔法陣が止まったとみなす速さの割合
constexpr float STEP_MAX = 1.0f / 30.0f;    //!< 1フレームで進める時間の上限(秒。シーンの準備で止まったぶんを飛ばさないように)

//! 演出の段階
enum class Phase : u32 {
    None,     //!< 何もしていない
    Close,    //!< 閉じている途中
    Load,     //!< 閉じたまま、モデルを読んでいる
    Hold,     //!< 切り替えて、閉じたまま待っている
    Open,     //!< 開いている途中
};

Phase          g_phase = Phase::None;      //!< 今の段階
Type           g_type  = Type::Circle;     //!< 演出の種類
float          g_cover = 0.0f;             //!< 閉じている割合(0.0で全部見える、1.0で全部隠れる)
float          g_hold  = 0.0f;             //!< 閉じてからの時間(秒)
float          g_bar   = 0.0f;             //!< 読み込みの輪の、表示中の割合(0.0～1.0)
float          g_time  = 0.0f;             //!< 魔法陣と星を動かす時間(秒)
float          g_spin  = 1.0f;             //!< 魔法陣と星を動かす速さの割合(0.0～1.0)
int            g_last  = 0;                //!< 前に時間を進めた時刻(ミリ秒)
Scene::BasePtr g_next;                     //!< 次のシーン

//! @brief 次のシーンに切り替えて、閉じたまま待つ段階に移る
void ChangeScene()
{
    Scene::Change(g_next);
    g_next.reset();
    g_hold  = 0.0f;
    g_phase = Phase::Hold;
}
}    // namespace

void To(const Scene::BasePtr& scene, Type type)
{
    if(IsClosing())
        return;

    Params::Update();
    g_next  = scene;
    g_type  = type;
    g_phase = Phase::Close;
    if(type != Type::Fade)
        Sound::Play(Sound::SE::Transition);

    // 演出はImGui経路だけで描けるので、DxLib経路では待たずに切り替える
    if(GetUIBackend() != UIBackend::IMGUI)
        g_cover = 1.0f;
}

bool IsClosing()
{
    return g_phase == Phase::Close || g_phase == Phase::Load;
}

bool IsPlaying()
{
    return g_phase != Phase::None;
}

void Update()
{
    // ヒットストップなどで遅くならないよう、実際の時間で進める
    const int   now = GetNowCount();
    const float dt  = std::clamp((now - g_last) * 0.001f, 0.0f, STEP_MAX);
    g_last          = now;

    const bool fade = g_type == Type::Fade;
    bool       stop = false;    // 魔法陣を止めるか
    switch(g_phase) {
    case Phase::Close:
        g_cover = (std::min)(g_cover + dt / (fade ? FADE_TIME : CLOSE_TIME), 1.0f);
        if(g_cover >= 1.0f && g_hold > 0.0f) {
            // 全部隠れた画面を1回出してから切り替える(次のシーンの準備で止まっても、隠れたままに見える)
            if(g_type == Type::Loading) {
                Loading::Start();
                g_bar   = 0.0f;
                g_phase = Phase::Load;
            }
            else
                ChangeScene();
        }
        else if(g_cover >= 1.0f)
            g_hold = dt;
        break;
    case Phase::Load:
        // 読む物がなければ、輪は出さない。試合の準備で画面が一瞬止まるので、魔法陣をゆるやかに止めてから切り替える
        if(const bool first = g_bar <= 0.0f; Loading::Update() && (first || g_bar >= BAR_FULL)) {
            stop = true;
            if(g_spin < SPIN_STOP) {
                Loading::Finish();
                ChangeScene();
            }
            break;
        }
        g_bar += (Loading::GetProgress() - g_bar) * (std::min)(BAR_SPEED * dt, 1.0f);
        break;
    case Phase::Hold:
        g_hold += dt;
        if(g_hold > (fade ? 0.0f : HOLD_TIME.Get())) {
            g_hold  = 0.0f;
            g_phase = Phase::Open;
        }
        break;
    case Phase::Open:
        g_cover = (std::max)(g_cover - dt / (fade ? FADE_TIME : OPEN_TIME), 0.0f);
        if(g_cover <= 0.0f)
            g_phase = Phase::None;
        break;
    default:
        break;
    }
    g_spin += ((stop ? 0.0f : 1.0f) - g_spin) * (std::min)(SPIN_EASE * dt, 1.0f);
    g_time += dt * g_spin;
}

void Draw()
{
    if(g_phase == Phase::None)
        return;

    // 始めと終わりをゆるやかにする
    const float rate = g_cover * g_cover * (3.0f - 2.0f * g_cover);
    UIDraw::SetFront(true);
    if(g_type == Type::Fade)
        UIDraw::Dim(rate);
    else
        UIDraw::Shutter(rate, g_time, g_phase == Phase::Load ? g_bar : 0.0f);
    UIDraw::SetFront(false);
}

}    // namespace PoyPoy::Transition
