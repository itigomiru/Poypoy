//---------------------------------------------------------------------------
//!	@file	PoyPoy_MeteorOrb.cpp
//! @brief	必殺技のメテオと一緒に落ちてくる小さなオーブ
//---------------------------------------------------------------------------
#include "PoyPoy_MeteorOrb.h"
#include "PoyPoy_Bomb.h"
#include "PoyPoy_Params.h"
#include <System/Graphics/NativeEffects.h>
#include <algorithm>
#include <cmath>
#include <random>

namespace PoyPoy {
namespace {
const Param ORB_COUNT("Psycho_METEOR", "OrbCount", 3.0f, 0.0f, 8.0f);    //!< 一緒に落ちるオーブの数
const Param ORB_RADIUS("Psycho_METEOR", "OrbBlastRadius", 9.0f, 0.1f);    //!< オーブの爆風の半径
const Param ORB_DAMAGE("Psycho_METEOR", "OrbDamage", 10.0f);    //!< オーブの爆風のダメージ
const Param ORB_DELAY("Psycho_METEOR", "OrbDelay", 0.08f, 0.0f);    //!< オーブが1つずつ遅れて落ちる間隔(秒)

constexpr float DISTANCE      = 1.05f;     //!< メテオから離す距離(メテオの爆風の半径に対する割合)
constexpr float FIRST_ANGLE   = -DirectX::XM_PIDIV2;    //!< 最初のオーブの角度(ラジアン。画面の上側。3つなら上向きの三角形になる)
constexpr float START_HEIGHT  = 110.0f;    //!< 見え始める高さ(メテオより高くして、必ず後に落とす)
constexpr float SLANT         = 32.0f;     //!< 斜めに落ちるための、見え始める所の横へのずれ
constexpr float ORB_SIZE      = 2.6f;      //!< オーブの大きさ(半径)
constexpr float TAIL_LENGTH   = 42.0f;     //!< 尾の長さ
constexpr float BLAST_KNOCK   = 1.0f;      //!< オーブのノックバック倍率
constexpr float MARK_HEIGHT   = 0.6f;      //!< 落ちる場所の印の高さ
constexpr float MARK_SPIN     = 4.0f;      //!< 落ちる場所の印が回る速さ(ラジアン/秒)
constexpr DirectX::XMFLOAT3 ORB_COLOR = {0.25f, 0.70f, 1.0f};    //!< オーブの色

DirectX::XMFLOAT3 ToXM(const float3& v)
{
    return DirectX::XMFLOAT3(v.x, v.y, v.z);
}
}    // namespace

void MeteorOrb::SpawnShower(const float3& center, float radius, float speed, const std::weak_ptr<Object>& thrower, const Victims& victims)
{
    static std::mt19937                   rng{std::random_device{}()};
    std::uniform_real_distribution<float> random(-1.0f, 1.0f);

    const int   count = static_cast<int>(ORB_COUNT);
    const float side  = random(rng) * DirectX::XM_PI;    // 流星群に見えるよう、全部同じ向きから降らせる
    for(int i = 0; i < count; ++i) {
        const float  angle = FIRST_ANGLE + DirectX::XM_2PI * i / count;
        const float3 start = float3(cosf(side) * SLANT, START_HEIGHT, sinf(side) * SLANT);

        auto orb      = Scene::Object::Create<MeteorOrb>();
        orb->SetName("MeteorOrb");
        orb->point_   = center + float3(cosf(angle), 0.0f, sinf(angle)) * (radius * DISTANCE);
        orb->way_     = -normalize(start);
        orb->speed_   = speed;
        orb->left_    = (float)length(start) + speed * ORB_DELAY * i;
        orb->thrower_ = thrower;
        orb->victims_ = victims;
    }
}

void MeteorOrb::Update()
{
    Super::Update();

    const float dt  = GetDeltaTime();
    time_          += dt;
    left_          -= speed_ * dt;
    if(left_ <= 0.0f) {
        Blast::Spawn(point_, ORB_RADIUS, ORB_DAMAGE, thrower_, BLAST_KNOCK, victims_, BlastColor::Blue);
        Scene::Object::Release(SharedThis());
        return;
    }

    CircleLook mark;
    mark.center = DirectX::XMFLOAT3(point_.x, MARK_HEIGHT, point_.z);
    mark.radius = ORB_RADIUS;
    mark.color  = ORB_COLOR;
    mark.angle  = time_ * MARK_SPIN;
    NativeEffects::DrawCircle(mark);

    const float3 pos = point_ - way_ * left_;
    if((float)pos.y > START_HEIGHT)
        return;

    SphereLook orb;
    orb.center = ToXM(pos);
    orb.radius = ORB_SIZE;
    orb.color  = ORB_COLOR;
    orb.body   = 0.8f;
    orb.rim    = 1.0f;
    NativeEffects::DrawSphere(orb);

    RibbonLook tail;
    tail.points[tail.count++] = ToXM(pos);
    tail.points[tail.count++] = ToXM(pos - way_ * TAIL_LENGTH);
    tail.headWidth = ORB_SIZE * 1.2f;
    tail.color     = DirectX::XMFLOAT3(0.10f, 0.45f, 1.0f);
    tail.core      = DirectX::XMFLOAT3(0.75f, 0.95f, 1.0f);
    tail.coreWidth = 0.35f;
    tail.gain      = 2.2f;
    tail.cover     = 0.3f;
    tail.light     = 1.0f;
    NativeEffects::DrawRibbon(tail);
}
}    // namespace PoyPoy
