//---------------------------------------------------------------------------
//! @file   ComponentPsycho.cpp
//! @brief  必殺技(サイコ・グローブ)コンポーネント
//---------------------------------------------------------------------------
#include "ComponentPsycho.h"
#include <Game/PoyPoy_Bomb.h>
#include <Game/PoyPoy_Character.h>
#include <System/Component/ComponentEffect.h>
#include <System/VectorMath.h>
#include <cmath>

namespace {
//! 必殺技の性能
struct PsychoSpec
{
    const char* name;           //!< 表示名
    float       cost;           //!< 消費エネルギー
    float       speed;          //!< 水平方向の速さ
    float       turn_rate;      //!< 1秒あたりに曲がれる角度(度。0で直進)
    float       life;           //!< 効果時間(秒)
    float       bonus_damage;   //!< 直撃ダメージへの加算量
    float       height_rate;    //!< 飛ぶ高さを合わせる速さ(毎秒の割合。0で合わせない)
};

//! 性能表(並びは PsychoType と同じ)
constexpr PsychoSpec PSYCHO_SPECS[] = {
    {"THUNDER", 25.0f, 140.0f,   0.0f, 1.5f,  5.0f, 10.0f},
    { "BOMBER", 45.0f,  50.0f,   0.0f, 4.0f,  0.0f,  0.0f},
    { "CHASER", 40.0f,  65.0f, 200.0f, 3.0f,  5.0f,  4.0f},
    { "HOPPER", 35.0f,  45.0f, 260.0f, 4.0f,  3.0f,  0.0f},
};
static_assert(std::size(PSYCHO_SPECS) == static_cast<size_t>(PsychoType::Max));

constexpr float FLY_HEIGHT       = 12.0f;    //!< サンダー・チェイサーが飛ぶ高さ(地面から)
constexpr float HOP_SPEED        = 40.0f;    //!< ホッパーが跳ねる上方向の速さ
constexpr float BLAST_RADIUS     = 35.0f;    //!< ボンバーの爆風半径
constexpr float BLAST_DAMAGE     = 20.0f;    //!< ボンバーの爆風ダメージ
constexpr float BLAST_KNOCKBACK  = 2.0f;     //!< ボンバーのノックバック倍率
constexpr float TRAIL_INTERVAL   = 0.08f;    //!< 軌跡エフェクトの間隔(秒)
constexpr float TRAIL_SCALE      = 1.0f;     //!< 軌跡エフェクトの大きさ

constexpr const char* TRAIL_EFFECT = "data/Game/Models/Effect/hit.efkefc";       //!< 軌跡エフェクト

const PsychoSpec& SpecOf(PsychoType type)
{
    const auto index = static_cast<size_t>(type);
    return PSYCHO_SPECS[index < std::size(PSYCHO_SPECS) ? index : 0];
}
}    // namespace

//---------------------------------------------------------------------------
// ComponentPsycho
//---------------------------------------------------------------------------
void ComponentPsycho::Init()
{
    __super::Init();

    SetName<Component>("Psycho");
}

float ComponentPsycho::GetCost(PsychoType type)
{
    return SpecOf(type).cost;
}

const char* ComponentPsycho::GetTypeName(PsychoType type)
{
    return SpecOf(type).name;
}

ComponentPsychoPtr ComponentPsycho::SetType(PsychoType type)
{
    type_ = type;
    return std::dynamic_pointer_cast<ComponentPsycho>(shared_from_this());
}

ComponentPsychoPtr ComponentPsycho::SetMaxEnergy(float max_energy)
{
    max_energy_ = max_energy;
    energy_     = max_energy;
    return std::dynamic_pointer_cast<ComponentPsycho>(shared_from_this());
}

ComponentPsychoPtr ComponentPsycho::SetRecover(float recover)
{
    recover_ = recover;
    return std::dynamic_pointer_cast<ComponentPsycho>(shared_from_this());
}

void ComponentPsycho::Recover(float amount)
{
    energy_ = std::clamp(energy_ + amount, 0.0f, max_energy_);
}

bool ComponentPsycho::Consume()
{
    if(energy_ < GetCost())
        return false;
    energy_ -= GetCost();
    return true;
}

void ComponentPsycho::Launch(const ComponentThrowablePtr& throwable)
{
    if(!throwable)
        return;

    auto owner = throwable->GetOwner();
    auto shot  = owner->GetComponent<ComponentPsychoShot>();
    if(!shot)
        shot = owner->AddComponent<ComponentPsychoShot>();
    shot->Start(type_);
}

void ComponentPsycho::GUI()
{
    __super::GUI();

    // GUI内に出現させる
    ImGui::Begin(GetOwner()->GetName().data());
    {
        ImGui::Separator();
        if(ImGui::TreeNode("Psycho")) {
            ImGui::Text(u8"種類: %s  消費: %.0f", GetTypeName(type_), GetCost());
            ImGui::SliderFloat(u8"エネルギー", &energy_, 0.0f, max_energy_);
            ImGui::SliderFloat(u8"行動ごとの回復量", &recover_, 0.0f, 50.0f);
            ImGui::TreePop();
        }
    }
    ImGui::End();
}

