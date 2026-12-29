//---------------------------------------------------------------------------
//! @file   ComponentPsycho.cpp
//! @brief  必殺技(サイコ・グローブ)コンポーネント
//---------------------------------------------------------------------------
#include <Game/PoyPoy_Params.h>
#include <Game/PoyPoy_Sound.h>
#include "ComponentPsycho.h"
#include "ComponentKnockback.h"
#include <Game/PoyPoy_Bomb.h>
#include <Game/PoyPoy_Character.h>
#include <Game/PoyPoy_Ring.h>
#include <Game/PoyPoy_Throwable.h>
#include <System/Component/ComponentEffect.h>
#include <System/Graphics/NativeEffects.h>
#include <System/VectorMath.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <vector>

namespace {
//! 必殺技の性能
struct PsychoSpec
{
    const char* name;           //!< 表示名
    const char* help;           //!< 選択画面に出す短い説明(漢字を増やしたら、ImGui.cpp の g_hud_kanji にも足す)
    float       cost;           //!< 消費エネルギー
    float       speed;          //!< 水平方向の速さ
    float       turn_rate;      //!< 1秒あたりに曲がれる角度(度。0で直進)
    float       life;           //!< 効果時間(秒)
    float       bonus_damage;   //!< 直撃ダメージへの加算量
    float       height_rate;    //!< 飛ぶ高さを合わせる速さ(毎秒の割合。0で合わせない)
};

//! 性能表(並びは PsychoType と同じ)
constexpr PsychoSpec PSYCHO_SPECS[] = {
    {"THUNDER", u8"まっすぐ速く飛ぶ", 40.0f, 140.0f,   0.0f, 1.5f,  5.0f, 10.0f},
    { "BOMBER", u8"着弾で大爆発", 60.0f,  50.0f,   0.0f, 4.0f,  0.0f,  0.0f},
    { "CHASER", u8"近い相手を追う", 55.0f,  65.0f, 200.0f, 3.0f,  5.0f,  4.0f},
    { "METEOR", u8"真上から落ちる", 50.0f, 160.0f,   0.0f, 4.0f,  0.0f,  0.0f},
};
static_assert(std::size(PSYCHO_SPECS) == static_cast<size_t>(PsychoType::Max));

constexpr float MIN_MAX_ENERGY   = 1.0f;     //!< エネルギー最大値の下限(消費を0にしてもゲージの割合を計算できるように)
constexpr float FLY_HEIGHT       = 12.0f;    //!< サンダー・チェイサーが飛ぶ高さ(地面から)
constexpr float METEOR_HEIGHT    = 80.0f;    //!< メテオが昇る高さ
constexpr float METEOR_RISE_RATE = 9.0f;     //!< メテオが昇る高さへ近づく速さ(毎秒の割合)
constexpr float METEOR_MOVE_RATE = 12.0f;    //!< メテオが相手の真上へ近づく速さ(毎秒の割合。上限は Speed)
constexpr float METEOR_NO_TARGET = 60.0f;    //!< 狙える相手がいないときに落とす場所までの距離
constexpr float TARGET_FAR_COST  = 0.005f;   //!< 遠い相手を選びにくくする割合(向きの内積から、距離1あたりに引く)
constexpr float METEOR_INSIDE    = 0.9f;     //!< 落とす場所を、外周の壁の半径の何割までにするか
constexpr float MARK_HEIGHT      = 0.6f;     //!< 落ちる場所の印の高さ(地面から)
constexpr float MARK_SPIN        = 3.0f;     //!< 落ちる場所の印が回る速さ(ラジアン/秒)
const PoyPoy::Param START_RATE("Psycho", "StartRate", 0.0f, 0.0f, 1.0f);    //!< 試合開始時のエネルギー(ゲージの最大値に対する割合)
const PoyPoy::Param METEOR_RISE("Psycho_METEOR", "RiseTime", 0.35f, 0.0f);    //!< メテオが昇る時間(秒)
const PoyPoy::Param METEOR_TRACK("Psycho_METEOR", "TrackTime", 0.75f, 0.0f);    //!< メテオが相手を真上で追う時間(秒)
const PoyPoy::Param METEOR_FALL("Psycho_METEOR", "FallSpeed", 160.0f, 1.0f);    //!< メテオが落ちる速さ
const PoyPoy::Param METEOR_DAMAGE("Psycho_METEOR", "BlastDamage", 25.0f);    //!< メテオの爆風ダメージ
const PoyPoy::Param METEOR_KNOCKBACK("Psycho_METEOR", "BlastKnockback", 1.5f);    //!< メテオのノックバック倍率
const PoyPoy::Param BLAST_RADIUS("Psycho_BOMBER", "BlastRadius", 35.0f, 0.1f);    //!< ボンバーの爆風半径
const PoyPoy::Param BLAST_DAMAGE("Psycho_BOMBER", "BlastDamage", 20.0f);    //!< ボンバーの爆風ダメージ
const PoyPoy::Param BLAST_KNOCKBACK("Psycho_BOMBER", "BlastKnockback", 2.0f);    //!< ボンバーのノックバック倍率
constexpr float TRAIL_INTERVAL   = 0.08f;    //!< 軌跡エフェクトの間隔(秒)
constexpr float TRAIL_SCALE      = 1.0f;     //!< 軌跡エフェクトの大きさ

//! 種類ごとの軌跡(並びは PsychoType と同じ)
constexpr const char* TRAIL_PRESETS[] = {"psythunder", "psybomber", "psychaser", "psymeteor"};
static_assert(std::size(TRAIL_PRESETS) == static_cast<size_t>(PsychoType::Max));

//! 種類ごとの色(並びは PsychoType と同じ)
const float3 TYPE_COLORS[] = {
    {1.0f, 0.85f, 0.15f},    // サンダー
    {1.0f, 0.35f, 0.05f},    // ボンバー
    {1.0f, 0.20f, 0.90f},    // チェイサー
    {0.20f, 0.65f, 1.0f},    // メテオ
};
static_assert(std::size(TYPE_COLORS) == static_cast<size_t>(PsychoType::Max));

constexpr float LOOK_RADIUS_MIN = 4.0f;     //!< 光と軌跡の大きさの下限(半径)
constexpr float LOOK_RADIUS_MAX = 9.0f;     //!< 光と軌跡の大きさの上限(半径)
constexpr float GLOW_RATE       = 1.15f;    //!< 物の大きさに対する光の大きさ
constexpr float GLOW_BODY       = 0.06f;    //!< 光の真ん中の濃さ
constexpr float GLOW_RIM        = 0.45f;    //!< 光のふちの濃さ

constexpr const char* TRAIL_EFFECT = "data/Game/Models/Effect/hit.efkefc";       //!< 軌跡エフェクト

const PsychoSpec& SpecOf(PsychoType type)
{
    // Params.ini を読み直したときだけ、既定の表に上書きして作り直す
    static auto specs    = std::to_array(PSYCHO_SPECS);
    static u32  revision = 0;
    if(revision != PoyPoy::Params::GetRevision()) {
        revision = PoyPoy::Params::GetRevision();
        for(size_t i = 0; i < specs.size(); ++i) {
            const PsychoSpec& base = PSYCHO_SPECS[i];
            auto              get  = [&base](const char* key, float def) { return PoyPoy::Params::Get(std::string("Psycho_") + base.name, key, def, 0.0f); };
            specs[i]               = {base.name, base.help, get("Cost", base.cost), get("Speed", base.speed), get("TurnRate", base.turn_rate),
                                      get("Life", base.life), get("BonusDamage", base.bonus_damage), base.height_rate};
        }
    }
    const auto index = static_cast<size_t>(type);
    return specs[index < specs.size() ? index : 0];
}
}    // namespace

