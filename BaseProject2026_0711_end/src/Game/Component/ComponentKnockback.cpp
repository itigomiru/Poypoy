//---------------------------------------------------------------------------
//! @file   ComponentKnockback.cpp
//! @brief  ノックバックコンポーネント
//---------------------------------------------------------------------------
#pragma once
#include <Game/PoyPoy_Params.h>
#include <Game/Component/ComponentKnockback.h>
#include <Game/Component/ComponentThrowable.h>
#include <Game/Component/ComponentCrouch.h>
#include <Game/Component/ComponentStateIdleWalk.h>
#include <Game/PoyPoy_Character.h>
#include <Game/PoyPoy_Throwable.h>
#include <System/Graphics/NativeEffects.h>
#include <algorithm>
#include <cmath>

namespace {
const PoyPoy::Param SHOCK_BASE("HitFeel", "ShockRadius", 9.0f);             //!< 当たったときの衝撃の輪の、一番小さい半径
const PoyPoy::Param SHOCK_PER_DAMAGE("HitFeel", "ShockPerDamage", 0.6f);    //!< ダメージ1ごとに大きくなる、衝撃の輪の半径
const PoyPoy::Param LAUNCH_RISE("Knockback", "LaunchRise", 26.0f);    //!< 飛び上がる速さ(倍率1のとき)
constexpr float LAUNCH_FORWARD  = 0.7f;      //!< 飛んでいる間の水平の速さ(knock_speed_に対する割合)
constexpr float KNOCK_GRAVITY   = 98.0f;     //!< 落ちる加速度
constexpr float TILT_TIME       = 0.3f;      //!< 飛び始めてから体が横倒しになるまでの時間(秒)
constexpr float BOUNCE_RATE     = 0.35f;     //!< 地面で弾んだあとに残る上向きの速さの割合
constexpr float LAND_SLOW       = 0.5f;      //!< 地面に落ちたあとに残る水平の速さの割合
const PoyPoy::Param LIE_TIME("Knockback", "DownTime", 0.7f);    //!< ダウンして倒れている時間(秒。この間だけ掴んで持ち上げられる)
constexpr float GET_UP_TIME     = 0.25f;     //!< 起き上がる時間(秒)
constexpr float KNOCK_OUT_SCALE = 0.3f;      //!< HPが0になってその場で倒れるときの、吹き飛びの強さの倍率
constexpr float TILT_ANGLE      = 90.0f;     //!< 倒れきったときの傾き(度)
constexpr float BODY_CENTER     = 10.0f;     //!< 直立しているときの体の中心の高さ(ここを軸に倒れる)
constexpr float LIE_CENTER      = 3.5f;      //!< 横たわっているときの体の中心の高さ
constexpr float LAND_DUST_SCALE = 7.0f;      //!< 土ぼこりの大きさ
constexpr float LAND_DUST_RISE  = 1.5f;      //!< 土ぼこりを出す高さ(地面に埋もれないように少し浮かせる)

const PoyPoy::Param HELD_TIME_MAX("Knockback", "HeldTimeMax", 5.0f);    //!< 持たれてから自動で抜け出すまでの時間(秒)
const PoyPoy::Param HELD_TIME_MIN("Knockback", "HeldTimeMin", 1.0f);    //!< 連打しても、これより早くは抜け出せない時間(秒)
const PoyPoy::Param STRUGGLE_STEP("Knockback", "StruggleStep", 0.35f);    //!< 移動ボタンを1回押すごとに縮まる時間(秒)
constexpr float SHAKE_TIME      = 0.2f;     //!< もがいて揺れている時間(秒)
constexpr float SHAKE_ANGLE     = 12.0f;    //!< もがいて揺れる角度(度)
constexpr float SHAKE_SPEED     = 45.0f;    //!< もがいて揺れる速さ(ラジアン/秒)
constexpr float ESCAPE_FORWARD  = 18.0f;    //!< 抜け出して降りるときの水平の速さ
constexpr float ESCAPE_TURN     = 0.25f;    //!< 抜け出してから体が直立に戻るまでの時間(秒)
const PoyPoy::Param THROWN_DAMAGE("Knockback", "ThrownDamage", 5.0f);    //!< 投げられて地面に落ちたときのダメージ(小さいクリスタルの直撃と同じ)
const PoyPoy::Param BODY_HIT_DAMAGE("Knockback", "BodyHitDamage", 10.0f);    //!< 投げられた体が当たった相手へのダメージ(大きいクリスタルの直撃と同じ)
const PoyPoy::Param BODY_THROW_SPEED("PickUp", "GrabThrowSpeed", 35.0f, 0.1f);    //!< 体を投げる初速度(当たったときの強さの基準)
constexpr float BODY_HIT_REMAIN = 0.2f;     //!< 体が相手に当たったあとに残る、水平の速さの割合
const PoyPoy::Param GUARD_SLIDE("Crouch", "BlastSlide", 10.0f, 0.0f);    //!< しゃがんで爆風を受けたときに、後ろへ滑る距離
constexpr float GUARD_FRICTION  = 8.0f;     //!< しゃがんで滑るときの摩擦(毎秒の減速率)
constexpr float GUARD_STOP      = 0.5f;     //!< しゃがんで滑るのをやめる速さ
constexpr float STARS_SCALE     = 9.0f;     //!< しりもちの星が飛び散る大きさ
constexpr float STARS_RISE      = 5.0f;     //!< しりもちの星を出す高さ

const PoyPoy::Param HIT_SCALE_MIN("Knockback", "WeakHitRate", 0.8f);    //!< 弱く投げた物が当たったときの強さの倍率
const PoyPoy::Param HIT_SCALE_MAX("Knockback", "StrongHitRate", 1.4f);    //!< 最大まで溜めた物が当たったときの強さの倍率
constexpr float HIT_RATE_MIN  = 0.4f;    //!< HIT_SCALE_MIN になる、投げ物の速さの割合(基準の投げ速度に対して)
constexpr float HIT_RATE_MAX  = 2.0f;    //!< HIT_SCALE_MAX になる、投げ物の速さの割合

//! @brief 投げた速さから、当たったときの吹き飛びの強さを求める(強く投げた物ほど強く飛ばす)
//! @param speed 当たったときの速さ
//! @param base  基準の投げ速度
float HitPower(float speed, float base)
{
    const float rate = std::clamp((speed / (std::max)(base, 1.0f) - HIT_RATE_MIN) / (HIT_RATE_MAX - HIT_RATE_MIN), 0.0f, 1.0f);
    return HIT_SCALE_MIN + (HIT_SCALE_MAX - HIT_SCALE_MIN) * rate;
}
}    // namespace

