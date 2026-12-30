//---------------------------------------------------------------------------
//! @file   ComponentPickUp.cpp
//! @brief  投げ物を拾う・持つ・投げるコンポーネント
//---------------------------------------------------------------------------
#include <Game/PoyPoy_Params.h>
#include <Game/PoyPoy_PsychoEffect.h>
#include "ComponentPickUp.h"
#include "ComponentDodge.h"
#include "ComponentKnockback.h"
#include "ComponentPsycho.h"
#include <Game/PoyPoy_Throwable.h>
#include <Game/PoyPoy_Character.h>
#include <Game/PoyPoy_Ring.h>
#include <Game/PoyPoy_Sound.h>
#include <System/Component/ComponentModel.h>
#include <System/Component/ComponentCollisionCapsule.h>
#include <System/Component/ComponentCollisionSphere.h>
#include <System/Component/ComponentCollisionBox.h>
#include <System/Graphics/NativeEffects.h>
#include <System/VectorMath.h>

namespace {
constexpr float BASE_POWER = 10.0f;    //!< 溜めていられる時間・持ち上げ時間の基準になるパワー

constexpr float HOLD_HEIGHT       = 30.0f;    //!< 頭上に持つ高さ
constexpr float HOLD_ROOM         = 6.0f;     //!< 頭上に持つ高さを変えずに持てる、物の中心から下側までの大きさ
constexpr float LIFT_START_HEIGHT = 8.0f;     //!< 持ち上げ始めの高さ
constexpr float LIFT_FRONT        = 14.0f;    //!< 持ち上げ始めの前方距離
const PoyPoy::Param LIFT_TIME_RATE("PickUp", "LiftTimeRate", 0.01f);    //!< 重さ1あたりの持ち上げ時間(秒。基準パワー時)

constexpr float RELEASE_FRONT = 5.0f;     //!< 投げるときに離す位置の前方距離
constexpr float SLAM_FRONT    = 12.0f;    //!< 叩きつけるときに離す位置の前方距離
constexpr float SLAM_HEIGHT   = 20.0f;    //!< 叩きつけるときに離す高さ
const PoyPoy::Param SLAM_FORWARD("PickUp", "SlamForward", 45.0f);    //!< 叩きつけの前方速度
const PoyPoy::Param SLAM_DOWN("PickUp", "SlamDown", 60.0f);    //!< 叩きつけの下方向速度
const PoyPoy::Param SLAM_BONUS("PickUp", "SlamBonusDamage", 5.0f);    //!< 叩きつけの加算ダメージ

const PoyPoy::Param CHARGE_TIME("PickUp", "ChargeTime", 1.0f, 0.05f);    //!< 溜めきるまでの時間(秒)
const PoyPoy::Param CHARGE_KEEP("PickUp", "ChargeKeep", 1.0f);    //!< 溜めきってから自動で投げるまでの猶予(秒)
const PoyPoy::Param CHARGE_RATE_MIN("PickUp", "ChargeRateMin", 0.4f, 0.01f);    //!< すぐ離したときの初速度の倍率
const PoyPoy::Param CHARGE_RATE_MAX("PickUp", "ChargeRateMax", 2.0f, 0.01f);    //!< 溜めきったときの初速度の倍率

const PoyPoy::Param JUST_TIME("PickUp", "JustTime", 0.16f);    //!< ジャスト溜めになる時間の幅(秒。溜めきった瞬間が真ん中)
const PoyPoy::Param JUST_DAMAGE_RATE("PickUp", "JustDamageRate", 1.2f);    //!< ジャスト溜めのダメージの倍率
const float3    JUST_COLOR       = {1.0f, 0.85f, 0.2f};    //!< ジャスト溜めの間の魔法陣の色
constexpr float JUST_RING_SCALE  = 2.4f;    //!< 溜め始めの、縮んでくる輪の大きさ(魔法陣に重なった瞬間がジャスト)
constexpr float JUST_RING_ALPHA  = 0.55f;   //!< 縮んでくる輪の、一番濃いときの濃さ
constexpr float JUST_NOTICE_TIME = 0.7f;    //!< 文字を出す時間(秒)
constexpr float JUST_STAR_SCALE  = 9.0f;    //!< 投げた所から飛び散る星の広がり

constexpr float AIM_SHIFT_WAIT = 0.12f;    //!< 狙う相手を変えたあと、次に変えられるまでの時間(秒。スティックの震えで2人ぶん動かないように)
const PoyPoy::Param PSYCHO_AIM_TIME("PickUp", "PsychoAimTime", 3.0f, 0.1f);    //!< 必殺技の向きを決められる時間(秒。過ぎたら自動で放つ)
const PoyPoy::Param PSYCHO_CHARGE_TIME("Psycho_BOMBER", "ChargeTime", 1.2f, 0.05f);    //!< 力を溜める必殺技が、溜めきるまでの時間(秒)
const PoyPoy::Param PSYCHO_RATE_MIN("Psycho_BOMBER", "ChargeRateMin", 0.6f, 0.01f);    //!< すぐ離したときの初速度の倍率
const PoyPoy::Param PSYCHO_RATE_MAX("Psycho_BOMBER", "ChargeRateMax", 3.0f, 0.01f);    //!< 溜めきったときの初速度の倍率
constexpr float PSYCHO_AIM_LENGTH = 80.0f;    //!< まっすぐ飛ぶ必殺技を狙うときに、道筋を見せる長さ
constexpr float PSYCHO_AIM_HEIGHT = 12.0f;    //!< まっすぐ飛ぶ必殺技の道筋を見せる高さ(飛ぶ高さと同じ)
constexpr float PSYCHO_AIM_DROP   = 4.0f;     //!< 頭上から道筋の高さへ下ろす速さ(4なら最初の1/4で下りる)

constexpr float THROW_ANIM_TIME = 0.25f;    //!< 投げアニメーションを見せる時間(秒)
const PoyPoy::Param THROW_STUN("PickUp", "ThrowStun", 0.3f);    //!< 投げた直後の硬直(秒)

constexpr float ARMS_POSE_TIME = 1.46f;   //!< 持ち上げアニメーションの中で、両腕が一番高く挙がる時刻(秒)
constexpr float ARMS_FADE_TIME = 0.1f;    //!< 腕を挙げる・下ろすときに姿勢をつなぐ時間(秒)

//! 持っている間、持ち上げアニメーションの姿勢で固定する関節(腰から上すべて。腕だけでは肩の高さまでしか挙がらない)
const std::vector<std::string> ARMS_POSE_JOINTS = {"mixamorig:Spine"};

constexpr float CIRCLE_RADIUS    = 9.0f;     //!< 魔法陣の半径
constexpr float CIRCLE_BELOW     = 8.0f;     //!< 頂点での、持っている物の中心から魔法陣までの距離(両手の少し上に来る)
constexpr float CIRCLE_NEAR      = 5.0f;     //!< 持ち上げ始めの、持っている物の中心から魔法陣までの距離
constexpr float CIRCLE_FADE_TIME = 0.08f;    //!< 魔法陣が現れる・消える時間(秒)
constexpr float CIRCLE_SPIN      = 1.8f;     //!< 持っている間の、魔法陣の回る速さ(ラジアン/秒)
constexpr float CIRCLE_SPIN_RISE = 16.0f;    //!< 上がっている間の、魔法陣の回る速さ(ラジアン/秒)
constexpr float CIRCLE_SPIN_LIMIT  = 40.0f;  //!< 自動で投げる直前の、魔法陣の回る速さ(ラジアン/秒)
constexpr float CIRCLE_RISE_ALPHA = 0.3f;    //!< 上がっている間の、魔法陣の濃さ
constexpr float CIRCLE_SOLID_TIME = 0.35f;   //!< 頂点に着いてから不透明になるまでの時間(秒)
constexpr float CIRCLE_ANGLE_LOOP = 20.0f * 3.14159265f;    //!< 角度を0へ戻す値(逆回転する星は0.7倍で回るので、模様が飛ばない10回転ごと)
constexpr float CIRCLE_WHITE     = 0.15f;    //!< 魔法陣の色を、プレイヤーの色から白へ寄せる割合

const PoyPoy::Param GRAB_RANGE("PickUp", "GrabRange", 16.0f);    //!< ダウン中の相手キャラクターを掴める距離(横たわった体の一番近い所まで)
const PoyPoy::Param PICK_RANGE("PickUp", "PickRange", 12.0f);    //!< 投げ物を拾える距離(体の中心から、物の表面まで)
constexpr float PICK_HEIGHT    = 10.0f;    //!< 投げ物を拾える高さ(足元から、物の下側まで)
constexpr float PICK_FRONT_DOT = 0.5f;     //!< 拾える正面の範囲(内積)
constexpr float PICK_SIDE_COST = 10.0f;    //!< 正面から外れている物を、どれだけ遠い物として比べるか
const PoyPoy::Param GRAB_LIFT_TIME("PickUp", "GrabLiftTime", 0.3f, 0.01f);    //!< 相手キャラクターを持ち上げる時間(秒)
const PoyPoy::Param GRAB_SPEED("PickUp", "GrabThrowSpeed", 35.0f, 0.1f);    //!< 相手キャラクターを投げる初速度(倍率1のとき。岩などと同じ)

constexpr float TARGET_CIRCLE_RADIUS = 12.0f;    //!< 掴める相手の足元に出す魔法陣の半径
constexpr float TARGET_CIRCLE_RISE   = 0.6f;     //!< 掴める相手の足元に出す魔法陣の高さ(地面に埋もれないように浮かせる)

//! @brief 投げ物コリジョンをPLAYERとオーバーラップ設定にする(所持中は押し合いを省く。カプセル・スフィア・ボックス対応)
void SetThrowableOverlapPlayer(Object* owner)
{
    const u32 player = (u32)ComponentCollision::CollisionGroup::PLAYER;
    if(auto capsule = owner->GetComponent<ComponentCollisionCapsule>())
        capsule->SetOverlapCollisionGroup(player);
    else if(auto sphere = owner->GetComponent<ComponentCollisionSphere>())
        sphere->SetOverlapCollisionGroup(player);
    else if(auto box = owner->GetComponent<ComponentCollisionBox>())
        box->SetOverlapCollisionGroup(player);
}

//! @brief 投げ物を頭上で横向きにずらすぶんのコリジョン半幅(カプセルは高さ半分/スフィアは中心が原点なので真上のままでよい/ボックスはX方向サイズ)
float ThrowableHalfSpread(Object* owner)
{
    if(auto capsule = owner->GetComponent<ComponentCollisionCapsule>())
        return capsule->GetHeight() * 0.5f;
    if(owner->GetComponent<ComponentCollisionSphere>())
        return 0.0f;
    if(auto box = owner->GetComponent<ComponentCollisionBox>())
        return box->GetSize().x;
    return 0.0f;
}

//! @brief 横向きに持った投げ物の、中心から下面までの距離(地面に着く高さを求める用)
float ThrowableBottom(Object* owner)
{
    if(auto capsule = owner->GetComponent<ComponentCollisionCapsule>())
        return capsule->GetRadius();
    if(auto sphere = owner->GetComponent<ComponentCollisionSphere>())
        return sphere->GetRadius() * owner->GetScaleAxisXYZ().y;
    if(auto box = owner->GetComponent<ComponentCollisionBox>())
        return box->GetSize().z * owner->GetScaleAxisXYZ().z;    // 持っている間はZ軸が上下を向く
    return 0.0f;
}

//! @brief 頭上に持つ高さの取得(大きい物は、下側が頭にめり込まないよう高くする)
//! @param owner 投げ物(相手キャラクターを持っているときは nullptr)
float GetHoldHeight(Object* owner)
{
    return HOLD_HEIGHT + (owner ? (std::max)(ThrowableBottom(owner) - HOLD_ROOM, 0.0f) : 0.0f);
}

//! @brief まだ場に存在している投げ物か
bool IsExisting(const ComponentThrowablePtr& throwable)
{
    if(!throwable || throwable->GetStatus(Component::StatusBit::Exited))
        return false;
    auto owner = throwable->GetOwnerPtr();
    return owner && owner->GetStatus(Object::StatusBit::Alive);
}

//! @brief 溜め具合を初速度の倍率に直す
//! @param charge 溜め具合(0.0f～1.0f)
float ToSpeedRate(float charge)
{
    return CHARGE_RATE_MIN + (CHARGE_RATE_MAX - CHARGE_RATE_MIN) * charge;
}

//! @brief 必殺技の溜め具合を初速度の倍率に直す
//! @param charge 溜め具合(0.0f～1.0f)
float ToPsychoSpeedRate(float charge)
{
    return PSYCHO_RATE_MIN + (PSYCHO_RATE_MAX - PSYCHO_RATE_MIN) * charge;
}
}    // namespace