//---------------------------------------------------------------------------
// ComponentPsychoShot
//---------------------------------------------------------------------------
void ComponentPsychoShot::Start(PsychoType type)
{
    auto throwable = GetOwner()->GetComponent<ComponentThrowable>();
    if(!throwable)
        return;

    active_     = true;
    type_       = type;
    time_       = 0.0f;
    trail_left_ = 0.0f;

    float3 dir = throwable->GetVelocity();
    dir.y      = 0.0f;
    dir_       = (float)length(dir) > 0.01f ? normalize(dir) : float3(0.0f, 0.0f, -1.0f);

    throwable->SetBonusDamage(SpecOf(type).bonus_damage);
    throwable->SetKeepArmed(type == PsychoType::Hopper);
}

void ComponentPsychoShot::Reflect(const float3& normal)
{
    const float into = (float)dot(dir_, normal);
    if(into < 0.0f)
        dir_ -= normal * (into * 2.0f);
}

void ComponentPsychoShot::Stop(const ComponentThrowablePtr& throwable)
{
    active_ = false;
    throwable->SetKeepArmed(false);
    throwable->SetBonusDamage(0.0f);
}

void ComponentPsychoShot::TurnToTarget(const ComponentThrowablePtr& throwable, float turn_rate, float dt)
{
    if(turn_rate <= 0.0f)
        return;

    const float3 pos     = GetOwner()->GetWorldMatrix().translate();
    auto         thrower = throwable->GetThrower().lock();

    // 投げ主以外で一番近い相手を追う
    float3 to_target{0.0f, 0.0f, 0.0f};
    float  best = std::numeric_limits<float>::max();
    for(auto& character : Scene::Object::GetArray<PoyPoy::Character>()) {
        if(character == thrower || !character->IsAlive())
            continue;
        float3 to  = character->GetWorldMatrix().translate() - pos;
        to.y       = 0.0f;
        float dist = (float)length(to);
        if(dist > 0.01f && dist < best) {
            best      = dist;
            to_target = to * (1.0f / dist);
        }
    }
    if(best == std::numeric_limits<float>::max())
        return;

    // 曲がれる角度の上限ぶんだけ向きを相手へ寄せる
    const float now   = atan2f(dir_.x, dir_.z);
    const float want  = atan2f(to_target.x, to_target.z);
    const float diff  = atan2f(sinf(want - now), cosf(want - now));    // -π～πに丸めた差
    const float limit = turn_rate * DegToRad * dt;
    const float angle = now + std::clamp(diff, -limit, limit);
    dir_              = {sinf(angle), 0.0f, cosf(angle)};
}

void ComponentPsychoShot::Explode(const ComponentThrowablePtr& throwable)
{
    const float3 pos = GetOwner()->GetWorldMatrix().translate();
    PoyPoy::Blast::Spawn(pos, BLAST_RADIUS, BLAST_DAMAGE, throwable->GetThrower(), BLAST_KNOCKBACK);
}

void ComponentPsychoShot::Update()
{
    __super::Update();

    if(!active_)
        return;

    auto throwable = GetOwner()->GetComponent<ComponentThrowable>();
    if(!throwable) {
        active_ = false;
        return;
    }

    // 拾い直されたら必殺技は終わり
    if(throwable->IsHeld()) {
        active_ = false;
        return;
    }

    const PsychoSpec& spec = SpecOf(type_);
    const float       dt   = GetDeltaTime();
    time_ += dt;

    // 何かに当たって攻撃判定が消えた、または効果時間が切れたら終わり
    const bool landed = !throwable->IsArmed();
    if(landed || time_ >= spec.life) {
        if(landed && type_ == PsychoType::Bomber)
            Explode(throwable);
        Stop(throwable);
        return;
    }

    const float3 velocity = throwable->GetVelocity();
    switch(type_) {
    case PsychoType::Bomber:
        // 放物線は通常の投げと同じ
        break;
    case PsychoType::Thunder:
    case PsychoType::Chaser: {
        // 頭上で離すとそのままでは相手の上を通り過ぎるので、体の高さまで下ろして飛ばす(重力ぶんは打ち消す)
        TurnToTarget(throwable, spec.turn_rate, dt);
        const float rise = (FLY_HEIGHT - (float)GetOwner()->GetWorldMatrix().translate().y) * spec.height_rate;
        throwable->SetVelocity(dir_ * spec.speed + float3(0.0f, rise + throwable->GetGravityAccel() * dt, 0.0f));
        break;
    }
    case PsychoType::Hopper:
        TurnToTarget(throwable, spec.turn_rate, dt);
        throwable->SetVelocity(dir_ * spec.speed + float3(0.0f, throwable->IsGrounded() ? HOP_SPEED : (float)velocity.y, 0.0f));
        break;
    default:
        break;
    }

    // 必殺技だと分かるように軌跡を出す
    trail_left_ -= dt;
    if(trail_left_ <= 0.0f) {
        trail_left_ = TRAIL_INTERVAL;
        ComponentEffect::Object::Create(TRAIL_EFFECT, GetOwner()->GetWorldMatrix().translate(), float3(0.0f, 0.0f, 0.0f),
                                        float3(TRAIL_SCALE, TRAIL_SCALE, TRAIL_SCALE));
    }
}

CEREAL_REGISTER_TYPE(ComponentPsycho)
CEREAL_REGISTER_POLYMORPHIC_RELATION(Component, ComponentPsycho)
CEREAL_REGISTER_TYPE(ComponentPsychoShot)
CEREAL_REGISTER_POLYMORPHIC_RELATION(Component, ComponentPsychoShot)