void ComponentKnockback::Init()
{
    __super::Init();

    SetName<Component>("Knockback");

    // 体躯と同じ形状の受け用コリジョンを自分で追加する。THROWABLEにだけ物理で当たる
    auto target = GetOwner()
                      ->AddComponent<ComponentCollisionCapsule>()    //
                      ->SetRadius(target_radius_)
                      ->SetHeight(target_height_)
                      ->SetMass(target_mass_)
                      ->SetTranslate(target_translate_)
                      ->SetCollisionGroup(ComponentCollision::CollisionGroup::ENEMY)
                      ->SetHitCollisionGroup((u32)ComponentCollision::CollisionGroup::THROWABLE);

    std::weak_ptr<ComponentKnockback> weak = std::dynamic_pointer_cast<ComponentKnockback>(shared_from_this());
    target->OnHitFunc                      = [weak](const ComponentCollision::HitInfo& hit_info) {
        if(auto self = weak.lock())
            self->OnKnockHit(hit_info);
    };

    target_ = target;

    if(auto mdl = GetOwner()->GetComponent<ComponentModel>())
        mdl_ = mdl;
}

void ComponentKnockback::Update()
{
    __super::Update();

    float dt = GetDeltaTime();

    if(knocking_) {
        if(knock_phase_ == KnockPhase::Held)
            UpdateHeld(dt);
        else
            UpdateKnock(dt);
        if(knocking_)
            return;

        // ノックバック終了: ここから無敵時間をカウントする(当たり判定なしは継続)
        invincible_left_ = invincible_time_;
        flash_on_        = true;
        flash_left_      = flash_interval_;
        return;
    }

    // しゃがんで爆風を受けたら、倒れずに少しだけ後ろへ滑る
    if((float)length(guard_velocity_) > GUARD_STOP) {
        GetOwner()->SetTranslate(GetOwner()->GetWorldMatrix().translate() + guard_velocity_ * dt);
        guard_velocity_ *= (std::max)(1.0f - GUARD_FRICTION * dt, 0.0f);
    }

    // 前転回避の無敵時間: 点滅させずに当たり判定なしだけ続ける。
    // ノックバック後の無敵時間とは独立して数える(片方の残り時間に依存させると減らずに無敵が続いてしまう)
    if(dodge_invincible_left_ > 0.0f) {
        dodge_invincible_left_ -= dt;
        if(dodge_invincible_left_ <= 0.0f) {
            dodge_invincible_left_ = 0.0f;

            // 当たり判定だけ戻す(モデルの表示は触らない)
            if(invincible_left_ <= 0.0f) {
                if(auto col = target_.lock())
                    col->SetCollisionStatus(ComponentCollision::CollisionBit::DisableHit, false);
            }
        }
    }

    if(invincible_left_ > 0.0f) {
        invincible_left_ -= dt;

        if(invincible_left_ > 0.0f) {
            // 無敵時間中: モデルを点滅させる
            flash_left_ -= dt;
            if(flash_left_ <= 0.0f) {
                flash_left_ = flash_interval_;
                flash_on_   = !flash_on_;
                if(auto mdl = mdl_.lock())
                    mdl->SetDrawMeshIndex(flash_on_ ? std::vector<int>{-1} : std::vector<int>{});
            }
            return;
        }

        // 無敵時間終了: 当たり判定とモデルの表示を戻す
        invincible_left_ = 0.0f;
        if(auto mdl = mdl_.lock())
            mdl->SetDrawMeshIndex(std::vector<int>{-1});
        if(auto col = target_.lock())
            col->SetCollisionStatus(ComponentCollision::CollisionBit::DisableHit, false);
    }
}

