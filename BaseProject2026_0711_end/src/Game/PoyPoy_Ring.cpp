//---------------------------------------------------------------------------
//!	@file	PoyPoy_Ring.cpp
//! @brief	PoyPoy_Ring
//---------------------------------------------------------------------------

#include "PoyPoy_Params.h"
#include "PoyPoy_Ring.h"
#include "InGame.h"
#include "PoyPoy_Sound.h"
#include "PoyPoy_UIDraw.h"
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
const PoyPoy::Param BOUNCE_RATE("Ring", "BounceRate", 0.7f);    //!< 投げ物が跳ね返ったあとに残る、壁に垂直な速さの割合
const PoyPoy::Param NEAR_RADIUS("Ring", "NearRadius", 34.0f, 0.1f);    //!< キャラクターを包む見えない球の半径(この球と重なった所の壁が反応する)
const PoyPoy::Param NEAR_BOOST("Ring", "NearBoost", 2.2f);    //!< 反応している所の明るさの倍率

const PoyPoy::Param ITEM_GAP("Ring", "ItemGap", 0.5f);    //!< 投げ物どうしの間に空けるすき間
constexpr float ITEM_STACK_GAP  = 2.0f;     //!< 上下にこれより離れていれば、重なっていないとみなす余裕
const PoyPoy::Param ITEM_PUSH_SPEED("Ring", "ItemPushSpeed", 30.0f);    //!< 重なった投げ物を離す速さ(1秒あたりの距離。一瞬で飛ばないようにする)

const PoyPoy::Param SHRINK_START("Ring", "ShrinkStart", 30.0f);    //!< 残り時間がこれより短くなったら、壁が狭まり始める(秒。0で狭まらない)
const PoyPoy::Param SHRINK_TIME("Ring", "ShrinkTime", 25.0f, 1.0f);    //!< 狭まりきるまでの時間(秒)
const PoyPoy::Param SHRINK_RADIUS("Ring", "ShrinkRadius", 100.0f, 60.0f, PoyPoy::Ring::RADIUS);    //!< 狭まりきったときの半径
constexpr float SHRINK_SPEED = 40.0f;     //!< 壁が動く速さの上限(1秒あたりの距離。急に動いて、壁の外に取り残される人が出ないように)
constexpr float SHRINK_BLINK = 6.0f;      //!< 狭まっている間に、壁の色が変わる速さ(ラジアン/秒)
constexpr float NOTICE_TIME  = 2.5f;      //!< 狭まり始めたことを知らせる文字を出す時間(秒)
constexpr float NOTICE_X     = 640.0f;    //!< 知らせる文字の中央
constexpr float NOTICE_Y     = 130.0f;    //!< 知らせる文字の上端
constexpr float NOTICE_SIZE  = 56.0f;     //!< 知らせる文字の大きさ

constexpr float OUT_MARGIN   = 20.0f;     //!< 壁を突き抜けたとみなす、壁からはみ出た距離
constexpr float OUT_SPEED    = 150.0f;    //!< 処理落ちで一度に進んだぶんを脱落にしないための余裕(1秒あたりの距離)
constexpr float FALL_LIMIT_Y = -50.0f;    //!< これより下に落ちたら場外とみなす高さ

const PoyPoy::Param WALL_HEIGHT("Ring", "WallHeight", 26.0f, 1.0f);    //!< 見た目の壁の高さ
const PoyPoy::Param WALL_OPACITY("Ring", "WallOpacity", 0.5f, 0.0f, 1.0f);    //!< 壁の濃さ
constexpr int   SPARKS       = 1800;     //!< 立ち上る粒の数
constexpr float SPARK_SIZE   = 0.9f;     //!< 粒の大きさ
constexpr float SPARK_SPEED  = 9.0f;     //!< 粒が昇る速さ(1秒あたりの距離)

constexpr int SLIDE_STEPS = 32;    //!< 壁に沿って滑る道筋を求めるときの分割数
constexpr int LINE_COUNT  = 64;    //!< エフェクト無効時に線で描く円の分割数