ComponentThrowablePtr ComponentPickUp::GetHeld() const
{
    auto throwable = held_.lock();
    return IsExisting(throwable) && throwable->IsHeld() ? throwable : nullptr;
}

ComponentKnockbackPtr ComponentPickUp::GetHeldCharacter() const
{
    auto character = held_character_.lock();
    return character && character->IsHeldBy(GetOwner()) ? character : nullptr;
}

void ComponentPickUp::FindTarget()
{
    target_.reset();
    target_character_.reset();

    const float3 pos     = GetOwner()->GetWorldMatrix().translate();
    const float3 forward = GetForward();
    float        best    = FLT_MAX;

    // 正面から外れている物ほど遠い物として比べ、向いているほうの物を選ぶ。届かない物は選ばない
    auto is_better = [&](float3 to, float radius, float range) {
        to.y                = 0.0f;
        const float len     = (float)length(to);
        const float reach   = (std::max)(len - radius, 0.0f);    // 表面までの距離
        const float facing  = len > 0.001f ? (float)dot(to, forward) / len : 1.0f;
        const float score   = reach + PICK_SIDE_COST * (1.0f - facing);
        if(reach > range || facing < PICK_FRONT_DOT || score >= best)
            return false;
        best = score;
        return true;
    };

    for(const auto& item : Scene::Object::GetArray<PoyPoy::Throwable>()) {
        auto throwable = item->GetComponent<ComponentThrowable>();
        if(!item->IsLiftable() || !IsExisting(throwable) || !throwable->CanPickUp())
            continue;

        // 長い物は、体に一番近い所で調べる。まだ高い所にある物は届かない
        const auto   foot  = item->GetFootprint();
        const float3 axis  = foot.end - foot.start;
        const float  size  = (float)dot(axis, axis);
        const float  along = size > 0.0f ? std::clamp((float)dot(pos - foot.start, axis) / size, 0.0f, 1.0f) : 0.0f;
        const float3 to    = foot.start + axis * along - pos;
        if((float)to.y - foot.radius <= PICK_HEIGHT && is_better(to, foot.radius, PICK_RANGE))
            target_ = throwable;
    }

    for(const auto& character : Scene::Object::GetArray<PoyPoy::Character>()) {
        auto knock = character->GetComponent<ComponentKnockback>();
        if(character.get() == GetOwner() || !knock || !knock->IsDown())
            continue;

        // 横たわっているので、頭や足のほうからでも掴めるように、体の一番近い所までの距離で調べる
        if(is_better(knock->GetClosestPoint(pos) - pos, 0.0f, GRAB_RANGE)) {
            target_character_ = knock;
            target_.reset();
        }
    }
}