//---------------------------------------------------------------------------
// ComponentPsycho
//---------------------------------------------------------------------------
void ComponentPsycho::Init()
{
    __super::Init();

    SetName<Component>("Psycho");
    energy_ = GetMaxEnergy() * START_RATE;
}

std::shared_ptr<PoyPoy::Character> ComponentPsycho::FindTarget(const float3& pos, const float3& dir, const Object* thrower)
{
    // 向いている方向に近い相手を選ぶ。ダウン中などで狙えない相手だったら、一番近い相手に変える
    std::shared_ptr<PoyPoy::Character> facing;
    float                              best = -std::numeric_limits<float>::max();
    for(auto& character : Scene::Object::GetArray<PoyPoy::Character>()) {
        if(character.get() == thrower || !character->IsAlive())
            continue;
        float3 to         = character->GetWorldMatrix().translate() - pos;
        to.y              = 0.0f;
        const float dist  = (std::max)((float)length(to), 0.01f);
        const float score = (float)dot(to, dir) / dist - dist * TARGET_FAR_COST;
        if(score > best) {
            best   = score;
            facing = character;
        }
    }
    return facing && CanAimAt(*facing) ? facing : FindNearest(pos, thrower);
}

std::shared_ptr<PoyPoy::Character> ComponentPsycho::FindNext(const std::shared_ptr<PoyPoy::Character>& current, int step, const Object* thrower)
{
    // 画面の左から右への順(右が-X)に並べて、端まで行ったら反対の端へ回る
    std::vector<std::shared_ptr<PoyPoy::Character>> list;
    for(auto& character : Scene::Object::GetArray<PoyPoy::Character>()) {
        if(character.get() != thrower && CanAimAt(*character))
            list.push_back(character);
    }
    std::sort(list.begin(), list.end(), [](const auto& a, const auto& b) { return (float)a->GetWorldMatrix().translate().x > (float)b->GetWorldMatrix().translate().x; });

    const auto it = std::find(list.begin(), list.end(), current);
    if(it == list.end())
        return current;
    const int count = static_cast<int>(list.size());
    const int index = static_cast<int>(it - list.begin());
    return list[((index + step) % count + count) % count];
}