void ComponentKnockback::OnKnockHit(const ComponentCollision::HitInfo& hitInfo)
{
    if(!hitInfo.hit_ || !hitInfo.hit_collision_)
        return;

    // オーバーラップのペアは押し戻しが0なので実ヒットを絞る
    if((float)length(hitInfo.push_) <= 0.01f)
        return;

    if(hitInfo.hit_collision_->GetCollisionGroup() != ComponentCollision::CollisionGroup::THROWABLE)
        return;

    ReceiveThrowable(hitInfo.hit_collision_->GetOwner()->GetComponent<ComponentThrowable>(), hitInfo.hit_position_, hitInfo.push_);
}

void ComponentKnockback::ReceiveThrowable(const ComponentThrowablePtr& throwable, const float3& position, const float3& toward)
{
    // ノックバック中・無敵時間中(前転回避の無敵時間も含む)は当たらない
    if(IsInvincible())
        return;

    // 攻撃判定は投げたときだけONで当たって消えるので、無効な投げ物はノックバックしない
    if(!throwable || !throwable->IsArmed())
        return;

    // 着弾で爆発する投げ物は直撃ダメージを適用しない(爆発側の範囲ダメージのみが乗るようにする)
    auto       thrower  = dynamic_cast<PoyPoy::Throwable*>(throwable->GetOwner());
    const bool explodes = thrower && thrower->ExplodesOnHit();

    // 自分が投げた物には当たらない(離した直後に自分の体へ触れても自滅しないように)
    auto thrower_obj = throwable->GetThrower().lock();
    if(thrower_obj && thrower_obj == GetOwnerPtr())
        return;

    // 投げ物の速度の水平方向へノックバックする
    float3 vel = throwable->GetVelocity();
    vel.y      = 0.0f;

    float speed = (float)sqrtf(dot(vel, vel));
    if(speed <= 0.01f || !throwable->MarkHit(GetOwnerPtr()))
        return;

    // 衝突で投げ物の前進の勢いを殺してその場に落とす(オーナーのノックバックと一緒に飛ぶのを防ぐ)
    throwable->SetVelocity({0.0f, throwable->GetVelocity().y, 0.0f});

    // 爆弾の直撃は爆発側の範囲ダメージのみ適用するため、ここでの直撃ダメージとヒットエフェクトは重ねない。
    // 吹き飛びは投げ物側のGetKnockbackScale()で直撃も2倍(爆風側も同倍率)
    const float damage = thrower && !explodes ? (thrower->GetDamage() + throwable->GetBonusDamage()) * throwable->GetDamageRate() : 0.0f;
    const float power  = HitPower(speed, throwable->GetThrowSpeed()) * (thrower ? thrower->GetKnockbackScale() : 1.0f);
    TakeHit(vel / speed, damage, power, thrower_obj, position, toward, !explodes);
}