bool ComponentPickUp::IsCarrying() const
{
    return state_ == PickUpState::PickingUp || state_ == PickUpState::Holding || state_ == PickUpState::Charging ||
           state_ == PickUpState::PsychoAim;
}

float ComponentPickUp::GetChargeRate() const
{
    return std::clamp(charge_time_ / CHARGE_TIME, 0.0f, 1.0f);
}

bool ComponentPickUp::IsJustTiming() const
{
    return state_ == PickUpState::Charging && fabsf(charge_time_ - CHARGE_TIME) <= JUST_TIME * 0.5f;
}

float ComponentPickUp::GetJustNotice() const
{
    return just_left_ / JUST_NOTICE_TIME;
}

float ComponentPickUp::GetChargeSpeedRate() const
{
    return ToSpeedRate(GetChargeRate());
}

float ComponentPickUp::GetRange(float speed_rate) const
{
    auto        throwable = GetHeld();
    const float hold      = GetHoldHeight(throwable ? throwable->GetOwner() : nullptr);

    // 水平に投げるので、離す高さから下面が地面に着くまでの時間ぶん進んだ所に落ちる
    float time  = ComponentKnockback::GetFallTime(hold);
    float speed = GRAB_SPEED;
    if(throwable) {
        const float drop    = (std::max)(hold - ThrowableBottom(throwable->GetOwner()), 0.0f);
        const float gravity = throwable->GetGravityAccel();
        time                = gravity > 0.0f ? sqrtf(2.0f * drop / gravity) : 0.0f;
        speed               = throwable->GetThrowSpeed();
    }
    return RELEASE_FRONT + speed * speed_rate * time;
}

