#pragma once
#include <Game/PoyPoy_Params.h>
#include <Game/Component/ComponentStateIdleWalk.h>
#include <Game/Component/ComponentKnockback.h>
#include <Game/Component/ComponentCrouch.h>
#include <Game/Component/ComponentDodge.h>
#include <Game/Component/ComponentPickUp.h>
#include <Game/PoyPoy_Character.h>
#include <utility>

namespace {
const PoyPoy::Param AIM_TURN_SPEED("PickUp", "AimTurnSpeed", 150.0f);    //!< 溜めている間に向きを変える速さ(度/秒)
const PoyPoy::Param PSYCHO_TURN_START("PickUp", "PsychoTurnStart", 20.0f);    //!< 必殺技の向きを変え始めの速さ(度/秒)
const PoyPoy::Param PSYCHO_TURN_SPEED("PickUp", "PsychoTurnSpeed", 160.0f);    //!< 必殺技の向きを変え続けたときの速さ(度/秒)
const PoyPoy::Param PSYCHO_TURN_RAMP("PickUp", "PsychoTurnRamp", 0.6f, 0.01f);    //!< 変え始めから一番速くなるまでの時間(秒)
constexpr float AIM_SNAP_LIMIT = 1.0e6f;    //!< 計算した向きへすぐ合わせるための、実質制限なしの回転上限
}    // namespace

void ComponentStateIdleWalk::Init()
{
    __super::Init();

    SetName<Component>("State IdleWalk");
}

void ComponentStateIdleWalk::Update()
{
    __super::Update();

    // オーナー(自分がAddComponentされたObject)を取得します
    // 処理されるときは必ずOwnerは存在しますので基本的にnullptrチェックは必要ありません
    auto owner = GetOwner();

    // ノックバック中は移動入力を無視してノックバックの移動に任せる
    if(auto knock = owner->GetComponent<ComponentKnockback>()) {
        if(knock->IsKnockingBack()) {
            if(auto mdl = owner->GetComponent<ComponentModel>())
                mdl->PlayAnimationNoSame("idle", true);
            return;
        }
    }

    // 前転中は移動入力を無視して前転の移動に任せる
    if(auto dodge = owner->GetComponent<ComponentDodge>()) {
        if(dodge->IsDodging()) {
            return;
        }
    }

    // 持ち上げている途中と、投げた直後の硬直中は動けない。硬直が終われば動けるが、投げのアニメーションを優先する
    bool play_move_anim = true;
    bool aiming         = false;    // 投げる向きを決めている途中か(足を止めて向きだけ変える)
    bool psycho_aim     = false;    // そのうち、必殺技の向きを決めているか
    // 続けて向きを変えた時間。このフレームで向きを変えなければ0に戻る
    const float turn_time = std::exchange(aim_turn_time_, 0.0f);
    if(auto pick_up = owner->GetComponent<ComponentPickUp>()) {
        const auto state = pick_up->GetState();
        if(state == ComponentPickUp::PickUpState::PickingUp || state == ComponentPickUp::PickUpState::Throwing) {
            play_move_anim = false;
            if(auto mdl = owner->GetComponent<ComponentModel>())
                mdl->PlayAnimationNoSame(state == ComponentPickUp::PickUpState::PickingUp ? "PickUp" : "throw", false);
        }
        if(state == ComponentPickUp::PickUpState::PickingUp || pick_up->IsStunned())
            return;
        psycho_aim = state == ComponentPickUp::PickUpState::PsychoAim;
        aiming     = psycho_aim || state == ComponentPickUp::PickUpState::Charging;
    }

    // 相手を追う必殺技は、左右を押すたびに隣の人へ狙いを移し、体は狙っている人のほうを向く
    if(auto pick_up = psycho_aim ? owner->GetComponent<ComponentPickUp>() : nullptr; pick_up && pick_up->GetAimTarget()) {
        const int right = flip_dir_ ? -1 : 1;
        if(IsKeyDown(key_right_))
            pick_up->ShiftAimTarget(right);
        else if(IsKeyDown(key_left_))
            pick_up->ShiftAimTarget(-right);

        float3 to = pick_up->GetAimTarget()->GetWorldMatrix().translate() - owner->GetWorldMatrix().translate();
        to.y      = 0.0f;
        if(auto mdl = owner->GetComponent<ComponentModel>()) {
            auto rot = quaternion::rotation_axis({0, 1, 0}, front_rot_ * DegToRad);
            if((float)length(to) > 0.01f)
                mdl->SetRotationToVectorWithLimit(mul(normalize(to), rot), rot_speed_);
            mdl->PlayAnimationNoSame("idle", true);
        }
        return;
    }

    // 移動方向
    float3 dir = GetInputDirection();

    // 移動キーが押されているか?
    if((float)length(dir) > 0.0f) {
        // 溜めている間は足を止め、押した方向へゆっくり向きだけ変える(離した所で止まるので細かく狙える)
        if(aiming) {
            if(auto mdl = owner->GetComponent<ComponentModel>()) {
                // 体が傾かないよう水平角だけで今の向きから少しずつ回す
                const float3 front = -mdl->GetWorldVectorAxisZ();
                const float  now   = atan2f(front.x, front.z);
                const float  want  = atan2f(dir.x, dir.z);
                const float  diff  = atan2f(sinf(want - now), cosf(want - now));    // -π～πに丸めた差
                // 必殺技は、少し押すとわずかに、押し続けると速く回して細かく狙えるようにする
                aim_turn_time_    = turn_time + GetDeltaTime();
                const float ramp  = (std::min)(turn_time / PSYCHO_TURN_RAMP, 1.0f);
                const float speed = psycho_aim ? PSYCHO_TURN_START + (PSYCHO_TURN_SPEED - PSYCHO_TURN_START) * ramp : AIM_TURN_SPEED.Get();
                const float limit = speed * DegToRad * GetDeltaTime();
                const float  angle = now + std::clamp(diff, -limit, limit);

                auto rot = quaternion::rotation_axis({0, 1, 0}, front_rot_ * DegToRad);
                mdl->SetRotationToVectorWithLimit(mul(float3(sinf(angle), 0.0f, cosf(angle)), rot), AIM_SNAP_LIMIT);
                mdl->PlayAnimationNoSame("idle", true);
            }
            return;
        }

        // 移動速度はキャラクターの「素早さ」ステータスに追随させる(足速バフアイテムがステータスへ効くため)
        float speed = move_speed_;
        if(auto character = std::dynamic_pointer_cast<PoyPoy::Character>(GetOwnerPtr()))
            speed = character->GetMoveSpeed();

        // しゃがみ中は移動速度を倍率で落とす
        if(auto crouch = owner->GetComponent<ComponentCrouch>()) {
            if(crouch->IsCrouching())
                speed *= crouch->GetMoveScale();
        }

        // キャラのローカル方向で移動をさせる
        owner->AddTranslate(dir * speed, true);

        // モデルを移動の方向に向けます
        if(auto mdl = owner->GetComponent<ComponentModel>()) {
            auto rot = quaternion::rotation_axis({0, 1, 0}, front_rot_ * DegToRad);    //< Y軸1度回転

            mdl->SetRotationToVectorWithLimit(mul(dir, rot), rot_speed_);
            if(play_move_anim)
                mdl->PlayAnimationNoSame("walk", true);
        }
    }
    else if(play_move_anim) {
        if(auto mdl = owner->GetComponent<ComponentModel>()) {
            mdl->PlayAnimationNoSame("idle", true);
        }
    }
}