void ComponentKnockback::TakeHit(const float3& dir, float damage, float power, const ObjectPtr& attacker, const float3& position, const float3& toward, bool effect)
{
    // オーナーがキャラクターならHPを減らす(Character側で0に丸める/HP0でダウン体になる)
    if(auto character = std::dynamic_pointer_cast<PoyPoy::Character>(GetOwnerPtr()))
        character->ApplyDamage(damage);

    // 投げて当てた回数を投げ主の得点に加える
    if(auto character = std::dynamic_pointer_cast<PoyPoy::Character>(attacker))
        character->AddDirectHit();

    // 当たった地点に、弾かれていく方向へ正面(+Z)を向けたヒットエフェクトを出す(再生終了で自動消滅)
    if(effect) {
        const float yaw = atan2f(toward.x, toward.z) / DegToRad + hit_effect_yaw_offset_;
        ComponentEffect::Object::Create(hit_effect_path_, position, float3(0.0f, yaw, 0.0f), float3(hit_effect_scale_, hit_effect_scale_, hit_effect_scale_));
    }

    // 痛い攻撃ほど大きな衝撃の輪を広げる(爆発で当たったときは、爆風の見た目があるので出さない)
    if(effect)
        NativeEffects::PlayShock(DirectX::XMFLOAT3(position.x, position.y, position.z), SHOCK_BASE + SHOCK_PER_DAMAGE * damage);

    // しゃがみが効くのは爆風だけ。爆発する物の直撃は、このあとの爆風に任せる(先に飛ばすと、しゃがみが解けてしまう)
    auto crouch = GetOwner()->GetComponent<ComponentCrouch>();
    if(effect || !crouch || !crouch->IsCrouching())
        StartKnock(dir, power);
}

void ComponentKnockback::HitOthers()
{
    auto self    = std::dynamic_pointer_cast<PoyPoy::Character>(GetOwnerPtr());
    auto thrower = holder_.lock();
    auto body    = body_.lock();
    const float speed = (float)length(knock_velocity_);
    if(!self || !body || speed <= 0.01f)
        return;

    // 投げ物と同じく、当たるのは1回だけ(同時に触れた相手には全員に当たる)
    const float height = LIE_CENTER + knock_height_;
    for(auto& other : Scene::Object::GetArray<PoyPoy::Character>()) {
        auto knock = other->GetComponent<ComponentKnockback>();
        if(other == self || other == thrower || !knock || !other->IsAlive() || knock->IsInvincible())
            continue;
        auto target = knock->target_.lock();
        if(!target)
            continue;

        // 自分は横たわり、相手は立っているので、水平の距離と高さの差に分けて調べる
        const float3 pos     = other->GetWorldMatrix().translate();
        const float3 closest = GetClosestPoint(pos);
        const float  low     = target->GetRadius();
        const float  high    = (std::max)(target->GetHeight() - target->GetRadius(), low);
        const float3 gap(pos.x - closest.x, std::clamp(height, low, high) - height, pos.z - closest.z);
        if((float)length(gap) > body->GetRadius() + target->GetRadius())
            continue;

        const float3 dir = knock_velocity_ / speed;
        knock->TakeHit(dir, BODY_HIT_DAMAGE, HitPower(speed, BODY_THROW_SPEED), thrower, float3(pos.x, pos.y + std::clamp(height, low, high), pos.z) - dir * target->GetRadius(), dir, true);
        thrown_hit_ = true;
    }
    if(thrown_hit_)
        knock_velocity_ *= BODY_HIT_REMAIN;
}