float ComponentPickUp::GetThrowRange(float charge) const
{
    return GetRange(ToSpeedRate(charge));
}

float ComponentPickUp::GetPsychoRange(float charge) const
{
    return GetRange(ToPsychoSpeedRate(charge));
}

float ComponentPickUp::GetPsychoChargeRate() const
{
    return std::clamp(psycho_time_ / PSYCHO_CHARGE_TIME, 0.0f, 1.0f);
}

bool ComponentPickUp::IsAimLanding() const
{
    auto psycho = state_ == PickUpState::PsychoAim ? GetOwner()->GetComponent<ComponentPsycho>() : nullptr;
    return !psycho || !psycho->IsStraight();
}

std::shared_ptr<PoyPoy::Character> ComponentPickUp::GetAimTarget() const
{
    auto psycho = state_ == PickUpState::PsychoAim && GetHeld() ? GetOwner()->GetComponent<ComponentPsycho>() : nullptr;
    if(!psycho || !psycho->IsHoming())
        return nullptr;
    return aim_target_.lock();
}

void ComponentPickUp::ShiftAimTarget(int step)
{
    auto target = GetAimTarget();
    if(!target || shift_wait_ > 0.0f)
        return;
    PoyPoy::Sound::Play(PoyPoy::Sound::SE::Cursor);
    shift_wait_ = AIM_SHIFT_WAIT;
    aim_target_ = ComponentPsycho::FindNext(target, step, GetOwner());
}

void ComponentPickUp::UpdateAimTarget()
{
    // 構えたときは向いている方向の人、狙っていた人がダウンしたときは一番近い人にする
    const float3 pos    = GetOwner()->GetWorldMatrix().translate();
    auto         target = aim_target_.lock();
    if(!target)
        aim_target_ = ComponentPsycho::FindTarget(pos, GetForward(), GetOwner());
    else if(!ComponentPsycho::CanAimAt(*target))
        aim_target_ = ComponentPsycho::FindNearest(pos, GetOwner());
}

bool ComponentPickUp::GetAimPoint(float3* point, float rate) const
{
    auto throwable = GetHeld();
    if((state_ != PickUpState::Charging && state_ != PickUpState::PsychoAim) || (!throwable && !GetHeldCharacter()))
        return false;

    const float hold = GetHoldHeight(throwable ? throwable->GetOwner() : nullptr);

    // まっすぐ飛ぶ必殺技は落下地点が無いので、飛んでいく方向を決まった長さで見せる(壁では同じ速さで跳ね返る)
    if(throwable && !IsAimLanding()) {
        const float3 from = GetOwner()->GetWorldMatrix().translate();
        const float3 to   = from + GetForward() * (RELEASE_FRONT + PSYCHO_AIM_LENGTH * rate);
        const float  drop = (std::min)(rate * PSYCHO_AIM_DROP, 1.0f);
        *point = PoyPoy::Ring::PredictBounce(throwable->GetOwner(), from, to, true) +
                 float3(0.0f, hold + (PSYCHO_AIM_HEIGHT - hold) * drop, 0.0f);
        return true;
    }

    const float range   = RELEASE_FRONT + (GetRange(state_ == PickUpState::Charging ? GetChargeSpeedRate() : ToPsychoSpeedRate(GetPsychoChargeRate())) - RELEASE_FRONT) * rate;
    const float height  = hold * (1.0f - rate * rate);    // 落ちる距離は時間の2乗に比例する
    const float3 start  = GetOwner()->GetWorldMatrix().translate();
    const float3 end    = start + GetForward() * range;

    // 外周の壁に届くときは、投げ物は跳ね返ったあと、相手キャラクターは壁に沿って滑ったあとの場所にする
    *point = (throwable ? PoyPoy::Ring::PredictBounce(throwable->GetOwner(), start, end) : PoyPoy::Ring::PredictSlide(start, end)) + float3(0.0f, height, 0.0f);
    return true;
}

float3 ComponentPickUp::GetForward() const
{
    float3 dir{0.0f, 0.0f, 0.0f};
    if(auto mdl = GetOwner()->GetComponent<ComponentModel>()) {
        dir   = -mdl->GetWorldVectorAxisZ();
        dir.y = 0.0f;
    }
    if((float)length(dir) <= 0.001f)
        return {0.0f, 0.0f, -1.0f};
    return normalize(dir);
}

void ComponentPickUp::RecoverPsycho()
{
    if(auto psycho = GetOwner()->GetComponent<ComponentPsycho>())
        psycho->RecoverByAction();
}

