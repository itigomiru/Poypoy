//---------------------------------------------------------------------------
//!	@file	PoyPoy_HitFeel.cpp
//! @brief	攻撃が当たったときの手ごたえ(画面の揺れとヒットストップ)
//---------------------------------------------------------------------------
#include "PoyPoy_HitFeel.h"
#include "PoyPoy_Params.h"
#include "PoyPoy_Sound.h"
#include <System/SystemMain.h>
#include <algorithm>
#include <cmath>

namespace PoyPoy::HitFeel {
namespace {
const Param SHAKE_PIXELS("HitFeel", "ShakePixels", 8.0f, 0.0f, 100.0f);    //!< 一番強い揺れの幅(1280x720の画面でのピクセル数。0で揺れない)
const Param SHAKE_TIME("HitFeel", "ShakeTime", 0.35f, 0.01f, 2.0f);        //!< 揺れが収まるまでの時間(秒)
const Param KICK_RATE("HitFeel", "ShakeKickRate", 3.0f, 1.0f, 10.0f);      //!< 揺れ始めだけ、揺れの幅を大きくする倍率
const Param KICK_TIME("HitFeel", "ShakeKickTime", 0.1f, 0.0f, 2.0f);       //!< 揺れの幅を大きくしている時間(秒)
const Param SHAKE_DAMAGE("HitFeel", "ShakeDamage", 8.0f);                  //!< これ以上のダメージで画面を揺らす
const Param SHAKE_PSYCHO("HitFeel", "ShakePsychoBlast", 1.0f, 0.0f, 1.0f);    //!< 必殺技の爆発で揺らす強さ(1で一番強い揺れ)
const Param STOP_DAMAGE("HitFeel", "StopDamage", 20.0f);                   //!< これ以上のダメージで時間を止める
const Param STOP_TIME("HitFeel", "StopTime", 0.06f, 0.0f, 0.5f);           //!< 大ダメージで止める時間(秒。0で止めない)
const Param STOP_TIME_KO("HitFeel", "StopTimeKO", 0.12f, 0.0f, 0.5f);      //!< 倒したときに止める時間(秒。0で止めない)
const Param STOP_INTERVAL("HitFeel", "StopInterval", 0.6f);                //!< 一度止めてから、次に大ダメージで止められるようになるまでの時間(秒)

const Param SLOW_TIME_KO("HitFeel", "SlowTimeKO", 0.3f, 0.0f, 2.0f);       //!< 倒したあと、ゆっくりになる時間(秒。0でゆっくりにしない)
const Param SLOW_TIME_END("HitFeel", "SlowTimeEnd", 1.0f, 0.0f, 3.0f);     //!< 試合が決まったあと、ゆっくりになる時間(秒)

constexpr float SLOW_SCALE     = 0.35f;    //!< ゆっくりになっている間の時間の速さ
constexpr float SLOW_RETURN    = 0.15f;    //!< ゆっくりから元の速さへ戻る時間(秒)
constexpr float HEAVY_SHAKE    = 0.35f;    //!< 重い物が落ちたときの揺れの強さ
constexpr float FULL_DAMAGE    = 30.0f;    //!< 揺れが一番強くなるダメージ
constexpr float BLAST_RATE     = 0.5f;     //!< 爆発だけのときの揺れの強さ(当たったときに対する割合)
constexpr float STOP_SCALE     = 0.05f;    //!< 止めている間の時間の速さ(0にすると経過時間を使う処理が正しく動かない)
constexpr float KICK_FADE      = 0.03f;    //!< 揺れ始めの大きな揺れから、普通の揺れへ戻す時間(秒。急に戻して画面が飛ばないように)
constexpr float SHAKE_SPEED_X  = 95.0f;    //!< 左右の揺れの速さ(ラジアン/秒)
constexpr float SHAKE_SPEED_Y  = 121.0f;   //!< 上下の揺れの速さ(ラジアン/秒。左右とずらして、同じ道を往復しないようにする)

float g_shake      = 0.0f;    //!< 揺れの強さ(0.0～1.0)
float g_shake_time = 0.0f;    //!< 揺れ始めてからの時間(秒)
float g_stop       = 0.0f;    //!< 時間を止める残り時間(秒)
float g_slow       = 0.0f;    //!< ゆっくりにする残り時間(秒。止めている間は減らない)
float g_interval   = 0.0f;    //!< 次に大ダメージで止められるようになるまでの時間(秒)

//! @brief 今残っている揺れの強さ(だんだん弱くなる)
float ShakeRate()
{
    const float rest = (std::max)(1.0f - g_shake_time / SHAKE_TIME, 0.0f);
    return g_shake * rest * rest;
}

//! @brief 揺らす(今の揺れのほうが強ければ何もしない。重なっても足さないので、強くなりすぎない)
void Shake(float rate)
{
    rate = std::clamp(rate, 0.0f, 1.0f);
    if(rate <= ShakeRate())
        return;
    g_shake      = rate;
    g_shake_time = 0.0f;
}
}    // namespace

void Reset()
{
    g_shake      = 0.0f;
    g_shake_time = 0.0f;
    g_stop       = 0.0f;
    g_slow       = 0.0f;
    g_interval   = 0.0f;
    SetTimeScale(1.0f);
}

void Update()
{
    // 止めている間も数えられるように、実際の時間で進める
    const float dt = GetRealDeltaTime();
    g_shake_time += dt;
    g_interval    = (std::max)(g_interval - dt, 0.0f);
    if(g_stop > 0.0f) {
        g_stop -= dt;
        SetTimeScale(STOP_SCALE);
    }
    else if(g_slow > 0.0f) {
        g_slow          -= dt;
        const float rate = std::clamp(g_slow / SLOW_RETURN, 0.0f, 1.0f);
        SetTimeScale(1.0f + (SLOW_SCALE - 1.0f) * rate);
    }
    else {
        SetTimeScale(1.0f);
    }
}

void OnDamage(float damage, bool knocked_out)
{
    Sound::Play(knocked_out ? Sound::SE::KnockOut : Sound::SE::Hit);

    if(knocked_out)
        Shake(1.0f);
    else if(damage >= SHAKE_DAMAGE)
        Shake(damage / FULL_DAMAGE);

    // 爆発などで続けて当たっても、何度も止まって操作しづらくならないように間を空ける。倒したときは必ず止める
    if(!knocked_out && (damage < STOP_DAMAGE || g_interval > 0.0f))
        return;
    g_stop     = (std::max)(g_stop, knocked_out ? STOP_TIME_KO.Get() : STOP_TIME.Get());
    g_interval = g_stop + STOP_INTERVAL;
    if(knocked_out)
        g_slow = (std::max)(g_slow, SLOW_TIME_KO.Get());
}

void OnBlast(float damage)
{
    Sound::Play(Sound::SE::Blast);
    Shake(damage / FULL_DAMAGE * BLAST_RATE);
}

void OnPsychoBlast()
{
    Shake(SHAKE_PSYCHO);
}

void OnHeavyLand()
{
    Sound::Play(Sound::SE::Land);
    Shake(HEAVY_SHAKE);
}

void OnFinish()
{
    Sound::Play(Sound::SE::Finish);
    g_slow = SLOW_TIME_END;
}

float2 GetShake()
{
    // 当たった瞬間を強く感じるよう、揺れ始めだけ幅を大きくする
    const float kick  = std::clamp(1.0f - (g_shake_time - KICK_TIME) / KICK_FADE, 0.0f, 1.0f);
    const float width = ShakeRate() * SHAKE_PIXELS * (1.0f + (KICK_RATE - 1.0f) * kick);
    return float2(cosf(g_shake_time * SHAKE_SPEED_X) * width, sinf(g_shake_time * SHAKE_SPEED_Y) * width);
}

}    // namespace PoyPoy::HitFeel