void ComponentKnockback::KnockBack(const float3& away_dir, float scale)
{
    // 直撃と同じく、ノックバック中・無敵時間中は受け付けない(この爆風でHPが0になって倒れ始めたところなら、爆風で飛ばす)
    const bool just_knocked_out = knocked_out_ && knock_elapsed_ <= 0.0f;
    if((knocking_ && !just_knocked_out) || invincible_left_ > 0.0f || dodge_invincible_left_ > 0.0f)
        return;

    // 爆心から離れる方向(水平成分だけ使う)
    float3 dir = away_dir;
    dir.y      = 0.0f;
    float len  = (float)sqrtf(dot(dir, dir));
    if(len <= 0.01f)
        return;

    // しゃがみ中は倒れず、少し滑るだけにする(ダメージの軽減は呼び出し側の爆風処理で適用)
    if(auto crouch = GetOwner()->GetComponent<ComponentCrouch>(); crouch && crouch->IsCrouching()) {
        guard_velocity_ = dir * (GUARD_SLIDE * GUARD_FRICTION / len);
        return;
    }

    StartKnock(dir / len, scale);
}

void ComponentKnockback::KnockOut()
{
    if(knocked_out_)
        return;
    knocked_out_ = true;

    // 点滅で消えている瞬間に倒れても、見えなくならないようにする
    invincible_left_       = 0.0f;
    dodge_invincible_left_ = 0.0f;
    if(auto mdl = mdl_.lock()) {
        mdl->SetDrawMeshIndex(std::vector<int>{-1});
        mdl->PlayAnimationNoSame("idle", true);    // 歩いている途中で倒れても、寝たまま足が動き続けないようにする
    }

    if(!knocking_) {
        // しゃがみで縮んだ大きさのまま倒れないよう、先に戻す
        if(auto crouch = GetOwner()->GetComponent<ComponentCrouch>())
            crouch->StandUp();

        // その場で後ろへ倒れる。投げ物や爆風で倒されたときは、このあとその向きと強さで上書きされる
        float3 back{0.0f, 0.0f, 1.0f};
        if(auto mdl = mdl_.lock())
            back = mdl->GetWorldVectorAxisZ();
        back.y = 0.0f;
        StartKnock((float)length(back) > 0.001f ? normalize(back) : float3(0.0f, 0.0f, 1.0f), KNOCK_OUT_SCALE);
    }
    else if(knock_phase_ == KnockPhase::GettingUp || knock_phase_ == KnockPhase::Escaping) {
        knock_phase_ = KnockPhase::Flying;
        knock_rise_  = 0.0f;
    }

    // 倒れた体が見えない壁になって、ほかのキャラや投げ物の邪魔をしないようにする
    SetBodyHeld(true);
}

void ComponentKnockback::StartKnock(const float3& dir, float scale)
{
    knocking_       = true;
    knock_elapsed_  = 0.0f;
    guard_velocity_ = {0.0f, 0.0f, 0.0f};

    // 高さと水平の速さの両方が伸びるので、倍率は平方根にして飛距離が倍率どおりに伸びるようにする
    const float rate = sqrtf((std::max)(scale, 0.0f));
    knock_phase_     = KnockPhase::Flying;
    phase_time_      = 0.0f;
    knock_dir_       = dir;
    knock_velocity_  = dir * (knock_speed_ * LAUNCH_FORWARD * rate);
    knock_rise_      = LAUNCH_RISE * rate;
    knock_height_    = 0.0f;
    knock_tilt_      = 0.0f;
    bounced_         = false;
    thrown_          = false;
    holder_.reset();
    if(auto mdl = mdl_.lock())
        stand_matrix_ = mdl->GetMatrix();

    // 倒れるのに合わせて傾けるので、立っているときの当たり判定の向きを覚えておく
    auto target = target_.lock();
    for(auto& body : GetOwner()->GetComponents<ComponentCollisionCapsule>()) {
        if(body == target)
            continue;
        body_        = body;
        body_matrix_ = body->GetMatrix();
        break;
    }
    if(target)
        target_matrix_ = target->GetMatrix();

    // ノックバック中は当たり判定なしにして、もう一度当たったり押されたりしないようにする
    if(auto col = target_.lock())
        col->SetCollisionStatus(ComponentCollision::CollisionBit::DisableHit, true);
}