const DirectX::XMFLOAT3 WALL_COLOR = {0.25f, 0.70f, 1.0f};    //!< 普段の色(水色)
const DirectX::XMFLOAT3 SHRINK_COLOR = {1.0f, 0.20f, 0.12f};    //!< 狭まっている間の色(赤)
const DirectX::XMFLOAT3 NEAR_COLOR = {1.0f, 0.82f, 0.12f};    //!< キャラクターが近づいた所の色(黄色)

//! @brief 高さを除いた位置(ステージ中央からの水平の位置)
float3 Flat(const float3& pos)
{
    return float3(pos.x, 0.0f, pos.z);
}

//! @brief 当たり判定の中心の位置を取得(カプセルは原点が端にある)
float3 GetCenter(Object* object)
{
    const matrix world  = object->GetWorldMatrix();
    float3       center = world.translate();
    if(auto capsule = object->GetComponent<ComponentCollisionCapsule>())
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

//! @brief 線分 a～b の上で、p に一番近い点を求める(水平の位置)
float3 ClosestPoint(const float3& a, const float3& b, const float3& p)
{
    const float3 ab  = b - a;
    const float  len = (float)dot(ab, ab);
    return len > 0.0f ? a + ab * std::clamp((float)dot(p - a, ab) / len, 0.0f, 1.0f) : a;
}

//! @brief 2つの投げ物の、水平に重なっている深さを求める
//! @param a,b  場所を取る範囲
//! @param push [out] a を離す向き(単位ベクトル)
//! @return 重なっている深さ(0以下なら重なっていない)
float GetOverlap(const Throwable::Footprint& a, const Throwable::Footprint& b, float3* push)
{
    const float3 a0 = Flat(a.start), a1 = Flat(a.end), b0 = Flat(b.start), b1 = Flat(b.end);

    // 交差していない線分どうしの最短距離は、必ずどちらかの端で決まる
    const float3 gaps[] = {a0 - ClosestPoint(b0, b1, a0), a1 - ClosestPoint(b0, b1, a1), ClosestPoint(a0, a1, b0) - b0, ClosestPoint(a0, a1, b1) - b1};
    float3       gap    = gaps[0];
    for(const auto& g : gaps) {
        if((float)length(g) < (float)length(gap))
            gap = g;
    }

    // 交差しているときは端が近くても離れる向きにならないので、中心どうしの向きへ離す
    const float3 da = a1 - a0, db = b1 - b0, ab = b0 - a0;
    const float  cross = (float)(da.x * db.z - da.z * db.x);
    bool         inside = false;
    if(fabsf(cross) > 0.001f) {
        const float s = (float)(ab.x * db.z - ab.z * db.x) / cross;
        const float t = (float)(ab.x * da.z - ab.z * da.x) / cross;
        inside        = s >= 0.0f && s <= 1.0f && t >= 0.0f && t <= 1.0f;
    }

    float distance = (float)length(gap);
    if(inside || distance <= 0.001f) {
        distance = 0.0f;
        gap      = (a0 + a1 - b0 - b1) * 0.5f;
        if((float)length(gap) <= 0.001f)
            gap = float3(1.0f, 0.0f, 0.0f);
    }
    *push = normalize(gap);
    return a.radius + b.radius - distance;
}
}    // namespace

//! @brief 初期化
//! @return 初期化終了
bool Ring::Init()
{
    Super::Init();

    SetName("Ring");
    radius_ = RADIUS;

    return true;
}

//! @brief 移動と衝突が全部終わったあとに、外へ出た物を壁の内側へ戻す
void Ring::PostPhysics()
{
    Super::PostPhysics();

    UpdateRadius();
    UpdateCharacters();
    SeparateThrowables(GetDeltaTime());
    UpdateThrowables();
}

