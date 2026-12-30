//---------------------------------------------------------------------------
//!	@file	PoyPoy_Spawner.cpp
//! @brief	PoyPoy_Spawner
//---------------------------------------------------------------------------

#include "PoyPoy_Spawner.h"
#include "PoyPoy_Params.h"
#include "PoyPoy_Sound.h"
#include "PoyPoy_Crystal.h"
#include "PoyPoy_SmallCrystal.h"
#include "PoyPoy_Rock.h"
#include "PoyPoy_BigRock.h"
#include "PoyPoy_Crate.h"
#include "PoyPoy_Bomb.h"
#include "Component/ComponentThrowable.h"
#include <System/Component/ComponentCollisionCapsule.h>
#include <System/Component/ComponentCollisionSphere.h>
#include <System/Graphics/NativeEffects.h>
#include <System/VectorMath.h>
#include <algorithm>
#include <cfloat>
#include <cmath>

using PoyPoy::Param;

namespace {
constexpr float FALL_LIMIT_Y = -50.0f;    //!< これより下に落ちた物は場外とみなす高さ

const Param EMERGE_TIME("Spawner", "EmergeTime", 1.4f, 0.1f);    //!< 投げ物が魔法陣から抜け出す時間(秒)
constexpr float EMERGE_MARGIN   = 1.5f;     //!< 抜け出す動きに足す余裕(当たり判定より見た目が大きいぶん)
constexpr float EMERGE_STEP_MAX = 0.05f;    //!< 1フレームで進める時間の上限(読み込み直後に一瞬で終わらないように)
constexpr float BLINK_TIME      = 0.07f;    //!< 抜け出している間の点滅の間隔(秒)
const Param POOL_SIZE("Spawner", "PoolSize", 15.0f, 0.0f, 100.0f);    //!< 常に場に保つ投げ物の数
const Param MOVE_SPEED("Spawner", "MoveSpeed", 16.0f);                //!< 移動の速さ(1秒あたりの距離)
const Param RUSH_RATE("Spawner", "RushRate", 0.5f, 0.0f, 1.0f);       //!< 急いで補充し始める、場の投げ物の割合(最大数に対して)
const Param SPAWN_COOLDOWN("Spawner", "Cooldown", 5.0f);    //!< 自分の魔法陣から出し終わって、次を出せるようになるまでの時間(秒)
const Param RUSH_COOLDOWN("Spawner", "RushCooldown", 0.5f);    //!< 場の投げ物が半分以下のときの、次を出せるようになるまでの時間(秒)
const Param RUSH_SPEED_RATE("Spawner", "RushSpeedRate", 10.0f);    //!< 場の投げ物が半分以下のときの、移動の速さの倍率
const Param START_DELAY("Spawner", "StartDelay", 1.0f);    //!< ゲーム開始時に出す投げ物の、出始めのばらつき(秒)

const Param START_CLEAR("Spawner", "StartClear", 45.0f, 0.0f, 100.0f);    //!< ゲーム開始時に物を出さない、ステージ中央の半径(プレイヤーは中央から32～36の所に並ぶ)

constexpr float CIRCLE_RADIUS     = 11.0f;    //!< 魔法陣の半径(大きい投げ物を出すときは広がる)
constexpr float CIRCLE_SPREAD     = 4.0f;     //!< 投げ物の端から魔法陣の縁までの余裕
constexpr int   PLACE_TRIES       = 64;       //!< 重ならない場所を探す回数
constexpr float CIRCLE_IDLE_ALPHA = 0.30f;    //!< 待機中の魔法陣の濃さ
constexpr float CIRCLE_BUSY_ALPHA = 0.60f;    //!< 投げ物が抜け出している間の魔法陣の濃さ(必殺技より目立たせない)
constexpr float CIRCLE_IDLE_SPIN  = 0.8f;     //!< 待機中の魔法陣の回る速さ(ラジアン/秒)
constexpr float CIRCLE_BUSY_SPIN  = 5.0f;     //!< 投げ物が抜け出している間の魔法陣の回る速さ(ラジアン/秒)
constexpr float CIRCLE_CHANGE     = 0.3f;     //!< 魔法陣が現れる・消える・切り替わる時間(秒)
constexpr float CIRCLE_ANGLE_LOOP = 20.0f * 3.14159265f;    //!< 角度を0へ戻す値(逆回転する星は0.7倍で回るので、模様が飛ばない10回転ごと)

const DirectX::XMFLOAT3 CIRCLE_COLOR = {0.52f, 0.40f, 0.78f};    //!< 魔法陣の色(プレイヤーの赤・青と区別できる紫)

//! @brief 投げ物の当たり判定の大きさ
struct ItemShape
{
    float  radius = 0.0f;                  //!< 中心から上下の端までの距離(横向きのとき)
    float  half   = 0.0f;                  //!< 中心から左右の端までの距離
    float3 center = {0.0f, 0.0f, 0.0f};    //!< 原点から見た中心の位置
};

//! @brief 投げ物の当たり判定の大きさを取得(カプセルは原点が端にある)
ItemShape GetItemShape(Object* item)
{
    ItemShape shape;
    if(auto capsule = item->GetComponent<ComponentCollisionCapsule>()) {
        const matrix world = item->GetWorldMatrix();
        shape.radius       = capsule->GetRadius();
        shape.half         = capsule->GetHeight() * 0.5f;
        shape.center       = normalize(float3(world._21, world._22, world._23)) * shape.half;
    }
    else if(auto sphere = item->GetComponent<ComponentCollisionSphere>()) {
        shape.radius = sphere->GetRadius();
        shape.half   = shape.radius;
    }
    return shape;
}

//! @brief 投げ物が通れる魔法陣の半径を取得
float GetCircleRadius(Object* item)
{
    return (std::max)(CIRCLE_RADIUS, GetItemShape(item).half + CIRCLE_SPREAD);
}

//! @brief 魔法陣を描く
void DrawCircle(const float3& pos, float radius, float opacity, float angle)
{
    CircleLook circle;
    circle.center  = DirectX::XMFLOAT3(pos.x, pos.y, pos.z);
    circle.radius  = radius;
    circle.color   = CIRCLE_COLOR;
    circle.opacity = opacity;
    circle.angle   = angle;
    NativeEffects::DrawCircle(circle);
}
}    // namespace