void ComponentKnockback::UpdateKnock(float dt)
{
    knock_elapsed_ += dt;
    phase_time_    += dt;

    switch(knock_phase_) {
    case KnockPhase::Flying:
        knock_rise_   -= KNOCK_GRAVITY * dt;
        knock_height_ += knock_rise_ * dt;
        knock_tilt_    = (std::min)(knock_elapsed_ / TILT_TIME, 1.0f);
        if(knock_height_ > 0.0f || knock_rise_ > 0.0f)
            break;

        // 地面に落ちた。1回だけ小さく弾んで、次に落ちたら倒れたまま滑る
        knock_height_    = 0.0f;
        knock_velocity_ *= LAND_SLOW;
        PlayLandingDust();
        if(thrown_ && !bounced_)
            LandThrown();
        if(!bounced_) {
            bounced_    = true;
            knock_rise_ = -knock_rise_ * BOUNCE_RATE;
        }
        else {
            knock_phase_ = KnockPhase::Lying;
            phase_time_  = 0.0f;
        }
        break;
    case KnockPhase::Lying:
        knock_tilt_ = 1.0f;
        if(!knocked_out_ && phase_time_ >= LIE_TIME) {
            knock_phase_ = KnockPhase::GettingUp;
            phase_time_  = 0.0f;
        }
        break;
    case KnockPhase::GettingUp: {
        const float rate = (std::min)(phase_time_ / GET_UP_TIME, 1.0f);
        knock_tilt_      = 1.0f - rate * rate * (3.0f - 2.0f * rate);
        if(rate >= 1.0f)
            knocking_ = false;
        break;
    }
    case KnockPhase::Escaping:
        knock_rise_   -= KNOCK_GRAVITY * dt;
        knock_height_  = (std::max)(knock_height_ + knock_rise_ * dt, 0.0f);
        knock_tilt_    = 1.0f - (std::min)(phase_time_ / ESCAPE_TURN, 1.0f);
        if(knock_height_ <= 0.0f && knock_tilt_ <= 0.0f)
            knocking_ = false;
        break;
    case KnockPhase::Held:
        break;    // UpdateHeld() が進める
    }

    // 地面に着いている間は摩擦で減速する
    if(knock_phase_ == KnockPhase::Lying || knock_phase_ == KnockPhase::GettingUp)
        knock_velocity_ *= (std::max)(1.0f - knock_friction_ * dt, 0.0f);

    if(knocking_) {
        GetOwner()->SetTranslate(GetOwner()->GetWorldMatrix().translate() + knock_velocity_ * dt);
        if(thrown_ && !bounced_ && !thrown_hit_)
            HitOthers();
    }
    else {
        knock_velocity_ = {0.0f, 0.0f, 0.0f};
        SetBodyHeld(false);
    }

    ApplyKnockPose();
}

bool ComponentKnockback::StartHeld(const ObjectPtr& holder)
{
    if(!IsDown() || !holder)
        return false;

    holder_         = holder;
    knock_phase_    = KnockPhase::Held;
    phase_time_     = 0.0f;
    held_time_      = 0.0f;
    struggle_       = 0.0f;
    shake_          = 0.0f;
    knock_tilt_     = 1.0f;
    knock_velocity_ = {0.0f, 0.0f, 0.0f};
    SetBodyHeld(true);

    // うつ伏せや横向きに倒れていても、仰向けにそろえる(正面が頭と反対を向いていれば、倒したときに上を向く)
    float3 face = -stand_matrix_.axisZ();
    face.y      = 0.0f;
    if((float)length(face) > 0.001f) {
        const float3 head = knock_dir_;
        knock_dir_        = -normalize(face);
        TurnLying(head);
    }
    return true;
}

void ComponentKnockback::UpdateHeld(float dt)
{
    // 起き上がらないダウン体は、もがいたり抜け出したりしない
    if(knocked_out_) {
        if(holder_.expired())
            EscapeHeld();
        return;
    }

    held_time_ += dt;
    shake_      = (std::max)(shake_ - dt / SHAKE_TIME, 0.0f);

    // 移動ボタンを押すたびに、抜け出すまでの時間が縮まる
    if(auto walk = GetOwner()->GetComponent<ComponentStateIdleWalk>()) {
        for(int key : {walk->GetKeyUp(), walk->GetKeyDown(), walk->GetKeyLeft(), walk->GetKeyRight()}) {
            if(!Input::IsKeyDown(key))
                continue;
            struggle_ += STRUGGLE_STEP;
            shake_     = 1.0f;
        }
    }

    // 時間が来たか、持っていた相手がいなくなったら抜け出す
    if(holder_.expired() || held_time_ >= (std::max)(HELD_TIME_MAX - struggle_, HELD_TIME_MIN.Get()))
        EscapeHeld();
}