//! @brief キャラクターを壁の内側に留め、外へ出てしまっていたら脱落させる
void Ring::UpdateCharacters()
{
    near_points_.clear();

    const float limit = radius_ - BODY_RADIUS;
    for(auto& character : Scene::Object::GetArray<Character>()) {
        // 持たれている間の位置は、持っている側が決める
        auto knock = character->GetComponent<ComponentKnockback>();
        if(knock && knock->IsHeld())
            continue;

        const float3 pos      = character->GetWorldMatrix().translate();
        const float3 flat     = Flat(pos);
        const float  distance = (float)length(flat);

        // 普段は壁で止まるので起こらないが、突き抜けたり落ちたりしたら脱落にする
        // 倒れて残っている体は脱落しないので、場外へ出たら中へ戻す
        const bool dead = character->IsDying();
        if(dead && (float)pos.y < FALL_LIMIT_Y) {
            const float3 inside = Clamp(flat, limit);
            character->SetTranslate(float3(inside.x, 0.0f, inside.z));
            continue;
        }
        if(!dead && ((float)pos.y < FALL_LIMIT_Y || distance > limit + OUT_MARGIN + OUT_SPEED * GetDeltaTime())) {
            character->ApplyDamage(character->GetHP());
            continue;
        }

        // 外へ向かうぶんだけを取り消すので、壁に沿う動きはそのまま残る。倒れている体は、頭や足が壁から出ないようにする
        const float reach = knock && distance > 0.0f ? knock->GetLieReach(flat / distance) : 0.0f;
        if(distance > limit - reach) {
            const float3 inside = Clamp(flat, limit - reach);
            character->SetTranslate(float3(inside.x, pos.y, inside.z));
        }

        // 壁ぎわに残った体のせいで、壁がずっと光り続けないようにする
        if(dead && knock && knock->IsDown())
            continue;

        const float3 center = GetCenter(character.get());
        if((float)length(Flat(center)) > radius_ - NEAR_RADIUS)
            near_points_.push_back(center);
    }
}

//! @brief 地面にある投げ物どうしが重ならないよう、横へ離す
void Ring::SeparateThrowables(float dt)
{
    // 持たれている物、投げられて飛んでいる物、効果を発動し終えて見えなくなったアイテムは対象外
    std::vector<ThrowablePtr> items;
    for(auto& item : Scene::Object::GetArray<Throwable>()) {
        auto throwable = item->GetComponent<ComponentThrowable>();
        if(throwable && !throwable->IsHeld() && !throwable->IsArmed() && throwable->GetStatus(Component::StatusBit::Enable))
            items.push_back(item);
    }

    const float step = ITEM_PUSH_SPEED * dt;
    for(size_t i = 0; i < items.size(); ++i) {
        for(size_t k = i + 1; k < items.size(); ++k) {
            const auto a = items[i]->GetFootprint();
            const auto b = items[k]->GetFootprint();
            if(fabsf((float)(a.start.y + a.end.y - b.start.y - b.end.y)) * 0.5f > a.radius + b.radius + ITEM_STACK_GAP)
                continue;

            float3      push;
            const float depth = GetOverlap(a, b, &push) + ITEM_GAP;
            if(depth <= 0.0f)
                continue;

            const float3 move = push * (std::min)(depth * 0.5f, step);
            items[i]->SetTranslate(items[i]->GetWorldMatrix().translate() + move);
            items[k]->SetTranslate(items[k]->GetWorldMatrix().translate() - move);
        }
    }
}

//! @brief 投げ物を壁で跳ね返す(投げられた爆弾は爆発させる)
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
        const float  over = distance + GetExtent(item.get(), out) - radius_;
        if(over <= 0.0f)
            continue;

        item->SetTranslate(item->GetWorldMatrix().translate() - out * over);

        const float3 velocity = throwable->GetVelocity();
        const float  speed    = (float)dot(velocity, out);
        if(speed <= 0.0f)
            continue;

        // 投げられた爆弾は、跳ね返らずにその場で爆発する(高く昇るメテオは、壁では当たったことにしない)
        auto shot = item->GetComponent<ComponentPsychoShot>();
        if(item->ExplodesOnHit() && throwable->IsArmed() && !(shot && shot->IsMeteor())) {
            throwable->HitWall();
            continue;
        }

        float3 bounced = velocity - out * (speed * (1.0f + BOUNCE_RATE));
        throwable->SetVelocity(bounced);

        // 飛んでいる必殺技は、速さを落とさずに跳ね返る
        if(shot && shot->IsActive()) {
            shot->Reflect(-out);
            bounced = velocity - out * (speed * 2.0f);
        }
        throwable->TurnWithBounce(velocity, bounced);
    }
}