bool ComponentPsycho::CanAimAt(const PoyPoy::Character& character)
{
    auto knock = character.GetComponent<ComponentKnockback>();
    return character.IsTargetable() && (!knock || !knock->IsKnockInvincible());
}

std::shared_ptr<PoyPoy::Character> ComponentPsycho::FindNearest(const float3& pos, const Object* thrower)
{
    std::shared_ptr<PoyPoy::Character> nearest;
    float                              best = std::numeric_limits<float>::max();
    for(auto& character : Scene::Object::GetArray<PoyPoy::Character>()) {
        if(character.get() == thrower || !CanAimAt(*character))
            continue;
        float3 to        = character->GetWorldMatrix().translate() - pos;
        to.y             = 0.0f;
        const float dist = (float)length(to);
        if(dist < best) {
            best    = dist;
            nearest = character;
        }
    }
    return nearest;
}

float ComponentPsycho::GetCost(PsychoType type)
{
    return SpecOf(type).cost;
}

const char* ComponentPsycho::GetTypeName(PsychoType type)
{
    return SpecOf(type).name;
}

const char* ComponentPsycho::GetTypeHelp(PsychoType type)
{
    return SpecOf(type).help;
}

const float3& ComponentPsycho::GetTypeColor(PsychoType type)
{
    const auto index = static_cast<size_t>(type);
    return TYPE_COLORS[index < std::size(TYPE_COLORS) ? index : 0];
}

ComponentPsychoPtr ComponentPsycho::SetType(PsychoType type)
{
    type_   = type;
    energy_ = GetMaxEnergy() * START_RATE;
    return std::dynamic_pointer_cast<ComponentPsycho>(shared_from_this());
}

float ComponentPsycho::GetMaxEnergy() const
{
    return (std::max)(GetCost(), MIN_MAX_ENERGY);
}

ComponentPsychoPtr ComponentPsycho::SetRecover(float recover)
{
    recover_ = recover;
    return std::dynamic_pointer_cast<ComponentPsycho>(shared_from_this());
}

void ComponentPsycho::Recover(float amount)
{
    const bool could = CanUse();
    energy_          = std::clamp(energy_ + amount, 0.0f, GetMaxEnergy());
    if(!could && CanUse())
        PoyPoy::Sound::Play(PoyPoy::Sound::SE::Ready);
}