namespace PoyPoy {
//! @brief 初期化
//! @return 初期化終了
bool Spawner::Init()
{
    Super::Init();

    SetName("Spawner");

    // 見た目はUpdateCircleで描く魔法陣。エフェクト無効時は描けないので、代わりにPrimitiveの輪を出す
    if(!NativeEffects::Enabled())
        AddComponent<ComponentModel>("data/Game/Models/Primitive/Ring.x")->SetScaleAxisXYZ(1.0f);

    // 生成する種類(ここに登録した物からランダムに選ぶ。
    // バフ・デバフアイテムは箱からのみ出現するためここでは生成しない)
    spawn_types_.push_back({"Crystal", []() -> ObjectPtr { return Scene::Object::Create<Crystal>(); }});
    spawn_types_.push_back({"SmallCrystal", []() -> ObjectPtr { return Scene::Object::Create<SmallCrystal>(); }});
    spawn_types_.push_back({"Rock", []() -> ObjectPtr { return Scene::Object::Create<Rock>(); }});
    spawn_types_.push_back({"BigRock", []() -> ObjectPtr { return Scene::Object::Create<BigRock>(); }});
    spawn_types_.push_back({"Crate", []() -> ObjectPtr { return Scene::Object::Create<Crate>(); }});
    spawn_types_.push_back({"Bomb", []() -> ObjectPtr { return Scene::Object::Create<Bomb>(); }});
    spawn_types_.push_back({"SmallBomb", []() -> ObjectPtr { return Scene::Object::Create<SmallBomb>(); }});

    target_ = RandomTarget();

    // ゲーム開始時に 最大数 個をランダムな種類・位置で用意する(それぞれ専用の魔法陣から出して、場に散布する)
    static std::mt19937 rng{std::random_device{}()};
    std::uniform_real_distribution<float> delay(CIRCLE_CHANGE, CIRCLE_CHANGE + START_DELAY);
    for(size_t i = 0; i < static_cast<size_t>(POOL_SIZE); ++i)
        SpawnOne(false, delay(rng));

    return true;
}

//! @brief 更新(移動と割ったぶんスポーン)
void Spawner::Update()
{
    Super::Update();

    float dt = GetDeltaTime();

    // 場外へ落ちた物は拾えず、場の数だけを埋めてしまうので消す
    for(auto& item : pool_) {
        if(auto obj = item.lock(); obj && (float)obj->GetWorldMatrix().translate().y < FALL_LIMIT_Y)
            Scene::Object::Release(obj);
    }

    // 壊れて消えた物をプールから除き、残りが半分以下の間は急いで補充する
    std::erase_if(pool_, [](const std::weak_ptr<Object>& item) { return item.expired(); });
    // 壁が狭まったら、足の踏み場がなくならないよう数も減らす(出ている物は消さず、補充を止める)
    const auto  pool_size = static_cast<size_t>(POOL_SIZE * Ring::GetRadiusRate());
    const bool  rush     = pool_.size() <= pool_size * RUSH_RATE;
    const float cooldown = rush ? RUSH_COOLDOWN : SPAWN_COOLDOWN;

    // 移動先へ移動し続ける(到着したら新しいランダム地点を作る)。投げ物を出している間は止まる
    const bool busy = std::any_of(emerging_.begin(), emerging_.end(), [](const Emerging& e) { return e.follow; });
    float3     pos  = GetWorldMatrix().translate();
    if((float)length(target_ - float3(0.0f, wander_height_, 0.0f)) > wander_radius_ * Ring::GetRadiusRate())
        target_ = RandomTarget();    // 壁が狭まって、移動先が外になった
    float3     dir  = target_ - pos;

    if(busy) {
        cooldown_ = cooldown;    // 出し終わった時点から数える
    }
    else if((float)length(dir) <= 1.0f) {
        target_ = RandomTarget();
    }
    else {
        float step = MOVE_SPEED * (rush ? RUSH_SPEED_RATE : 1.0f) * dt;
        pos        = pos + normalize(dir) * (step < (float)length(dir) ? step : (float)length(dir));
        SetTranslate(pos);
    }

    // 最大数 を割っているぶん自分の魔法陣から、間を空けて次を1つずつ出す
    if(!busy)
        cooldown_ = (std::max)((std::min)(cooldown_, cooldown) - dt, 0.0f);    // 途中で半分以下になったら、待ち時間もその場で縮める
    if(pool_.size() < pool_size && !busy && cooldown_ <= 0.0f)
        SpawnOne(true, CIRCLE_CHANGE);

    const float step = (std::min)(dt, EMERGE_STEP_MAX);
    UpdateEmerging(step);
    UpdateCircle(step);
}

//! @brief 終了(粉を消す)
void Spawner::Exit()
{
    NativeEffects::Stop(dust_);
    dust_ = -1;

    Super::Exit();
}

//! @brief 抜け出している途中の投げ物を進める
void Spawner::UpdateEmerging(float dt)
{
    for(auto& e : emerging_) {
        e.time += dt;
        if(e.follow)
            e.pos = GetWorldMatrix().translate();

        auto item = e.item.lock();
        if(item && !e.done) {
            // 魔法陣の真上に隠れた状態から、下へゆっくり抜け出す
            const ItemShape shape = GetItemShape(item.get());
            const float     rate  = std::clamp(e.time / EMERGE_TIME, 0.0f, 1.0f);
            const float     slide = rate * rate * (3.0f - 2.0f * rate);
            const float     reach = shape.radius + EMERGE_MARGIN;
            item->SetTranslate(e.pos - shape.center + float3(0.0f, reach * (1.0f - 2.0f * slide), 0.0f));
            item->SetEmerging(e.pos.y, e.time >= 0.0f && fmodf(e.time, BLINK_TIME * 2.0f) < BLINK_TIME);

            if(rate >= 1.0f) {
                e.done = true;
                item->FinishEmerging();
                if(auto throwable = item->GetComponent<ComponentThrowable>())
                    throwable->Drop();
            }
        }

        // 専用の魔法陣は、出始める少し前に広がり、抜けきったら縮んで消える
        if(!e.follow && e.time > -CIRCLE_CHANGE) {
            const float open  = std::clamp((e.time + CIRCLE_CHANGE) / CIRCLE_CHANGE, 0.0f, 1.0f);
            const float close = std::clamp((EMERGE_TIME + CIRCLE_CHANGE - e.time) / CIRCLE_CHANGE, 0.0f, 1.0f);
            const float show  = open * close;
            DrawCircle(e.pos, (item ? GetCircleRadius(item.get()) : CIRCLE_RADIUS) * show, show * CIRCLE_BUSY_ALPHA, e.time * CIRCLE_BUSY_SPIN);
        }
    }

    std::erase_if(emerging_, [](const Emerging& e) { return e.item.expired() || e.time >= EMERGE_TIME + CIRCLE_CHANGE; });
}

//! @brief 自分の魔法陣を描き、抜け出している間は粉を降らせる
void Spawner::UpdateCircle(float dt)
{
    float radius = CIRCLE_RADIUS;
    bool  busy   = false;
    for(const auto& e : emerging_) {
        auto item = e.item.lock();
        if(!e.follow || e.done || !item)
            continue;
        radius = GetCircleRadius(item.get());
        busy   = true;
    }

    const float rate = (std::min)(dt / CIRCLE_CHANGE, 1.0f);
    circle_radius_  += (radius - circle_radius_) * rate;
    circle_power_    = std::clamp(circle_power_ + (busy ? rate : -rate), 0.0f, 1.0f);
    circle_angle_    = fmodf(circle_angle_ + (CIRCLE_IDLE_SPIN + (CIRCLE_BUSY_SPIN - CIRCLE_IDLE_SPIN) * circle_power_) * dt, CIRCLE_ANGLE_LOOP);

    const float3 pos = GetWorldMatrix().translate();
    DrawCircle(pos, circle_radius_, CIRCLE_IDLE_ALPHA + (CIRCLE_BUSY_ALPHA - CIRCLE_IDLE_ALPHA) * circle_power_, circle_angle_);

    if(!busy) {
        NativeEffects::Stop(dust_);
        dust_ = -1;
        return;
    }

    // シーンが切り替わると再生中のエフェクトは全部消えるので、消えていたら出し直す
    const DirectX::XMFLOAT3 center(pos.x, pos.y, pos.z);
    if(!NativeEffects::IsPlaying(dust_)) {
        static const int preset = NativeEffects::LoadPreset("magicdust");
        dust_                   = NativeEffects::Play(preset, center, radius);
        NativeEffects::SetAxis(dust_, DirectX::XMFLOAT3(0.0f, -1.0f, 0.0f));    // 下へ降らせる
    }
    NativeEffects::SetPosition(dust_, center);
}

//! @brief ステージ中央から inner 以上 radius 以内の、飛行の高さのランダム地点を作る
float3 Spawner::RandomPoint(float radius, float inner) const
{
    static std::mt19937 rng{std::random_device{}()};
    std::uniform_real_distribution<float> unit(0.0f, 1.0f);

    const float angle    = unit(rng) * 360.0f * DegToRad;
    const float distance = sqrtf(inner * inner + unit(rng) * (radius * radius - inner * inner));    // 平方根にすると、中央に偏らず均等に散らばる
    return float3(cosf(angle) * distance, wander_height_, sinf(angle) * distance);
}

//! @brief ほかの魔法陣と重ならない、投げ物を出す地点を選ぶ
float3 Spawner::FindFreePoint(float radius) const
{
    float3 best;
    float  best_space = -FLT_MAX;

    // 魔法陣の縁が、中央の空けておく範囲にかからないようにする
    const float outer = initial_radius_ * Ring::GetRadiusRate();
    const float inner = (std::min)(START_CLEAR + radius, outer);
    for(int i = 0; i < PLACE_TRIES && best_space < 0.0f; ++i) {
        const float3 point = RandomPoint(outer, inner);

        // 一番近い魔法陣との、縁から縁までのすき間
        float space = (float)length(point - GetWorldMatrix().translate()) - radius - CIRCLE_RADIUS;
        for(const auto& e : emerging_) {
            if(auto item = e.item.lock())
                space = (std::min)(space, (float)length(point - e.pos) - radius - GetCircleRadius(item.get()));
        }
        if(space > best_space) {
            best_space = space;
            best       = point;
        }
    }
    return best;
}

//! @brief 移動先のランダム地点を作る
float3 Spawner::RandomTarget()
{
    return RandomPoint(wander_radius_ * Ring::GetRadiusRate());
}

//! @brief spawn_types_ からランダムに1つ選んで生成し、魔法陣から抜け出させる。プールにも覚える
void Spawner::SpawnOne(bool follow, float delay)
{
    static std::mt19937 rng{std::random_device{}()};

    if(spawn_types_.empty())
        return;

    // 出やすさに合わせて種類を選ぶ(全部0なら何も出さない)
    std::vector<float> weights;
    for(const auto& type : spawn_types_) weights.push_back(Params::Get("SpawnRate", type.name, 1.0f, 0.0f));
    if(std::all_of(weights.begin(), weights.end(), [](float weight) { return weight <= 0.0f; }))
        return;
    std::discrete_distribution<size_t> type_dist(weights.begin(), weights.end());

    auto obj = spawn_types_[type_dist(rng)].create();
    pool_.push_back(obj);

    auto item = std::dynamic_pointer_cast<Throwable>(obj);
    if(!item)
        return;

    // 試合の始めに並べる物では鳴らさない
    if(follow)
        Sound::Play(Sound::SE::Spawn);
    const float3 pos = follow ? GetWorldMatrix().translate() : FindFreePoint(GetCircleRadius(item.get()));
    item->SetTranslate(pos);

    // 抜けきるまでは持たれているのと同じ扱いにして、落ちたり拾われたりしないようにする
    if(auto throwable = item->GetComponent<ComponentThrowable>())
        throwable->PickUp();
    item->SetEmerging(pos.y, false);
    emerging_.push_back({item, pos, follow, -delay});
}

}    // namespace PoyPoy
