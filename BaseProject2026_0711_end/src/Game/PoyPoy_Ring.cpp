//---------------------------------------------------------------------------
//!	@file	PoyPoy_Ring.cpp
//! @brief	PoyPoy_Ring
//---------------------------------------------------------------------------

#include "PoyPoy_Ring.h"
#include "PoyPoy_Character.h"
#include "PoyPoy_Throwable.h"
#include "Component/ComponentKnockback.h"
#include "Component/ComponentPsycho.h"
#include "Component/ComponentThrowable.h"
#include <System/Component/ComponentCollisionCapsule.h>
#include <System/Component/ComponentCollisionSphere.h>
#include <System/Graphics/NativeEffects.h>
#include <algorithm>
#include <cmath>

namespace PoyPoy {
namespace {
constexpr float BODY_RADIUS  = 5.0f;     //!< キャラクターの体の半径(壁にめり込ませない距離)
constexpr float BOUNCE_RATE  = 0.7f;     //!< 投げ物が跳ね返ったあとに残る、壁に垂直な速さの割合
constexpr float NEAR_RANGE   = 20.0f;    //!< 壁が反応し始める、壁からキャラクターの中心までの距離
constexpr float NEAR_WIDTH   = 22.0f;    //!< 反応する壁の範囲(一番近い所から左右それぞれの距離)
constexpr float NEAR_BOOST   = 2.2f;     //!< 反応している所の明るさの倍率

constexpr float OUT_MARGIN   = 20.0f;     //!< 壁を突き抜けたとみなす、壁からはみ出た距離
constexpr float OUT_SPEED    = 150.0f;    //!< 処理落ちで一度に進んだぶんを脱落にしないための余裕(1秒あたりの距離)
constexpr float FALL_LIMIT_Y = -50.0f;    //!< これより下に落ちたら場外とみなす高さ

constexpr float WALL_HEIGHT  = 26.0f;    //!< 見た目の壁の高さ
constexpr float WALL_OPACITY = 0.8f;     //!< 壁の濃さ
constexpr int   SPARKS       = 900;      //!< 立ち上る粒の数
constexpr float SPARK_SIZE   = 0.9f;     //!< 粒の大きさ
constexpr float SPARK_SPEED  = 9.0f;     //!< 粒が昇る速さ(1秒あたりの距離)

constexpr int SLIDE_STEPS = 32;    //!< 壁に沿って滑る道筋を求めるときの分割数
constexpr int LINE_COUNT  = 64;    //!< エフェクト無効時に線で描く円の分割数

const DirectX::XMFLOAT3 WALL_COLOR = {0.25f, 0.70f, 1.0f};    //!< 普段の色(水色)
const DirectX::XMFLOAT3 NEAR_COLOR = {1.0f, 0.82f, 0.12f};    //!< キャラクターが近づいた所の色(黄色)

//! @brief 高さを除いた位置(ステージ中央からの水平の位置)
float3 Flat(const float3& pos)
{
    return float3(pos.x, 0.0f, pos.z);
}

//! @brief 投げ物の当たり判定の中心の位置を取得(カプセルは原点が端にある)
float3 GetCenter(Object* item)
{
    const matrix world  = item->GetWorldMatrix();
    float3       center = world.translate();
    if(auto capsule = item->GetComponent<ComponentCollisionCapsule>())
        center += normalize(float3(world._21, world._22, world._23)) * (capsule->GetHeight() * 0.5f);
    return center;
}

//! @brief 投げ物の当たり判定の中心から、壁の方向の端までの距離を取得
//! @param item 投げ物
//! @param out  壁への向き(単位ベクトル)
float GetExtent(Object* item, const float3& out)
{
    if(auto capsule = item->GetComponent<ComponentCollisionCapsule>()) {
        const matrix world = item->GetWorldMatrix();
        const float3 axis  = normalize(float3(world._21, world._22, world._23));
        return capsule->GetRadius() + fabsf((float)dot(axis, out)) * (std::max)(capsule->GetHeight() * 0.5f - capsule->GetRadius(), 0.0f);
    }
    if(auto sphere = item->GetComponent<ComponentCollisionSphere>())
        return sphere->GetRadius();
    return 0.0f;
}

//! @brief 水平の位置を、中央から limit 以内に収める
float3 Clamp(const float3& flat, float limit)
{
    const float distance = (float)length(flat);
    return distance > limit ? flat * (limit / distance) : flat;
}
}    // namespace

//! @brief 初期化
//! @return 初期化終了
bool Ring::Init()
{
    Super::Init();

    SetName("Ring");

    return true;
}

//! @brief 移動と衝突が全部終わったあとに、外へ出た物を壁の内側へ戻す
void Ring::PostPhysics()
{
    Super::PostPhysics();

    UpdateCharacters();
    UpdateThrowables();
}

//! @brief キャラクターを壁の内側に留め、外へ出てしまっていたら脱落させる
void Ring::UpdateCharacters()
{
    near_points_.clear();

    const float limit = RADIUS - BODY_RADIUS;
    for(auto& character : Scene::Object::GetArray<Character>()) {
        if(!character->IsAlive() || character->IsDying())
            continue;

        // 持たれている間の位置は、持っている側が決める
        if(auto knock = character->GetComponent<ComponentKnockback>(); knock && knock->IsHeld())
            continue;

        const float3 pos      = character->GetWorldMatrix().translate();
        const float3 flat     = Flat(pos);
        const float  distance = (float)length(flat);

        // 普段は壁で止まるので起こらないが、突き抜けたり落ちたりしたら脱落にする
        if((float)pos.y < FALL_LIMIT_Y || distance > limit + OUT_MARGIN + OUT_SPEED * GetDeltaTime()) {
            character->ApplyDamage(character->GetHP());
            continue;
        }

        // 外へ向かうぶんだけを取り消すので、壁に沿う動きはそのまま残る
        if(distance > limit) {
            const float3 inside = Clamp(flat, limit);
            character->SetTranslate(float3(inside.x, pos.y, inside.z));
        }

        if(distance > RADIUS - NEAR_RANGE)
            near_points_.push_back(flat * (RADIUS / distance));
    }
}

//! @brief 投げ物を壁で跳ね返す
void Ring::UpdateThrowables()
{
    for(auto& item : Scene::Object::GetArray<Throwable>()) {
        // 持たれている物と、効果を発動し終えて見えなくなったアイテムは対象外
        auto throwable = item->GetComponent<ComponentThrowable>();
        if(!throwable || throwable->IsHeld() || !throwable->GetStatus(Component::StatusBit::Enable))
            continue;

        const float3 center   = Flat(GetCenter(item.get()));
        const float  distance = (float)length(center);
        if(distance <= 0.0f)
            continue;

        const float3 out  = center / distance;
        const float  over = distance + GetExtent(item.get(), out) - RADIUS;
        if(over <= 0.0f)
            continue;

        item->SetTranslate(item->GetWorldMatrix().translate() - out * over);

        const float3 velocity = throwable->GetVelocity();
        const float  speed    = (float)dot(velocity, out);
        if(speed <= 0.0f)
            continue;
        throwable->SetVelocity(velocity - out * (speed * (1.0f + BOUNCE_RATE)));
        if(auto shot = item->GetComponent<ComponentPsychoShot>())
            shot->Reflect(-out);
    }
}

//! @brief 投げ物をまっすぐ投げたとき、壁で跳ね返って着く場所を求める
float3 Ring::PredictBounce(Object* item, const float3& from, const float3& to)
{
    const float3 move = Flat(to) - Flat(from);
    if((float)length(move) <= 0.0f)
        return to;

    const float  limit = RADIUS - GetExtent(item, normalize(move));
    const float3 start = Clamp(Flat(from), limit);
    if((float)length(start + move) <= limit)
        return to;

    // 壁に着くまでの割合を、円と直線の交点から求める
    const float  a    = (float)dot(move, move);
    const float  b    = (float)dot(start, move);
    const float  c    = (float)dot(start, start) - limit * limit;
    const float  rate = std::clamp((-b + sqrtf((std::max)(b * b - a * c, 0.0f))) / a, 0.0f, 1.0f);
    const float3 hit  = start + move * rate;
    const float3 out  = normalize(hit);

    float3 rest = move * (1.0f - rate);
    rest       -= out * ((float)dot(rest, out) * (1.0f + BOUNCE_RATE));
    const float3 end = Clamp(hit + rest, limit);
    return float3(end.x, from.y, end.z);
}

//! @brief キャラクターをまっすぐ投げたとき、壁に沿って滑って着く場所を求める
float3 Ring::PredictSlide(const float3& from, const float3& to)
{
    const float  limit = RADIUS - BODY_RADIUS;
    const float3 step  = (Flat(to) - Flat(from)) / static_cast<float>(SLIDE_STEPS);
    float3       pos   = Flat(from);
    for(int i = 0; i < SLIDE_STEPS; ++i) pos = Clamp(pos + step, limit);
    return float3(pos.x, from.y, pos.z);
}

//! @brief 描画
void Ring::Draw()
{
    Super::Draw();

    DrawWall();
}

//! @brief 壁を描く
void Ring::DrawWall()
{
    if(!Scene::IsPause())
        time_ += GetDeltaTime();

    // エフェクト無効時は壁を描けないので、代わりに円を線で出す
    if(!NativeEffects::Enabled()) {
        auto point = [](int i, float y) {
            const float angle = i * 360.0f / LINE_COUNT * DegToRad;
            return VGet(cosf(angle) * RADIUS, y, sinf(angle) * RADIUS);
        };
        for(int i = 0; i < LINE_COUNT; ++i) {
            for(float y : {1.0f, WALL_HEIGHT}) DrawLine3D(point(i, y), point(i + 1, y), GetColor(64, 180, 255));
        }
        return;
    }

    WallLook look;
    look.radius     = RADIUS;
    look.height     = WALL_HEIGHT;
    look.time       = time_;
    look.opacity    = WALL_OPACITY;
    look.sparks     = SPARKS;
    look.sparkSize  = SPARK_SIZE;
    look.sparkSpeed = SPARK_SPEED;
    look.color      = WALL_COLOR;
    look.spotColor  = NEAR_COLOR;
    look.spotBoost  = NEAR_BOOST;
    look.spotRange  = NEAR_WIDTH;
    for(const auto& point : near_points_) {
        if(look.spotCount < WallLook::SPOT_MAX)
            look.spots[look.spotCount++] = DirectX::XMFLOAT2(point.x, point.z);
    }
    NativeEffects::DrawWall(look);
}
}    // namespace PoyPoy