bool ComponentPsycho::Consume()
{
    if(!CanUse())
        return false;
    energy_ -= GetCost();
    return true;
}

void ComponentPsycho::Launch(const ComponentThrowablePtr& throwable, const std::shared_ptr<PoyPoy::Character>& target)
{
    if(!throwable)
        return;

    auto owner = throwable->GetOwner();
    auto shot  = owner->GetComponent<ComponentPsychoShot>();
    if(!shot)
        shot = owner->AddComponent<ComponentPsychoShot>();
    shot->Start(type_, target);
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
            ImGui::SliderFloat(u8"エネルギー", &energy_, 0.0f, GetMaxEnergy());
            ImGui::SliderFloat(u8"行動ごとの回復量", &recover_, 0.0f, 50.0f);
            ImGui::TreePop();
        }
    }
    ImGui::End();
}

//---------------------------------------------------------------------------
// ComponentPsychoShot
//---------------------------------------------------------------------------
void ComponentPsychoShot::Start(PsychoType type, const std::shared_ptr<PoyPoy::Character>& target)
{
    auto throwable = GetOwner()->GetComponent<ComponentThrowable>();
    if(!throwable)
        return;

    EndFlight();
    active_     = true;
    type_       = type;
    time_       = 0.0f;
    trail_left_ = 0.0f;

    float3 dir = throwable->GetVelocity();
    dir.y      = 0.0f;
    dir_       = (float)length(dir) > 0.01f ? normalize(dir) : float3(0.0f, 0.0f, -1.0f);

    throwable->SetBonusDamage(SpecOf(type).bonus_damage);

    // 狙っていた相手を追う。指定がなければ、投げた向きから選ぶ
    const float3 pos = GetOwner()->GetWorldMatrix().translate();
    target_          = target ? target : ComponentPsycho::FindTarget(pos, dir_, throwable->GetThrower().lock().get());
    if(auto aimed = target_.lock(); aimed && type == PsychoType::Chaser) {
        // 近い相手の周りを回り続けないよう、初めから相手の方へ放つ
        float3 to = aimed->GetWorldMatrix().translate() - pos;
        to.y      = 0.0f;
        if((float)length(to) > 0.01f)
            dir_ = normalize(to);
    }
    if(type == PsychoType::Meteor) {
        // 地面に着くまで壊れないよう、飛んでいる間は何にも当たらなくする
        SetHitEnabled(false);

        auto aimed  = target_.lock();
        drop_point_ = aimed ? aimed->GetWorldMatrix().translate() : pos + dir_ * METEOR_NO_TARGET;

        // 爆風の広さは物ごとに違う。爆弾は自分の爆風も同じ広さにして、地面の印とそろえる
        if(auto item = std::dynamic_pointer_cast<PoyPoy::Throwable>(GetOwnerPtr()))
            meteor_radius_ = item->GetMeteorRadius();
        if(auto bomb = std::dynamic_pointer_cast<PoyPoy::Bomb>(GetOwnerPtr()))
            bomb->SetBlastRadius(meteor_radius_);
    }
}

void ComponentPsychoShot::Reflect(const float3& normal)
{
    const float into = (float)dot(dir_, normal);
    if(into < 0.0f)
        dir_ -= normal * (into * 2.0f);
}

void ComponentPsychoShot::Stop(const ComponentThrowablePtr& throwable)
{
    EndFlight();
    throwable->SetBonusDamage(0.0f);
}

std::shared_ptr<PoyPoy::Character> ComponentPsychoShot::UpdateTarget(const ComponentThrowablePtr& throwable)
{
    auto target = target_.lock();
    if(!target || !ComponentPsycho::CanAimAt(*target)) {
        target  = ComponentPsycho::FindNearest(GetOwner()->GetWorldMatrix().translate(), throwable->GetThrower().lock().get());
        target_ = target;
    }
    return target;
}