void ComponentKnockback::SetHeldPose(const float3& pos, float height, const float3& side, const float3& front)
{
    TurnLying(side);
    escape_dir_   = front;
    knock_height_ = (std::max)(height - LIE_CENTER, 0.0f);
    GetOwner()->SetTranslate(pos);
    ApplyKnockPose();
}

void ComponentKnockback::ThrowHeld(const float3& pos, float height, const float3& velocity, float damage_rate)
{
    knock_phase_      = KnockPhase::Flying;
    phase_time_       = 0.0f;
    knock_height_     = (std::max)(height - LIE_CENTER, 0.0f);
    knock_rise_       = velocity.y;
    knock_velocity_   = velocity;
    knock_velocity_.y = 0.0f;
    bounced_          = false;
    thrown_           = true;
    thrown_hit_       = false;
    thrown_rate_      = damage_rate;
    shake_            = 0.0f;
    knock_elapsed_    = (std::max)(knock_elapsed_, TILT_TIME);    // 横たわったまま飛ばす
    GetOwner()->SetTranslate(pos);
    ApplyKnockPose();
}

void ComponentKnockback::EscapeHeld()
{
    if(!knocking_ || knock_phase_ != KnockPhase::Held)
        return;

    // 起き上がらないダウン体は、横たわったままその場に落ちる
    if(knocked_out_) {
        knock_phase_    = KnockPhase::Flying;
        phase_time_     = 0.0f;
        knock_rise_     = 0.0f;
        knock_velocity_ = {0.0f, 0.0f, 0.0f};
        knock_elapsed_  = (std::max)(knock_elapsed_, TILT_TIME);
        bounced_        = false;
        thrown_         = false;
        holder_.reset();
        return;
    }

    knock_phase_    = KnockPhase::Escaping;
    phase_time_     = 0.0f;
    knock_rise_     = 0.0f;
    knock_velocity_ = escape_dir_ * ESCAPE_FORWARD;
    shake_          = 0.0f;
    holder_.reset();
}

float ComponentKnockback::GetFallTime(float height)
{
    return sqrtf(2.0f * (std::max)(height - LIE_CENTER, 0.0f) / KNOCK_GRAVITY);
}

void ComponentKnockback::LandThrown()
{
    const float3 pos = GetOwner()->GetWorldMatrix().translate();
    if(NativeEffects::Enabled()) {
        static const int preset = NativeEffects::LoadPreset("hitstars");
        NativeEffects::Play(preset, DirectX::XMFLOAT3(pos.x, (float)pos.y + STARS_RISE, pos.z), STARS_SCALE);
    }

    // 起き上がらないダウン体を投げても、得点とダメージはない(同じ体を投げ続けて点を稼げないように)
    if(knocked_out_)
        return;

    // 投げて当てた回数と同じ扱いで、投げた相手の得点に加える
    if(auto attacker = std::dynamic_pointer_cast<PoyPoy::Character>(holder_.lock()))
        attacker->AddDirectHit();
    if(auto character = std::dynamic_pointer_cast<PoyPoy::Character>(GetOwnerPtr()))
        character->ApplyDamage(THROWN_DAMAGE * thrown_rate_);
}

float3 ComponentKnockback::GetClosestPoint(const float3& pos) const
{
    const float3 center = GetOwner()->GetWorldMatrix().translate();
    const float  reach  = GetLieReach(knock_dir_);
    return center + knock_dir_ * std::clamp((float)dot(pos - center, knock_dir_), -reach, reach);
}

float ComponentKnockback::GetLieReach(const float3& dir) const
{
    auto body = body_.lock();
    if(!knocking_ || !body)
        return 0.0f;
    const float half = (std::max)(body->GetHeight() * 0.5f - body->GetRadius(), 0.0f);
    return half * sinf(knock_tilt_ * TILT_ANGLE * DegToRad) * fabsf((float)dot(dir, knock_dir_));
}

