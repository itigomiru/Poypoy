//---------------------------------------------------------------------------
//!	@file	PoyPoy_PsychoEffect.cpp
//! @brief	必殺技の、弾が消えたあとにも残る演出
//---------------------------------------------------------------------------
#include "PoyPoy_PsychoEffect.h"
#include "PoyPoy_Params.h"
#include <System/Graphics/NativeEffects.h>
#include <algorithm>
#include <cmath>

namespace PoyPoy {
namespace {
constexpr float LAUNCH_LIFE   = 0.45f;    //!< 足元の魔法陣が消えるまでの時間(秒)
constexpr float LAUNCH_RADIUS = 26.0f;    //!< 足元の魔法陣が広がりきった半径
constexpr float LAUNCH_HEIGHT = 0.7f;     //!< 足元の魔法陣の高さ
constexpr float LAUNCH_SPIN   = 5.0f;     //!< 足元の魔法陣が回る角度(ラジアン)

const Param AURA_RADIUS("Psycho", "AuraRadius", 17.0f, 0.1f);    //!< 構えている間の、足元の魔法陣の半径(伸び縮みの真ん中)
const Param AURA_SWING("Psycho", "AuraSwing", 5.0f, 0.0f);    //!< 足元の魔法陣が伸び縮みする幅
const Param AURA_SPEED("Psycho", "AuraSpeed", 1.6f, 0.0f);    //!< 足元の魔法陣が1秒に伸び縮みする回数
const Param AURA_HEIGHT("Psycho", "AuraHeight", 30.0f, 0.0f);    //!< 足元から立ちのぼるオーラの高さ
constexpr float AURA_START      = 0.15f;    //!< オーラが出きるまでの時間(秒)
constexpr float AURA_SPIN       = 1.5f;     //!< 足元の魔法陣が回る速さ(ラジアン/秒)
constexpr int   AURA_FLAMES     = 32;       //!< 立ちのぼる炎の本数
constexpr int   AURA_POINTS     = 10;       //!< 炎1本の点の数
constexpr float AURA_RISE_SPEED = 2.6f;     //!< 炎が1秒に立ちのぼる回数
constexpr float AURA_WIDTH      = 6.0f;     //!< 炎の根元の太さ
constexpr float AURA_INSIDE     = 0.80f;    //!< 炎が出る所(魔法陣の半径に対する割合)
constexpr float AURA_FLARE      = 0.18f;    //!< 炎の真ん中が外へふくらむ割合
constexpr float AURA_ROOT       = 0.45f;    //!< 炎の根元をぼかす割合(四角く切れて見えないように)
constexpr float AURA_WHITE      = 0.45f;    //!< 炎の芯を白に近づける割合
constexpr float AURA_LIGHT      = 5.0f;     //!< 構えている間に周りを照らす強さ
constexpr float AURA_LIGHT_RANGE = 45.0f;   //!< 構えている間に周りを照らす距離
constexpr float AURA_LIGHT_RISE = 8.0f;     //!< 照らす光の高さ
constexpr float AURA_WAVE       = 1.2f;     //!< 炎の揺れる幅

constexpr float BOLT_INTERVAL  = 0.045f;    //!< 稲妻の形を変える間隔(秒)
constexpr int   BOLT_POINTS    = 9;         //!< 稲妻1本の点の数
constexpr float BOLT_GAIN      = 3.0f;      //!< 稲妻の明るさ
constexpr float THUNDER_LIFE   = 0.5f;      //!< 電撃が消えるまでの時間(秒)
constexpr int   THUNDER_BOLTS  = 7;         //!< 電撃の本数
constexpr float THUNDER_REACH  = 20.0f;     //!< 電撃の長さ
constexpr float THUNDER_WIDTH  = 1.3f;      //!< 電撃の太さ
constexpr float THUNDER_LIGHT  = 5.0f;      //!< 電撃が周りを照らす強さ
constexpr float THUNDER_LIGHT_RANGE = 45.0f;    //!< 電撃が周りを照らす距離
constexpr float STRIKE_RATE    = 0.45f;     //!< 空からの落雷を出しておく割合(消えるまでの時間に対する)
constexpr float STRIKE_HEIGHT  = 90.0f;     //!< 落雷の高さ
constexpr float STRIKE_WIDTH   = 3.2f;      //!< 落雷の太さ

constexpr float DARK_LIFE   = 0.55f;    //!< 闇が消えるまでの時間(秒)
constexpr int   DARK_ARMS   = 8;        //!< 闇の本数
constexpr int   DARK_POINTS = 12;       //!< 闇1本の点の数
constexpr float DARK_REACH  = 24.0f;    //!< 闇が広がる長さ
constexpr float DARK_CURL   = 1.6f;     //!< 闇が渦を巻く角度(ラジアン)
constexpr float DARK_WIDTH  = 4.5f;     //!< 闇の太さ
constexpr float DARK_SCALE  = 14.0f;    //!< 闇の煙の広がり

constexpr float TRAIL_LIFE = 0.3f;    //!< 軌跡が消えるまでの時間(秒)

//! @brief 番号から決まる、ばらついた値の取得(同じ番号なら同じ値)
//! @return -1.0～1.0
float Noise(u32 seed)
{
    seed ^= seed >> 16;
    seed *= 0x7feb352du;
    seed ^= seed >> 15;
    seed *= 0x846ca68bu;
    seed ^= seed >> 16;
    return static_cast<float>(seed & 0xffffu) / 32767.5f - 1.0f;
}

float3 NoiseVector(u32 seed)
{
    return {Noise(seed * 3u + 1u), Noise(seed * 3u + 2u), Noise(seed * 3u + 3u)};
}

DirectX::XMFLOAT3 ToXM(const float3& v)
{
    return DirectX::XMFLOAT3(v.x, v.y, v.z);
}
}    // namespace

float3 PsychoEffect::RandomDirection(u32 seed)
{
    const float3 way = NoiseVector(seed);
    return (float)length(way) > 0.01f ? float3(normalize(way)) : float3(0.0f, 1.0f, 0.0f);
}

void PsychoEffect::DrawBolt(const float3& from, const float3& to, float jitter, float width, float alpha, u32 seed)
{
    RibbonLook bolt;
    for(int i = 0; i < BOLT_POINTS; ++i) {
        const float  t = static_cast<float>(i) / (BOLT_POINTS - 1);
        const float3 p = from + (to - from) * t + NoiseVector(seed + 1u + static_cast<u32>(i)) * (i == 0 ? 0.0f : jitter);
        bolt.points[bolt.count++] = ToXM(p);
    }
    bolt.headWidth = width;
    bolt.tailWidth = width * 0.3f;
    bolt.color     = DirectX::XMFLOAT3(1.0f, 0.80f, 0.15f);
    bolt.core      = DirectX::XMFLOAT3(1.0f, 1.0f, 0.90f);
    bolt.coreWidth = 0.35f;
    bolt.gain      = BOLT_GAIN;
    bolt.cover     = 0.5f;
    bolt.headAlpha = alpha;
    bolt.tailAlpha = alpha * 0.6f;
    NativeEffects::DrawRibbon(bolt);
}

void PsychoEffect::DrawAura(PsychoType type, const float3& pos, float time)
{
    const float start  = (std::min)(time / AURA_START, 1.0f);
    const float radius = (AURA_RADIUS + AURA_SWING * sinf(time * AURA_SPEED * DirectX::XM_2PI)) * start;
    const bool  dark   = type == PsychoType::Chaser;
    const float3 base  = ComponentPsycho::GetTypeColor(type);
    const auto   color = ToXM(base);
    const auto   core  = dark ? DirectX::XMFLOAT3(0.02f, 0.0f, 0.05f) : ToXM(base + (float3(1.0f, 1.0f, 1.0f) - base) * AURA_WHITE);

    CircleLook circle;
    circle.center  = DirectX::XMFLOAT3(pos.x, (float)pos.y + LAUNCH_HEIGHT, pos.z);
    circle.radius  = radius;
    circle.color   = color;
    circle.opacity = start;
    circle.angle   = time * AURA_SPIN;
    circle.light   = 0.0f;
    NativeEffects::DrawCircle(circle);

    // 照らす光は1つにまとめて強さを一定にする(伸び縮みや炎の揺れに合わせると、地面がちらつく)
    NativeEffects::DrawLight({DirectX::XMFLOAT3(pos.x, (float)pos.y + AURA_LIGHT_RISE, pos.z), AURA_LIGHT_RANGE, color, AURA_LIGHT * start});

    // 根元が太く先の細い炎を、足元をぐるっと囲んで、1本ずつずらして立ちのぼらせる
    for(int i = 0; i < AURA_FLAMES; ++i) {
        const float  cycle  = time * AURA_RISE_SPEED + static_cast<float>(i) * 0.618f;
        const float  rate   = cycle - floorf(cycle);
        const u32    seed   = static_cast<u32>(cycle) * 97u + static_cast<u32>(i);
        const float  angle  = DirectX::XM_2PI * (static_cast<float>(i) + Noise(seed) * 0.4f) / AURA_FLAMES;
        const float3 out    = float3(cosf(angle), 0.0f, sinf(angle));
        const float3 side   = float3(-sinf(angle), 0.0f, cosf(angle));
        const float  height = AURA_HEIGHT * (0.75f + 0.35f * Noise(seed + 1u)) * start;
        const float  bottom = height * rate * 0.5f;    // 根元も浮き上がりながら消えていく

        RibbonLook flame;
        for(int k = 0; k < AURA_POINTS; ++k) {
            const float t     = static_cast<float>(k) / (AURA_POINTS - 1);
            const float reach = radius * AURA_INSIDE * (1.0f + AURA_FLARE * sinf(t * DirectX::XM_PI));
            const float wave  = AURA_WAVE * t * sinf(t * 5.0f - time * 14.0f + static_cast<float>(i));
            const float rise  = LAUNCH_HEIGHT + bottom + height * t * (0.3f + 0.7f * rate);
            flame.points[flame.count++] = ToXM(pos + out * reach + side * wave + float3(0.0f, rise, 0.0f));
        }
        const float alpha = sinf(rate * DirectX::XM_PI) * start;
        flame.headWidth = AURA_WIDTH;
        flame.tailWidth = AURA_WIDTH * 0.1f;
        flame.color     = color;
        flame.core      = core;
        flame.coreWidth = 0.25f;
        flame.gain      = 1.8f;
        flame.cover     = dark ? 0.8f : 0.35f;
        flame.headFade  = AURA_ROOT;
        flame.headAlpha = alpha * 0.8f;
        flame.tailAlpha = 0.0f;
        NativeEffects::DrawRibbon(flame);
    }
}

PsychoEffectPtr PsychoEffect::Spawn(Kind kind, const float3& pos, float life)
{
    auto effect = Scene::Object::Create<PsychoEffect>();
    effect->SetName("PsychoEffect");
    effect->kind_ = kind;
    effect->pos_  = pos;
    effect->life_ = life;
    return effect;
}

void PsychoEffect::SpawnLaunch(PsychoType type, const float3& pos)
{
    Spawn(Kind::Launch, pos, LAUNCH_LIFE)->type_ = type;
}

void PsychoEffect::SpawnHit(PsychoType type, const float3& pos)
{
    if(type == PsychoType::Thunder) {
        Spawn(Kind::Thunder, pos, THUNDER_LIFE);
    }
    else if(type == PsychoType::Chaser) {
        static const int smoke = NativeEffects::LoadPreset("darkburst");
        NativeEffects::Play(smoke, ToXM(pos), DARK_SCALE);
        Spawn(Kind::Dark, pos, DARK_LIFE);
    }
}

void PsychoEffect::SpawnTrail(const RibbonLook& trail)
{
    if(trail.count >= 2)
        Spawn(Kind::Trail, float3(0.0f, 0.0f, 0.0f), TRAIL_LIFE)->trail_ = trail;
}

void PsychoEffect::Update()
{
    Super::Update();

    time_ += GetDeltaTime();
    if(time_ >= life_) {
        Scene::Object::Release(SharedThis());
        return;
    }

    const float rate = time_ / life_;
    switch(kind_) {
    case Kind::Launch:
        DrawLaunch(rate);
        break;
    case Kind::Thunder:
        DrawThunder(rate);
        break;
    case Kind::Dark:
        DrawDark(rate);
        break;
    case Kind::Trail:
        DrawTrail(rate);
        break;
    }
}

void PsychoEffect::DrawLaunch(float rate) const
{
    const float   rest  = 1.0f - rate;
    const float   grow  = 1.0f - rest * rest * rest;    // 出だしほど速く広がる
    const float3& color = ComponentPsycho::GetTypeColor(type_);
    CircleLook    circle;
    circle.center  = DirectX::XMFLOAT3(pos_.x, (float)pos_.y + LAUNCH_HEIGHT, pos_.z);
    circle.radius  = LAUNCH_RADIUS * (0.3f + 0.7f * grow);
    circle.color   = ToXM(color);
    circle.opacity = rest;
    circle.angle   = LAUNCH_SPIN * grow;
    NativeEffects::DrawCircle(circle);
}

void PsychoEffect::DrawThunder(float rate) const
{
    const float rest = 1.0f - rate;
    const u32   step = static_cast<u32>(time_ / BOLT_INTERVAL) + static_cast<u32>(fabsf((float)pos_.x * 7.0f));
    for(int i = 0; i < THUNDER_BOLTS; ++i) {
        const u32    seed = (step * 31u + static_cast<u32>(i)) * 64u;
        const float3 to   = pos_ + RandomDirection(seed) * THUNDER_REACH;
        DrawBolt(pos_, to, THUNDER_REACH * 0.16f, THUNDER_WIDTH, rest, seed);
    }

    const float3& color = ComponentPsycho::GetTypeColor(PsychoType::Thunder);
    NativeEffects::DrawLight({ToXM(pos_), THUNDER_LIGHT_RANGE, ToXM(color), THUNDER_LIGHT * rest});

    // 当たった瞬間だけ、空から落雷を落とす
    if(rate < STRIKE_RATE)
        DrawBolt(pos_, pos_ + float3(0.0f, STRIKE_HEIGHT, 0.0f), STRIKE_HEIGHT * 0.06f, STRIKE_WIDTH, 1.0f - rate / STRIKE_RATE, step * 977u);
}

void PsychoEffect::DrawDark(float rate) const
{
    const float rest = 1.0f - rate;
    const float grow = 1.0f - rest * rest * rest;
    for(int i = 0; i < DARK_ARMS; ++i) {
        const float turn = DirectX::XM_2PI * static_cast<float>(i) / DARK_ARMS;
        const float rise = i % 2 == 0 ? 0.45f : 0.05f;    // 1本おきに斜め上へ伸ばす

        RibbonLook arm;
        for(int k = 0; k < DARK_POINTS; ++k) {
            const float t     = static_cast<float>(k) / (DARK_POINTS - 1);
            const float angle = turn + DARK_CURL * (t + rate);
            const float reach = DARK_REACH * grow * t;
            arm.points[arm.count++] = ToXM(pos_ + float3(cosf(angle), rise, sinf(angle)) * reach);
        }
        arm.headWidth = DARK_WIDTH * (0.4f + 0.6f * rest);
        arm.tailWidth = arm.headWidth * 0.15f;
        arm.color     = DirectX::XMFLOAT3(0.60f, 0.12f, 1.0f);
        arm.core      = DirectX::XMFLOAT3(0.02f, 0.0f, 0.05f);
        arm.coreWidth = 0.5f;
        arm.gain      = 1.8f;
        arm.cover     = 1.0f;
        arm.headAlpha = rest;
        arm.tailAlpha = rest * 0.5f;
        NativeEffects::DrawRibbon(arm);
    }
}

void PsychoEffect::DrawTrail(float rate) const
{
    const float rest = 1.0f - rate;
    RibbonLook  trail = trail_;
    trail.headWidth *= rest;
    trail.headAlpha *= rest;
    trail.tailAlpha *= rest;
    NativeEffects::DrawRibbon(trail);
}
}    // namespace PoyPoy