void ComponentPsychoShot::TurnToTarget(const ComponentThrowablePtr& throwable, float turn_rate, float dt)
{
    if(turn_rate <= 0.0f)
        return;

    // 誰もいなければ、まっすぐ進む
    auto target = UpdateTarget(throwable);
    if(!target)
        return;
    const float3 to_target = target->GetWorldMatrix().translate() - GetOwner()->GetWorldMatrix().translate();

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
    auto         blast = type_ == PsychoType::Meteor ? PoyPoy::Blast::Spawn(pos, meteor_radius_, METEOR_DAMAGE, throwable->GetThrower(), METEOR_KNOCKBACK)
                                                     : PoyPoy::Blast::Spawn(pos, BLAST_RADIUS, BLAST_DAMAGE, throwable->GetThrower(), BLAST_KNOCKBACK);
    blast->SetSource(throwable);    // 爆風だけが相手に当たったときも壊れるように
}

bool ComponentPsychoShot::UpdateMeteor(const ComponentThrowablePtr& throwable, float dt)
{
    const float3 pos     = GetOwner()->GetWorldMatrix().translate();
    const float  lift    = throwable->GetGravityAccel() * dt;    // 重力ぶんを打ち消す速さ
    const bool   falling = time_ >= METEOR_RISE + METEOR_TRACK;

    if(falling && time_ - dt < METEOR_RISE + METEOR_TRACK)
        PoyPoy::Sound::Play(PoyPoy::Sound::SE::Meteor);

    // 真上にいる間だけ相手を追い、落ち始めたら場所を変えない(印を見て避けられるように)
    if(auto target = falling ? nullptr : UpdateTarget(throwable))
        drop_point_ = target->GetWorldMatrix().translate();
    drop_point_.y    = 0.0f;
    const float edge = PoyPoy::Ring::GetRadius() * METEOR_INSIDE;
    if((float)length(drop_point_) > edge)
        drop_point_ = normalize(drop_point_) * edge;

    if(time_ >= METEOR_RISE) {
        const float3& color = ComponentPsycho::GetTypeColor(type_);
        CircleLook    mark;
        mark.center = DirectX::XMFLOAT3(drop_point_.x, MARK_HEIGHT, drop_point_.z);
        mark.radius = meteor_radius_;
        mark.color  = DirectX::XMFLOAT3(color.x, color.y, color.z);
        mark.angle  = time_ * MARK_SPIN;
        NativeEffects::DrawCircle(mark);
    }

    float3 to = drop_point_ - pos;
    to.y      = 0.0f;
    if(!falling) {
        float3 move{0.0f, 0.0f, 0.0f};
        if(time_ >= METEOR_RISE) {
            move              = to * METEOR_MOVE_RATE;
            const float speed = (float)length(move);
            const float limit = SpecOf(type_).speed;
            if(speed > limit)
                move = move * (limit / speed);
        }
        throwable->SetVelocity(move + float3(0.0f, (METEOR_HEIGHT - (float)pos.y) * METEOR_RISE_RATE + lift, 0.0f));
        return false;
    }

    // 飛んでいる間は当たり判定がないので、地面に着いたかは高さで調べる(人や物はすり抜ける)
    float radius = 0.0f;
    if(auto item = std::dynamic_pointer_cast<PoyPoy::Throwable>(GetOwnerPtr()))
        radius = item->GetFootprint().radius;
    const bool landed = (float)pos.y - radius - METEOR_FALL * dt <= 0.0f;
    throwable->SetVelocity(float3(0.0f, -METEOR_FALL, 0.0f));
    return landed;
}

void ComponentPsychoShot::Update()
{
    __super::Update();

    if(!active_)
        return;

    auto throwable = GetOwner()->GetComponent<ComponentThrowable>();
    if(!throwable) {
        EndFlight();
        return;
    }

    // 拾い直されたら必殺技は終わり
    if(throwable->IsHeld()) {
        EndFlight();
        return;
    }

    const PsychoSpec& spec = SpecOf(type_);
    const float       dt   = GetDeltaTime();
    time_ += dt;

    // 相手に当たったら、何回目の投げでも必ず壊れる
    if(throwable->HasHitCharacter()) {
        if(type_ == PsychoType::Bomber || type_ == PsychoType::Meteor)
            Explode(throwable);
        Stop(throwable);
        throwable->Shatter();
        return;
    }

    // 何かに当たって攻撃判定が消えた、または効果時間が切れたら終わり
    const bool landed = !throwable->IsArmed();
    if(landed || time_ >= spec.life) {
        if(landed && (type_ == PsychoType::Bomber || type_ == PsychoType::Meteor))
            Explode(throwable);
        Stop(throwable);
        return;
    }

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
    case PsychoType::Meteor:
        if(UpdateMeteor(throwable, dt)) {
            Explode(throwable);
            Stop(throwable);
            throwable->HitWall();    // 爆風と直撃で2回当たらないよう、攻撃判定はここで消す
            return;
        }
        break;
    default:
        break;
    }

    UpdateLook(dt);
}