void ComponentKnockback::ApplyBodyPose()
{
    auto body   = body_.lock();
    auto target = target_.lock();
    if(!knocking_) {
        if(body)
            body->SetMatrix(body_matrix_);
        if(target)
            target->SetMatrix(target_matrix_);
        return;
    }

    // カプセルは原点が足元の端にある。倒しても一番低い所が足元の高さに来るように、中心を下げて回す
    auto pose = [&](const ComponentCollisionCapsulePtr& capsule, float tilt, float rise) {
        const float  angle  = tilt * TILT_ANGLE * DegToRad;
        const matrix turn   = matrix::rotateAxis(cross(float3(0.0f, 1.0f, 0.0f), knock_dir_), angle);
        const float3 axis   = float3(0.0f, cosf(angle), 0.0f) + knock_dir_ * sinf(angle);
        const float  half   = capsule->GetHeight() * 0.5f;
        const float  center = capsule->GetRadius() + (std::max)(half - capsule->GetRadius(), 0.0f) * cosf(angle) + rise;
        capsule->SetMatrix(mul(turn, matrix::translate(float3(0.0f, center, 0.0f) - axis * half)));
    };

    // 体のほうは重力を受けて地面に乗っているので、飛んでいる間も地面から離さない。
    // 地面との当たりは斜めの体を支えきれず少し沈むので、立っているか横になっているかのどちらかにする
    if(body)
        pose(body, knock_tilt_ >= 0.5f ? 1.0f : 0.0f, 0.0f);
    if(target)
        pose(target, knock_tilt_, knock_height_);
}

void ComponentKnockback::TurnLying(const float3& dir)
{
    const float angle = atan2f(cross(knock_dir_, dir).y, dot(knock_dir_, dir));
    stand_matrix_     = mul(stand_matrix_, matrix::rotateAxis(float3(0.0f, 1.0f, 0.0f), angle));
    knock_dir_        = dir;
}

void ComponentKnockback::SetBodyHeld(bool held)
{
    if(held == (body_hit_group_ != 0))
        return;

    // 受け用コリジョンはノックバック中ずっと当たりなしなので、重力を受ける体のほうだけ切り替える
    for(auto& body : GetOwner()->GetComponents<ComponentCollisionCapsule>()) {
        if(body == target_.lock())
            continue;
        if(held) {
            body_hit_group_ = body->GetHitCollisionGroup();
            body->SetHitCollisionGroup((u32)ComponentCollision::CollisionGroup::GROUND | (u32)ComponentCollision::CollisionGroup::WALL);
        }
        else {
            body->SetHitCollisionGroup(body_hit_group_);
        }
    }
    if(!held)
        body_hit_group_ = 0;
}

void ComponentKnockback::ApplyKnockPose()
{
    ApplyBodyPose();

    auto mdl = mdl_.lock();
    if(!mdl)
        return;

    // 終わったら、誤差を残さないように元の行列へ戻す
    if(!knocking_) {
        mdl->SetMatrix(stand_matrix_);
        return;
    }

    // 体の中心を軸に、頭が飛んでいく方向へ来るように倒す
    const float3 axis   = cross(float3(0.0f, 1.0f, 0.0f), knock_dir_);
    const float  center = BODY_CENTER + (LIE_CENTER - BODY_CENTER) * knock_tilt_ + knock_height_;
    matrix       pose   = mul(stand_matrix_, matrix::translate(0.0f, -BODY_CENTER, 0.0f));
    pose                = mul(pose, matrix::rotateAxis(axis, knock_tilt_ * TILT_ANGLE * DegToRad));
    if(shake_ > 0.0f)
        pose = mul(pose, matrix::rotateAxis(float3(0.0f, 1.0f, 0.0f), sinf(held_time_ * SHAKE_SPEED) * shake_ * SHAKE_ANGLE * DegToRad));
    mdl->SetMatrix(mul(pose, matrix::translate(0.0f, center, 0.0f)));
}

void ComponentKnockback::PlayLandingDust()
{
    if(!NativeEffects::Enabled())
        return;
    static const int preset = NativeEffects::LoadPreset("landdust");
    const float3     pos    = GetOwner()->GetWorldMatrix().translate();
    NativeEffects::Play(preset, DirectX::XMFLOAT3(pos.x, (float)pos.y + LAND_DUST_RISE, pos.z), LAND_DUST_SCALE);
}

CEREAL_REGISTER_TYPE(ComponentKnockback)
CEREAL_REGISTER_POLYMORPHIC_RELATION(Component, ComponentKnockback)