bool ComponentPickUp::TakeThrowable(const ComponentThrowablePtr& throwable)
{
    if(!IsExisting(throwable) || !throwable->CanPickUp())
        return false;

    held_ = throwable;
    SetThrowableOverlapPlayer(throwable->GetOwner());

    float power = BASE_POWER;
    if(auto character = std::dynamic_pointer_cast<PoyPoy::Character>(GetOwnerPtr()))
        power = character->GetPower();
    if(power <= 0.0f)
        power = BASE_POWER;

    // 溜めていられる時間の上限を決める(投げ物側の lift_time。-1は無制限。パワーが高いほど長い)。溜めるまでは、いつまでも持っていられる
    // 持ち上げにかかる時間は重いほど長く、パワーが高いほど短い
    hold_limit_ = -1.0f;
    lift_time_  = 0.0f;
    if(auto object = std::dynamic_pointer_cast<PoyPoy::Throwable>(throwable->GetOwnerPtr())) {
        if(object->GetLiftTime() >= 0.0f)
            hold_limit_ = object->GetLiftTime() * power / BASE_POWER;
        lift_time_ = object->GetWeight() * LIFT_TIME_RATE * BASE_POWER / power;
    }
    lift_left_ = lift_time_;

    throwable->PickUp();
    RecoverPsycho();
    PoyPoy::Sound::Play(PoyPoy::Sound::SE::PickUp);
    return true;
}

void ComponentPickUp::ShowTarget()
{
    // ダウン中の相手は、足元に魔法陣を出して知らせる
    if(auto down = target_character_.lock()) {
        target_angle_ = fmodf(target_angle_ + CIRCLE_SPIN * GetDeltaTime(), CIRCLE_ANGLE_LOOP);

        const float3 pos = down->GetOwner()->GetWorldMatrix().translate();
        CircleLook   circle;
        circle.center = DirectX::XMFLOAT3(pos.x, (float)pos.y + TARGET_CIRCLE_RISE, pos.z);
        circle.radius = TARGET_CIRCLE_RADIUS;
        circle.color  = DirectX::XMFLOAT3(highlight_color_.x, highlight_color_.y, highlight_color_.z);
        circle.angle  = target_angle_;
        NativeEffects::DrawCircle(circle);
        return;
    }

    auto throwable = target_.lock();
    if(auto object = throwable ? std::dynamic_pointer_cast<PoyPoy::Throwable>(throwable->GetOwnerPtr()) : nullptr)
        object->Highlight(highlight_color_);
}

void ComponentPickUp::UpdateArms()
{
    const bool carrying = IsCarrying();
    auto       mdl      = GetOwner()->GetComponent<ComponentModel>();
    if(carrying == arms_raised_ || !mdl)
        return;

    arms_raised_ = carrying;
    if(carrying)
        mdl->HoldPose("PickUp", ARMS_POSE_TIME, ARMS_POSE_JOINTS, (std::max)(lift_left_, ARMS_FADE_TIME));
    else
        mdl->ReleasePose(ARMS_FADE_TIME);
}

void ComponentPickUp::UpdateMagic(bool carrying)
{
    const float dt   = GetDeltaTime();
    const float step = dt / CIRCLE_FADE_TIME;
    circle_rate_     = std::clamp(circle_rate_ + (carrying ? step : -step), 0.0f, 1.0f);

    // 上がっている間は半透明で速く回り、頂点に着いたら回転を落ち着かせながら不透明にする
    if(state_ == PickUpState::PickingUp || circle_rate_ <= 0.0f)
        circle_solid_ = 0.0f;
    else if(carrying)
        circle_solid_ = (std::min)(circle_solid_ + dt / CIRCLE_SOLID_TIME, 1.0f);
    float spin = CIRCLE_SPIN_RISE + (CIRCLE_SPIN - CIRCLE_SPIN_RISE) * circle_solid_;
    // 溜め始めから自動で投げるまで、指数関数で速くする(同じ時間ごとに同じ倍率で上がる)
    if(state_ == PickUpState::Charging) {
        const float rate = std::clamp(charge_time_ / (CHARGE_TIME + CHARGE_KEEP), 0.0f, 1.0f);
        spin *= powf(CIRCLE_SPIN_LIMIT / spin, rate);
    }
    else if(state_ == PickUpState::PsychoAim) {
        spin = CIRCLE_SPIN_RISE;
    }
    circle_angle_    = fmodf(circle_angle_ + spin * dt, CIRCLE_ANGLE_LOOP);

    const DirectX::XMFLOAT3 pos(circle_pos_.x, circle_pos_.y, circle_pos_.z);
    const DirectX::XMFLOAT3 normal(circle_normal_.x, circle_normal_.y, circle_normal_.z);
    if(!carrying) {
        NativeEffects::Stop(dust_);
        dust_ = -1;
    }
    else {
        // シーンが切り替わると再生中のエフェクトは全部消えるので、消えていたら出し直す
        if(!NativeEffects::IsPlaying(dust_)) {
            static const int preset = NativeEffects::LoadPreset("magicdust");
            dust_                   = NativeEffects::Play(preset, pos, CIRCLE_RADIUS);
        }
        NativeEffects::SetPosition(dust_, pos);
        NativeEffects::SetAxis(dust_, normal);    // 粉は魔法陣から物のほうへ飛ばす
    }

    if(circle_rate_ <= 0.0f)
        return;
    // 必殺技を構えている間は、出る技が分かるように技の色にする
    auto         psycho = state_ == PickUpState::PsychoAim ? GetOwner()->GetComponent<ComponentPsycho>() : nullptr;
    const float3 base   = psycho ? ComponentPsycho::GetTypeColor(psycho->GetType()) : IsJustTiming() ? JUST_COLOR : highlight_color_;
    const float3 color  = base + (float3(1.0f, 1.0f, 1.0f) - base) * CIRCLE_WHITE;
    CircleLook   circle;
    circle.center  = pos;
    circle.radius  = CIRCLE_RADIUS * circle_rate_;
    circle.color   = DirectX::XMFLOAT3(color.x, color.y, color.z);
    circle.opacity = circle_rate_ * (CIRCLE_RISE_ALPHA + (1.0f - CIRCLE_RISE_ALPHA) * circle_solid_);
    circle.angle   = circle_angle_;
    circle.normal  = normal;
    circle.side    = DirectX::XMFLOAT3(circle_side_.x, circle_side_.y, circle_side_.z);
    NativeEffects::DrawCircle(circle);

    // 外から輪が縮んできて、魔法陣に重なった瞬間に離すとジャスト溜めになる
    if(state_ == PickUpState::Charging && charge_time_ < CHARGE_TIME) {
        const float rate = GetChargeRate();
        circle.radius   *= JUST_RING_SCALE + (1.0f - JUST_RING_SCALE) * rate;
        circle.opacity   = JUST_RING_ALPHA * rate;
        circle.color     = DirectX::XMFLOAT3(JUST_COLOR.x, JUST_COLOR.y, JUST_COLOR.z);
        circle.angle     = 0.0f;
        NativeEffects::DrawCircle(circle);
    }
}