//! @brief 投げ物をまっすぐ投げたとき、壁で跳ね返って着く場所を求める(爆弾は壁で爆発する場所)
float3 Ring::PredictBounce(Object* item, const float3& from, const float3& to, bool keep_speed)
{
    const float3 move = Flat(to) - Flat(from);
    if((float)length(move) <= 0.0f)
        return to;

    const float  limit = radius_ - GetExtent(item, normalize(move));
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

    // 爆弾は壁で爆発するので、そこで止める
    if(auto throwable = dynamic_cast<const Throwable*>(item); throwable && throwable->ExplodesOnHit())
        return float3(hit.x, from.y, hit.z);

    float3 rest = move * (1.0f - rate);
    rest       -= out * ((float)dot(rest, out) * (1.0f + (keep_speed ? 1.0f : BOUNCE_RATE.Get())));
    const float3 end = Clamp(hit + rest, limit);
    return float3(end.x, from.y, end.z);
}

//! @brief キャラクターをまっすぐ投げたとき、壁に沿って滑って着く場所を求める
float3 Ring::PredictSlide(const float3& from, const float3& to)
{
    const float  limit = radius_ - BODY_RADIUS;
    const float3 step  = (Flat(to) - Flat(from)) / static_cast<float>(SLIDE_STEPS);
    float3       pos   = Flat(from);
    for(int i = 0; i < SLIDE_STEPS; ++i) pos = Clamp(pos + step, limit);
    return float3(pos.x, from.y, pos.z);
}

//! @brief 試合の残り時間に合わせて壁を狭める
void Ring::UpdateRadius()
{
    auto* ingame = Scene::GetCurrentScene<InGame>();
    if(!ingame || Scene::IsPause())
        return;

    const float passed = SHRINK_START - ingame->GetGameManager().GetRemainingTime();
    if(passed <= 0.0f)
        return;
    if(shrink_time_ <= 0.0f)
        Sound::Play(Sound::SE::Warning);
    shrink_time_ += GetDeltaTime();

    const float target = RADIUS + (SHRINK_RADIUS - RADIUS) * (std::min)(passed / SHRINK_TIME, 1.0f);
    radius_            = (std::max)(target, radius_ - SHRINK_SPEED * GetDeltaTime());
}

//! @brief 狭まり始めたことを知らせる文字を描く
void Ring::LateDraw()
{
    Super::LateDraw();

    if(shrink_time_ <= 0.0f || shrink_time_ > NOTICE_TIME)
        return;
    const std::string text = "WALL CLOSING!";
    UIDraw::TextCenterShadow(NOTICE_X, NOTICE_Y, NOTICE_SIZE, GetColor(255, 80, 60), text);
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
            return VGet(cosf(angle) * radius_, y, sinf(angle) * radius_);
        };
        for(int i = 0; i < LINE_COUNT; ++i) {
            for(float y : {1.0f, WALL_HEIGHT.Get()}) DrawLine3D(point(i, y), point(i + 1, y), GetColor(64, 180, 255));
        }
        return;
    }

    WallLook look;
    look.radius     = radius_;
    look.height     = WALL_HEIGHT;
    look.time       = time_;
    look.opacity    = WALL_OPACITY;
    look.sparks     = SPARKS;
    look.sparkSize  = SPARK_SIZE;
    look.sparkSpeed = SPARK_SPEED;
    look.color      = WALL_COLOR;
    if(shrink_time_ > 0.0f && radius_ > SHRINK_RADIUS) {
        // 狭まっている間は赤く点滅させて、動いていることを知らせる
        const float rate = 0.5f - 0.5f * cosf(shrink_time_ * SHRINK_BLINK);
        look.color       = DirectX::XMFLOAT3(std::lerp(WALL_COLOR.x, SHRINK_COLOR.x, rate), std::lerp(WALL_COLOR.y, SHRINK_COLOR.y, rate), std::lerp(WALL_COLOR.z, SHRINK_COLOR.z, rate));
    }
    look.spotColor  = NEAR_COLOR;
    look.spotBoost  = NEAR_BOOST;
    look.spotRadius = NEAR_RADIUS;
    for(const auto& point : near_points_) {
        if(look.spotCount < WallLook::SPOT_MAX)
            look.spots[look.spotCount++] = DirectX::XMFLOAT3(point.x, point.y, point.z);
    }
    NativeEffects::DrawWall(look);
}
}    // namespace PoyPoy
