//---------------------------------------------------------------------------
//!	@file	PoyPoy_Crate.cpp
//! @brief	PoyPoy_Crate
//---------------------------------------------------------------------------

#include "PoyPoy_Crate.h"
#include "Component/ComponentThrowable.h"
#include "PoyPoy_FlipInputItem.h"
#include "PoyPoy_PowerUpItem.h"
#include "PoyPoy_SpeedUpItem.h"
#include "PoyPoy_HealItem.h"
#include "PoyPoy_PsychoItem.h"
#include "PoyPoy_GoldHeartItem.h"
#include "PoyPoy_Bomb.h"
#include "PoyPoy_Params.h"
#include <System/Component/ComponentCollisionSphere.h>
#include <System/Component/ComponentEffect.h>
#include <System/Component/ComponentModel.h>
#include <System/Scene.h>
#include <algorithm>
#include <functional>
#include <random>
#include <vector>

namespace {
//! 木箱の中身1種類ぶんの設定
struct CrateDrop
{
    const char*                name;      //!< 名前(Params.ini の [CrateDrop] の項目名)
    std::function<ObjectPtr()> create;    //!< 生成関数
    float                      weight;    //!< 出やすさ(ほかの中身との比率)
};

//! 木箱の中身一覧(増やすときはここに足す)
const std::vector<CrateDrop>& CrateDrops()
{
    static const std::vector<CrateDrop> drops = {
        {"HealItem", []() -> ObjectPtr { return Scene::Object::Create<PoyPoy::HealItem>(); }, 3.0f},
        {"SpeedUpItem", []() -> ObjectPtr { return Scene::Object::Create<PoyPoy::SpeedUpItem>(); }, 2.0f},
        {"PowerUpItem", []() -> ObjectPtr { return Scene::Object::Create<PoyPoy::PowerUpItem>(); }, 2.0f},
        {"PsychoItem", []() -> ObjectPtr { return Scene::Object::Create<PoyPoy::PsychoItem>(); }, 2.0f},
        {"FlipInputItem", []() -> ObjectPtr { return Scene::Object::Create<PoyPoy::FlipInputItem>(); }, 2.0f},
        {"TimeBomb", []() -> ObjectPtr { return Scene::Object::Create<PoyPoy::TimeBomb>(); }, 2.0f},
        {"GoldHeartItem", []() -> ObjectPtr { return Scene::Object::Create<PoyPoy::GoldHeartItem>(); }, 1.0f},
    };
    return drops;
}
}    // namespace

namespace PoyPoy {
//! @brief 初期化
//! @return 初期化終了
bool Crate::Init()
{
    // 壊れやすいそこそこの重さの箱。当たったら壊れるのでバウンドしない
    // 見た目は専用の木箱モデル(FBX実寸0.8m=mv1はメートル単位のため×10でコリジョン半径4と同等の8単位に)
    SetModelPath("data/Game/Models/Items/WoodenCrate.mv1");
    SetModelScale(10.0f);
    SetThrowSpeed(35.0f);
    SetWeight(20.0f);
    SetBounce(0.0f);
    SetFriction(20.0f);
    SetGravityAccel(98.0f);
    SetSpin(0.0f);        // 転がさない
    SetDamage(0.0f);      // 箱なので直撃しても攻撃力なし(壊れた時だけ中身が落ちる)
    SetLiftTime(3.0f);
    footprint_rate_ = 1.4143f;    // 判定は球だが見た目は立方体なので、角まで含める(√2倍)
    SetMeteorRadius(14.0f);
    LoadParams("Crate");    // Params.ini の値で上書きする

    Super::Init();

    SetName("Crate");

    if(!GetModelPath().empty()) {
        auto mdl = AddComponent<ComponentModel>(GetModelPath());
        mdl->SetScaleAxisXYZ(GetModelScale());
        // モデルは底面が原点なので、箱の中心がコリジョンの中心に来るよう半分下げる
        mdl->SetTranslate({0.0f, -radius_, 0.0f});
        // 木箱モデルはテクスチャ同梱でないので木目テクスチャを差し込みで付ける
        ComponentModel::Material mat;
        mat.SetDiffuse("data/Game/Models/Items/WoodenCrate_basecolor.png");
        mdl->SetMaterial(0, mat);
    }

    // スフィアコリジョン(岩石と同じタイプ)
    AddComponent<ComponentCollisionSphere>()
        ->SetRadius(radius_)
        ->SetMass(GetWeight())
        ->SetCollisionGroup(ComponentCollision::CollisionGroup::THROWABLE)
        ->SetHitCollisionGroup((u32)ComponentCollision::CollisionGroup::GROUND | (u32)ComponentCollision::CollisionGroup::WALL |
                               (u32)ComponentCollision::CollisionGroup::PLAYER |
                               (u32)ComponentCollision::CollisionGroup::ENEMY |
                               (u32)ComponentCollision::CollisionGroup::THROWABLE |
                               // ETC(爆風)にも当たりを設定し、ほかの投げ物と同じ扱いにしておく
                               (u32)ComponentCollision::CollisionGroup::ETC);

    AddComponent<ComponentThrowable>();

    // 投げた(攻撃判定ONの)ものが実ヒットしたら壊れて中身を出す(設置状態は壊れない。爆弾と同じ仕組み)
    if(auto throwable = GetComponent<ComponentThrowable>()) {
        std::weak_ptr<Crate> weak = std::dynamic_pointer_cast<Crate>(SharedThis());
        throwable->SetContactFunc([weak]() {
            if(auto self = weak.lock(); self && !self->broken_) {
                auto th = self->GetComponent<ComponentThrowable>();
                // 投げて攻撃判定がONのものだけが着弾で壊れる(設置状態は壊れない)
                if(th && th->IsArmed())
                    self->Break();
            }
        });
    }

    return true;
}

//! @brief 破壊処理(中身アイテムを出現させエフェクトを再生して消える)
void Crate::Break()
{
    // 当たり多重で複数回呼ばれても一回だけ壊れる
    if(broken_)
        return;
    broken_  = true;
    FinishPsychoShot();
    float3 pos = GetWorldMatrix().translate();

    // 中身アイテム出現(箱の真上に出して重力で落ちつかせるので拾える)
    // バフ・デバフアイテムは箱からのみ出現するのでここでランダムに1種類出す
    static std::mt19937 rng{std::random_device{}()};
    std::vector<float> weights;
    for(const auto& drop : CrateDrops()) weights.push_back(Params::Get("CrateDrop", drop.name, drop.weight, 0.0f));
    const bool empty = std::all_of(weights.begin(), weights.end(), [](float weight) { return weight <= 0.0f; });
    std::discrete_distribution<size_t> item_dist(weights.begin(), weights.end());
    for(int i = 0; i < item_count_ && !empty; i++)
        CrateDrops()[item_dist(rng)].create()->SetTranslate(pos + float3(0.0f, 10.0f, 0.0f));

    // 破壊エフェクト(再生終了で自動消滅)
    ComponentEffect::Object::Create("data/Game/Models/Effect/hanabi.efkefc", pos, float3(0, 0, 0), float3(1.0f, 1.0f, 1.0f));

    // 壊れた木箱は消える
    Scene::Object::Release(SharedThis());
}

}    // namespace PoyPoy