void ComponentPickUp::ExecutePickUp(const ComponentThrowablePtr& throwable)
{
    if(!TakeThrowable(throwable))
        return;
    lift_left_ = 0.0f;
    state_     = PickUpState::Holding;
}

void ComponentPickUp::ExecuteThrow(ThrowKind kind, float speed_rate, float damage_rate)
{
    if(GetHeldCharacter()) {
        ThrowCharacter(kind, speed_rate, damage_rate);
        return;
    }

    auto throwable = GetHeld();
    if(!throwable)
        return;
    auto throwable_owner = throwable->GetOwner();
    // プレイヤーカプセルは見えないため、投げ物と物理的に押し合うと何も無いところで跳ねる。
    // 接触しても押し合わないようにPLAYERとはオーバーラップのままにする(当たり検出はプレイヤーの球側が担当)
    SetThrowableOverlapPlayer(throwable_owner);

    const float3 dir = GetForward();

    // 離脱直後に自分のカプセル顶部へめり込まないよう、投げる方向へずらして解き放つ
    const bool  slam   = kind == ThrowKind::Slam;
    const float height = slam ? SLAM_HEIGHT : GetHoldHeight(throwable_owner);
    const float front  = slam ? SLAM_FRONT : RELEASE_FRONT;
    float3      side   = cross(float3(0.0f, 1.0f, 0.0f), dir);
    throwable_owner->SetTranslate(GetOwner()->GetWorldMatrix().translate() + float3(0.0f, height, 0.0f) + dir * front -
                                  side * ThrowableHalfSpread(throwable_owner));

    // 誰が投げたか覚えておく(着弾効果で投げ主を攻撃しない・得点を投げ主に付けるための識別用)
    throwable->SetThrower(GetOwnerPtr());
    throwable->Throw(dir, speed_rate);
    throwable->SetDamageRate(damage_rate);

    if(slam) {
        throwable->SetVelocity(dir * SLAM_FORWARD.Get() + float3(0.0f, -SLAM_DOWN, 0.0f));
        throwable->SetBonusDamage(SLAM_BONUS);
    }

    FinishThrow();
}

void ComponentPickUp::StartPsychoAim(int release_key)
{
    // エネルギーが足りないときは何も起きない(持ったまま)。必殺技は投げ物だけで、相手キャラクターには使えない
    auto psycho = GetHeld() ? GetOwner()->GetComponent<ComponentPsycho>() : nullptr;
    if(!psycho || !psycho->CanUse())
        return;
    psycho_release_key_ = release_key;
    psycho_time_        = 0.0f;
    shift_wait_         = 0.0f;
    aim_target_.reset();
    UpdateAimTarget();
    state_ = PickUpState::PsychoAim;
}

void ComponentPickUp::FirePsycho()
{
    auto throwable = GetHeld();
    auto psycho    = GetOwner()->GetComponent<ComponentPsycho>();
    if(!throwable || !psycho || !psycho->CanUse()) {
        state_ = PickUpState::Holding;
        return;
    }
    // 投げたぶんの回復のあとに消費して、必殺技で投げたときはエネルギーが溜まらないようにする
    // (放てるのは満タンのときだけなので、回復しても増えない)
    const auto target = GetAimTarget();    // 投げると狙い終わるので、先に取っておく
    ExecuteThrow(ThrowKind::Normal, psycho->IsCharged() ? ToPsychoSpeedRate(GetPsychoChargeRate()) : 1.0f);
    psycho->Consume();
    psycho->Launch(throwable, target);
    PoyPoy::Sound::Play(PoyPoy::Sound::SE::Psycho);
    PoyPoy::PsychoEffect::SpawnLaunch(psycho->GetType(), GetOwner()->GetWorldMatrix().translate());
}

void ComponentPickUp::FinishThrow()
{
    held_.reset();
    held_character_.reset();
    state_      = PickUpState::Throwing;
    stun_left_  = THROW_STUN;
    throw_left_ = (std::max)(THROW_ANIM_TIME, stun_left_);
    RecoverPsycho();
    PoyPoy::Sound::Play(PoyPoy::Sound::SE::Throw);
}