float3 ComponentStateIdleWalk::GetInputDirection() const
{
    float3 dir{0, 0, 0};
    if(IsKey(key_up_))
        dir += {0, 0, -1};

    if(IsKey(key_down_))
        dir += {0, 0, 1};

    if(IsKey(key_right_))
        dir += {-1, 0, 0};

    if(IsKey(key_left_))
        dir += {1, 0, 0};

    if((float)length(dir) <= 0.0f)
        return dir;

    // 斜めでも長さを1にそろえる。方向反転デバフ中なら、押した方向と逆にする(前後左右すべて180度反転)
    dir = normalize(dir);
    return flip_dir_ ? -dir : dir;
}

void ComponentStateIdleWalk::FaceTo(const float3& dir)
{
    if(auto mdl = GetOwner()->GetComponent<ComponentModel>())
        mdl->SetRotationToVectorWithLimit(mul(dir, quaternion::rotation_axis({0, 1, 0}, front_rot_ * DegToRad)), AIM_SNAP_LIMIT);
}

ComponentStateIdleWalkPtr ComponentStateIdleWalk::SetMoveSpeed(const float speed)
{
    move_speed_ = speed;
    return std::dynamic_pointer_cast<ComponentStateIdleWalk>(shared_from_this());
}
ComponentStateIdleWalkPtr ComponentStateIdleWalk::SetRotateSpeed(const float speed)
{
    rot_speed_ = speed;
    return std::dynamic_pointer_cast<ComponentStateIdleWalk>(shared_from_this());
}

const float ComponentStateIdleWalk::GetMoveSpeed() const
{
    return move_speed_;
}

const float ComponentStateIdleWalk::GetRotateSpeed() const
{
    return rot_speed_;
}

ComponentStateIdleWalkPtr ComponentStateIdleWalk::SetKeys(int up, int down, int left, int right)
{
    // 移動キーの設定
    key_up_    = up;
    key_down_  = down;
    key_left_  = left;
    key_right_ = right;
    return std::dynamic_pointer_cast<ComponentStateIdleWalk>(shared_from_this());
}

void ComponentStateIdleWalk::GUI()
{
    __super::GUI();

    // GUI内に出現させる
    ImGui::Begin(GetOwner()->GetName().data());
    {
        ImGui::Separator();
    }
    ImGui::End();
}

CEREAL_REGISTER_TYPE(ComponentStateIdleWalk)
CEREAL_REGISTER_POLYMORPHIC_RELATION(Component, ComponentStateIdleWalk)
