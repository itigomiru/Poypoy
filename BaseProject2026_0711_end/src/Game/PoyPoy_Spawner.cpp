//---------------------------------------------------------------------------
//!	@file	PoyPoy_Spawner.cpp
//! @brief	PoyPoy_Spawner
//---------------------------------------------------------------------------

#include "PoyPoy_Spawner.h"
#include "PoyPoy_Crystal.h"
#include "PoyPoy_SmallCrystal.h"
#include "PoyPoy_Rock.h"
#include "PoyPoy_Crate.h"
#include <System/VectorMath.h>

namespace PoyPoy {
//! @brief 初期化
//! @return 初期化終了
bool Spawner::Init()
{
    Super::Init();

    SetName("Spawner");

    // スポーン源だと分かるようにPrimitiveの輪(トロサウ)。カメラは常に下から見るので真円に見える。
    AddComponent<ComponentModel>("data/Game/Models/Primitive/Ring.x")->SetScaleAxisXYZ(1.0f);

    // 生成する種類(Crystal と SmallCrystal と Rock と Crate をランダムに選ぶ。
    // バフ・デバフアイテムは箱からのみ出現するためここでは生成しない)
    spawn_types_.push_back([]() -> ObjectPtr { return Scene::Object::Create<Crystal>(); });
    spawn_types_.push_back([]() -> ObjectPtr { return Scene::Object::Create<SmallCrystal>(); });
    spawn_types_.push_back([]() -> ObjectPtr { return Scene::Object::Create<Rock>(); });
    spawn_types_.push_back([]() -> ObjectPtr { return Scene::Object::Create<Crate>(); });

    target_ = RandomTarget();

    // ゲーム開始時に pool_size_ 個をランダムな種類・位置で用意する(高い位置から降らせて場に散布する)
    static std::mt19937 rng{std::random_device{}()};
    std::uniform_real_distribution<float> dist(-initial_radius_, initial_radius_);
    for(size_t i = 0; i < pool_size_; ++i)
        SpawnOne(float3(dist(rng), 45.0f, dist(rng)));

    return true;
}

//! @brief 更新(移動と割ったぶんスポーン)
void Spawner::Update()
{
    Super::Update();

    float dt = GetDeltaTime();

    // 移動先へ移動し続ける(到着したら新しいランダム地点を作る)
    float3 pos = GetWorldMatrix().translate();
    float3 dir = target_ - pos;

    if((float)length(dir) <= 1.0f) {
        target_ = RandomTarget();
    }
    else {
        float step = move_speed_ * dt;
        pos        = pos + normalize(dir) * (step < (float)length(dir) ? step : (float)length(dir));
        SetTranslate(pos);
    }

    // 壊れて消えた物をプールから除き、pool_size_ を割っているぶん自分の周囲に次を生成する
    std::erase_if(pool_, [](const std::weak_ptr<Object>& item) { return item.expired(); });
    if(pool_.size() < pool_size_) {
        static std::mt19937 rng{std::random_device{}()};
        std::uniform_real_distribution<float> dist(-spawn_offset_, spawn_offset_);
        SpawnOne(GetWorldMatrix().translate() + float3(dist(rng), 0.0f, dist(rng)));
    }
}

//! @brief 移動先のランダム地点を作る
float3 Spawner::RandomTarget()
{
    static std::mt19937 rng{std::random_device{}()};
    std::uniform_real_distribution<float> dist(-wander_radius_, wander_radius_);

    return float3(dist(rng), wander_height_, dist(rng));
}

//! @brief spawn_types_ からランダムに1つ選んで pos に生成し、プールに覚える
void Spawner::SpawnOne(const float3& pos)
{
    static std::mt19937 rng{std::random_device{}()};

    if(spawn_types_.empty())
        return;

    std::uniform_int_distribution<int> type_dist(0, static_cast<int>(spawn_types_.size()) - 1);

    auto obj = spawn_types_[type_dist(rng)]();
    obj->SetTranslate(pos);

    pool_.push_back(obj);
}

}    // namespace PoyPoy
