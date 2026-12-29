//---------------------------------------------------------------------------
//! @file   ComponentBodyMotion.cpp
//! @brief  体の反動(溜めると反る、投げると踏み込む、倒れるとつぶれる)
//---------------------------------------------------------------------------
#include "ComponentBodyMotion.h"
#include "ComponentDodge.h"
#include "ComponentKnockback.h"
#include "ComponentPickUp.h"
#include <Game/PoyPoy_Params.h>
#include <System/Component/ComponentModel.h>
#include <algorithm>
#include <cmath>

namespace {
const PoyPoy::Param POWER("BodyMotion", "Power", 1.0f, 0.0f, 5.0f);    //!< 体の反動の大きさの倍率(0で動かない)

constexpr float SPRING_POWER = 260.0f;    //!< ばねの強さ(大きいほど速く動く)
constexpr float SPRING_BRAKE = 17.0f;     //!< ばねの止まりやすさ(小さいほど長く揺れる)
constexpr float STEP_MAX     = 0.02f;     //!< ばねを1回に進める時間の上限(秒。処理落ちで暴れないようにする)

constexpr float WALK_LEAN    = 6.0f;      //!< 歩いているときの傾き(度)
constexpr float WALK_SPEED   = 4.0f;      //!< 歩いているとみなす速さ(1秒あたりの距離)
constexpr float CHARGE_LEAN  = -9.0f;     //!< 溜めきったときの傾き(度。後ろへ反る)
constexpr float CHARGE_SINK  = 0.07f;     //!< 溜めきったときの縮み
constexpr float THROW_KICK   = 330.0f;    //!< 投げた瞬間に前へ倒れ込む勢い(度/秒)
constexpr float DOWN_KICK    = 5.0f;      //!< 地面に倒れた瞬間につぶれる勢い(1秒あたり)
constexpr float SQUASH_MAX   = 0.4f;      //!< 縮みの上限
constexpr float SQUASH_WIDE  = 0.5f;      //!< 縮んだぶん横へ広がる割合

constexpr float CHEER_TURN   = 0.35f;     //!< 喜ぶときに向きを変え終わるまでの時間(秒)
constexpr float CHEER_HOP    = 6.0f;      //!< 喜んで跳ねる高さ
constexpr float CHEER_CYCLE  = 0.45f;     //!< 1回跳ねる時間(秒)
constexpr float CHEER_SQUASH = 0.10f;     //!< 着地したときの縮み
}    // namespace

void ComponentBodyMotion::Spring::Update(float target, float dt)
{
    while(dt > 0.0f) {
        const float step = (std::min)(dt, STEP_MAX);
        speed           += ((target - value) * SPRING_POWER - speed * SPRING_BRAKE) * step;
        value           += speed * step;
        dt              -= step;
    }
}

void ComponentBodyMotion::Cheer(const float3& direction)
{
    cheer_time_ = 0.0f;
    cheer_dir_  = direction;
}

void ComponentBodyMotion::LateUpdate()
{
    __super::LateUpdate();

    auto        owner = GetOwner();
    auto        model = owner->GetComponent<ComponentModel>();
    const float dt    = GetDeltaTime();
    if(!model || dt <= 0.0f)
        return;

    auto       knock    = owner->GetComponent<ComponentKnockback>();
    auto       dodge    = owner->GetComponent<ComponentDodge>();
    auto       pick_up  = owner->GetComponent<ComponentPickUp>();
    const bool knocking = knock && knock->IsKnockingBack();
    const bool dodging  = dodge && dodge->IsDodging();

    const float3 pos   = owner->GetWorldMatrix().translate();
    const float  moved = started_ ? hypotf(pos.x - last_pos_.x, pos.z - last_pos_.z) / dt : 0.0f;
    last_pos_          = pos;
    started_           = true;

    // 状態ごとの傾きと縮み。飛んでいる間と前転中は、そちらの動きに任せる
    float lean   = 0.0f;
    float squash = 0.0f;
    bool  throwing = false;
    if(!knocking && !dodging && pick_up) {
        throwing = pick_up->GetState() == ComponentPickUp::PickUpState::Throwing;
        if(pick_up->GetState() == ComponentPickUp::PickUpState::Charging) {
            lean   = CHARGE_LEAN * pick_up->GetChargeRate();
            squash = CHARGE_SINK * pick_up->GetChargeRate();
        }
    }
    if(!knocking && !dodging && lean == 0.0f && moved > WALK_SPEED)
        lean = WALK_LEAN;

    const bool down = knock && knock->IsDown();
    if(throwing && !was_throw_)
        lean_.speed += THROW_KICK;
    if(down && !was_down_)
        squash_.speed += DOWN_KICK;
    was_throw_ = throwing;
    was_down_  = down;
    lean_.Update(lean, dt);
    squash_.Update(squash, dt);

    float3 front = -model->GetWorldVectorAxisZ();
    front.y      = 0.0f;
    if((float)length(front) <= 0.001f)
        return;    // 前転や転倒で真上や真下を向いている間は、向きが決まらない
    front = normalize(front);

    float tilt  = knocking || dodging ? 0.0f : lean_.value * POWER;
    float sink  = squash_.value * POWER;
    float hop   = 0.0f;
    float turn  = 0.0f;
    if(cheer_time_ >= 0.0f && !knocking) {
        cheer_time_ += dt;
        const float rate  = (std::min)(cheer_time_ / CHEER_TURN, 1.0f);
        const float diff  = atan2f(cheer_dir_.x, cheer_dir_.z) - atan2f(front.x, front.z);
        const float cycle = fmodf(cheer_time_, CHEER_CYCLE) / CHEER_CYCLE;
        const float jump  = 4.0f * cycle * (1.0f - cycle);
        turn = atan2f(sinf(diff), cosf(diff)) * rate * rate * (3.0f - 2.0f * rate);
        hop  = CHEER_HOP * jump;
        sink = CHEER_SQUASH * (1.0f - 3.0f * jump) * rate;
        tilt = 0.0f;
    }
    sink = std::clamp(sink, -SQUASH_MAX, SQUASH_MAX);

    // 足元を中心に、つぶして、傾けて、向きを変える
    const float wide   = 1.0f + sink * SQUASH_WIDE;
    matrix      deform = matrix::translate(-pos);
    deform             = mul(deform, matrix::scale(wide, 1.0f - sink, wide));
    deform             = mul(deform, matrix::rotateAxis(normalize(cross(float3(0.0f, 1.0f, 0.0f), front)), tilt * DegToRad));
    deform             = mul(deform, matrix::rotateAxis(float3(0.0f, 1.0f, 0.0f), turn));
    deform             = mul(deform, matrix::translate(pos + float3(0.0f, hop, 0.0f)));
    model->SetDrawDeform(deform);
}

CEREAL_REGISTER_TYPE(ComponentBodyMotion)
CEREAL_REGISTER_POLYMORPHIC_RELATION(Component, ComponentBodyMotion)