void ComponentPickUp::DropHeld()
{
    if(auto throwable = GetHeld())
        throwable->Drop();
    if(auto character = GetHeldCharacter())
        character->EscapeHeld();
    held_.reset();
    held_character_.reset();
    state_ = PickUpState::None;
}

bool ComponentPickUp::TakeCharacter(const ComponentKnockbackPtr& character)
{
    if(!character || !character->StartHeld(GetOwnerPtr()))
        return false;

    held_character_ = character;
    hold_limit_     = -1.0f;    // 持っていられる時間は、持たれている側が決める
    lift_time_      = GRAB_LIFT_TIME;
    lift_left_      = lift_time_;

    grab_offset_   = character->GetOwner()->GetWorldMatrix().translate() - GetOwner()->GetWorldMatrix().translate();
    grab_offset_.y = 0.0f;
    grab_side_     = (float)dot(character->GetKnockDirection(), cross(float3(0.0f, 1.0f, 0.0f), GetForward())) >= 0.0f ? 1.0f : -1.0f;
    RecoverPsycho();
    PoyPoy::Sound::Play(PoyPoy::Sound::SE::PickUp);
    return true;
}

void ComponentPickUp::ThrowCharacter(ThrowKind kind, float speed_rate, float damage_rate)
{
    auto character = GetHeldCharacter();
    if(!character)
        return;

    const bool   slam = kind == ThrowKind::Slam;
    const float3 dir  = GetForward();

    const float3 pos      = GetOwner()->GetWorldMatrix().translate() + dir * (slam ? SLAM_FRONT : RELEASE_FRONT);
    const float3 velocity = slam ? dir * SLAM_FORWARD.Get() + float3(0.0f, -SLAM_DOWN, 0.0f) : dir * (GRAB_SPEED * speed_rate);
    character->ThrowHeld(pos, slam ? SLAM_HEIGHT : HOLD_HEIGHT, velocity, damage_rate);
    FinishThrow();
}

void ComponentPickUp::Update()
{
    __super::Update();

    const float dt = GetDeltaTime();
    just_left_     = (std::max)(just_left_ - dt, 0.0f);
    stun_left_     = (std::max)(stun_left_ - dt, 0.0f);

    // 吹き飛ばされたら持っている物を落とす
    auto       knock    = GetOwner()->GetComponent<ComponentKnockback>();
    const bool knocking = knock && knock->IsKnockingBack();

    if(IsCarrying()) {
        // 手の中で壊れた・爆発した物や、抜け出した相手は持っていない扱いに戻す
        if(knocking || (!GetHeld() && !GetHeldCharacter()))
            DropHeld();
    }

    // 今拾える物を1つに決める。拾うのも光らせるのもこれを使うので、光っている物が必ず拾える
    auto dodge       = GetOwner()->GetComponent<ComponentDodge>();
    auto can_pick_up = [&] { return !knocking && !IsStunned() && !(dodge && dodge->IsDodging()) && (state_ == PickUpState::None || state_ == PickUpState::Throwing); };
    if(can_pick_up()) {
        FindTarget();
    }
    else {
        target_.reset();
        target_character_.reset();
    }

    switch(state_) {
    case PickUpState::Throwing:
        throw_left_ -= dt;
        if(throw_left_ <= 0.0f)
            state_ = PickUpState::None;
        [[fallthrough]];
    case PickUpState::None:
        if(can_pick_up() && Input::IsKeyDown(key_action_)) {
            if(TakeCharacter(target_character_.lock()) || TakeThrowable(target_.lock()))
                state_ = PickUpState::PickingUp;
        }
        break;
    case PickUpState::PickingUp:
        lift_left_ -= dt;
        if(lift_left_ <= 0.0f)
            state_ = PickUpState::Holding;
        break;
    case PickUpState::Holding:
        if(Input::IsKeyDown(key_action_)) {
            charge_time_ = 0.0f;
            hold_time_   = hold_limit_;
            state_       = PickUpState::Charging;
        }
        else if(Input::IsKeyDown(key_slam_)) {
            ExecuteThrow(ThrowKind::Slam);
        }
        else if(Input::IsKeyDown(key_psycho_)) {
            StartPsychoAim();
        }
        break;
    case PickUpState::Charging: {
        charge_time_ += dt;
        if(charge_time_ >= CHARGE_TIME && charge_time_ - dt < CHARGE_TIME)
            PoyPoy::Sound::Play(PoyPoy::Sound::SE::Charge);
        if(hold_time_ >= 0.0f)
            hold_time_ = (std::max)(hold_time_ - dt, 0.0f);

        // キーを離すか、溜めきって猶予が過ぎるか、溜めていられる時間の上限が来たら、溜めたぶんの強さで投げる
        const bool released = !Input::IsKey(key_action_);
        if(released && IsJustTiming()) {
            // 溜めきった瞬間に離せたら、威力を上げて、うまくいったことを星と文字と音で知らせる
            static const int stars = NativeEffects::LoadPreset("hitstars");
            NativeEffects::Play(stars, DirectX::XMFLOAT3(circle_pos_.x, circle_pos_.y, circle_pos_.z), JUST_STAR_SCALE);
            PoyPoy::Sound::Play(PoyPoy::Sound::SE::Just);
            just_left_ = JUST_NOTICE_TIME;
            ExecuteThrow(ThrowKind::Normal, GetChargeSpeedRate(), JUST_DAMAGE_RATE);
        }
        else if(released || charge_time_ >= CHARGE_TIME + CHARGE_KEEP || hold_time_ == 0.0f) {
            ExecuteThrow(ThrowKind::Normal, GetChargeSpeedRate());
        }
        break;
    }
    case PickUpState::PsychoAim: {
        psycho_time_ += dt;
        shift_wait_   = (std::max)(shift_wait_ - dt, 0.0f);
        UpdateAimTarget();

        // 力を溜める必殺技は、キーを離したときに放つ(溜めきっても、自動では放たない)
        auto       psycho  = GetOwner()->GetComponent<ComponentPsycho>();
        const bool charged = psycho && psycho->IsCharged();
        if(psycho)
            PoyPoy::PsychoEffect::DrawAura(psycho->GetType(), GetOwner()->GetWorldMatrix().translate(), psycho_time_);
        if(charged || psycho_release_key_ != 0) {
            if(charged && psycho_time_ >= PSYCHO_CHARGE_TIME && psycho_time_ - dt < PSYCHO_CHARGE_TIME)
                PoyPoy::Sound::Play(PoyPoy::Sound::SE::Charge);
            if(!Input::IsKey(psycho_release_key_ != 0 ? psycho_release_key_ : key_psycho_))
                FirePsycho();
            break;
        }

        // もう一度押すか、時間が来たら、向いている方向へ放つ
        if(Input::IsKeyDown(key_psycho_) || Input::IsKeyDown(key_action_) || psycho_time_ >= PSYCHO_AIM_TIME)
            FirePsycho();
        break;
    }
    }

    if(can_pick_up())
        ShowTarget();

    UpdateArms();
}