void ComponentPsychoShot::UpdateLook(float dt)
{
    // 自前のエフェクトが無効のときは、代わりに今までの軌跡を出す
    if(!NativeEffects::Enabled()) {
        trail_left_ -= dt;
        if(trail_left_ <= 0.0f) {
            trail_left_ = TRAIL_INTERVAL;
            ComponentEffect::Object::Create(TRAIL_EFFECT, GetOwner()->GetWorldMatrix().translate(), float3(0.0f, 0.0f, 0.0f),
                                            float3(TRAIL_SCALE, TRAIL_SCALE, TRAIL_SCALE));
        }
        return;
    }

    // 物の真ん中に合わせる
    float3 pos    = GetOwner()->GetWorldMatrix().translate();
    float  radius = LOOK_RADIUS_MIN;
    if(auto item = std::dynamic_pointer_cast<PoyPoy::Throwable>(GetOwnerPtr())) {
        const auto foot = item->GetFootprint();
        pos             = (foot.start + foot.end) * 0.5f;
        radius          = std::clamp((float)length(foot.end - foot.start) * 0.5f + foot.radius, LOOK_RADIUS_MIN, LOOK_RADIUS_MAX);
    }
    const DirectX::XMFLOAT3 center(pos.x, pos.y, pos.z);

    // 種類の色の光で包む
    const float3& color = ComponentPsycho::GetTypeColor(type_);
    SphereLook    glow;
    glow.center = center;
    glow.radius = radius * GLOW_RATE;
    glow.color  = DirectX::XMFLOAT3(color.x, color.y, color.z);
    glow.body   = GLOW_BODY;
    glow.rim    = GLOW_RIM;
    NativeEffects::DrawSphere(glow);

    // シーンが切り替わると再生中のエフェクトは全部消えるので、消えていたら出し直す
    if(!NativeEffects::IsPlaying(trail_)) {
        static const std::array<int, std::size(TRAIL_PRESETS)> presets = [] {
            std::array<int, std::size(TRAIL_PRESETS)> handles{};
            for(size_t i = 0; i < handles.size(); ++i) handles[i] = NativeEffects::LoadPreset(TRAIL_PRESETS[i]);
            return handles;
        }();
        trail_ = NativeEffects::Play(presets[static_cast<size_t>(type_)], center, radius);
    }
    NativeEffects::SetPosition(trail_, center);
}

void ComponentPsychoShot::SetHitEnabled(bool enabled)
{
    if(auto collision = GetOwner()->GetComponent<ComponentCollision>())
        collision->SetCollisionStatus(ComponentCollision::CollisionBit::DisableHit, !enabled);
}

void ComponentPsychoShot::EndFlight()
{
    // 持たれている間の当たり判定は、持つ側が決める
    auto throwable = GetOwner()->GetComponent<ComponentThrowable>();
    if(IsMeteor() && throwable && !throwable->IsHeld())
        SetHitEnabled(true);

    active_ = false;
    NativeEffects::Stop(trail_);
    trail_ = -1;
}

void ComponentPsychoShot::Exit()
{
    EndFlight();

    __super::Exit();
}

CEREAL_REGISTER_TYPE(ComponentPsycho)
CEREAL_REGISTER_POLYMORPHIC_RELATION(Component, ComponentPsycho)
CEREAL_REGISTER_TYPE(ComponentPsychoShot)
CEREAL_REGISTER_POLYMORPHIC_RELATION(Component, ComponentPsychoShot)