void ComponentPickUp::LateUpdate()
{
    __super::LateUpdate();

    auto throwable = IsCarrying() ? GetHeld() : nullptr;
    auto character = IsCarrying() ? GetHeldCharacter() : nullptr;
    if(!throwable && !character) {
        UpdateMagic(false);
        return;
    }

    // 投げ物の長い軸(オーナーのY軸)を正面に対して左右横向きに向き合わせる
    float3 forward = GetForward();
    float3 side    = normalize(cross(float3(0.0f, 1.0f, 0.0f), forward));

    // 体の前から頭上へ、弧を描いて持ち上げる(持ち上げ終われば頭上のまま)
    float rate = 1.0f;
    if(state_ == PickUpState::PickingUp && lift_time_ > 0.0f)
        rate = 1.0f - std::clamp(lift_left_ / lift_time_, 0.0f, 1.0f);
    rate              = rate * rate;                           // 出だしをゆっくりにして、立った魔法陣を見せる
    const float angle = rate * 90.0f * DegToRad;               // 正面が0度、真上が90度
    const float rise  = sinf(angle);
    const float front = rate < 1.0f ? cosf(angle) : 0.0f;
    float3 offset     = forward * (LIFT_FRONT * front);
    offset.y          = LIFT_START_HEIGHT + (GetHoldHeight(throwable ? throwable->GetOwner() : nullptr) - LIFT_START_HEIGHT) * rise;

    // 魔法陣は手と物の間で物のほうを向く。出だしは地面に垂直に立ち、物が頭上へ来ると水平になる
    circle_normal_ = forward * front + float3(0.0f, rise, 0.0f);
    circle_side_   = side;
    circle_pos_    = GetOwner()->GetWorldMatrix().translate() + offset -
                  circle_normal_ * (CIRCLE_NEAR + (CIRCLE_BELOW - CIRCLE_NEAR) * rate);
    UpdateMagic(true);

    // 相手キャラクターは倒れていた場所から滑らかに引き寄せ、横向きに寝かせて持つ
    if(character) {
        float3 pos = offset + (grab_offset_ - forward * LIFT_FRONT) * (1.0f - rate);
        pos.y      = 0.0f;
        character->SetHeldPose(GetOwner()->GetWorldMatrix().translate() + pos, offset.y, side * grab_side_, forward);
        return;
    }

    // コリジョンの中心が持つ位置に来るよう、原点を形状の半幅ぶん逆方向へ寄せる
    auto throwable_owner = throwable->GetOwner();
    throwable_owner->SetVectorAxisX(forward);
    throwable_owner->SetVectorAxisY(side);
    throwable_owner->SetVectorAxisZ(cross(forward, side));
    offset -= side * ThrowableHalfSpread(throwable_owner);
    throwable_owner->SetTranslate(GetOwner()->GetWorldMatrix().translate() + offset);
}

void ComponentPickUp::Exit()
{
    // 持ち主が倒れたら持っていた物を空中に残さず落とす
    DropHeld();
    NativeEffects::Stop(dust_);
    dust_ = -1;

    __super::Exit();
}

void ComponentPickUp::GUI()
{
    __super::GUI();

    // GUI内に出現させる
    ImGui::Begin(GetOwner()->GetName().data());
    {
        ImGui::Separator();
        if(ImGui::TreeNode("Pick Up")) {
            // 有効/無効
            bool enable = GetStatus(StatusBit::Enable);
            if(ImGui::Checkbox(u8"有効", &enable))
                SetStatus(StatusBit::Enable, enable);

            ImGui::Text("State: %d", (int)state_);
            if(state_ == PickUpState::Charging && hold_time_ >= 0.0f)
                ImGui::Text("HoldLeft: %.1f", hold_time_);

            // GUI上でオーナーから自分を削除します
            if(ImGui::Button(u8"削除"))
                GetOwner()->RemoveComponent(shared_from_this());

            ImGui::TreePop();
        }
    }
    ImGui::End();
}

CEREAL_REGISTER_TYPE(ComponentPickUp)
CEREAL_REGISTER_POLYMORPHIC_RELATION(Component, ComponentPickUp)
