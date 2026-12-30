//---------------------------------------------------------------------------
//! @file   ComponentAIInput.cpp
//! @brief  NPCの操作を考えるコンポーネント
//---------------------------------------------------------------------------
#include "ComponentAIInput.h"
#include "ComponentKnockback.h"
#include "ComponentPickUp.h"
#include "ComponentDodge.h"
#include "ComponentPsycho.h"
#include <Game/PoyPoy_Bomb.h>
#include <Game/PoyPoy_BuffItem.h>
#include <Game/PoyPoy_FlipInputItem.h>
#include <Game/PoyPoy_MatchSetup.h>
#include <Game/PoyPoy_Params.h>
#include <Game/PoyPoy_Ring.h>
#include <System/VectorMath.h>
#include <algorithm>

namespace {
using Input::PadButton;
using PoyPoy::Param;

//! @brief 強さ1段階ぶんの数値
struct Level
{
    Param think_min;      //!< 次の行動までの間の下限(秒)
    Param think_max;      //!< 次の行動までの間の上限(秒)
    Param aim_error;      //!< 狙いのずれの上限(度)
    Param lead;           //!< 相手の動きを先読みする割合
    Param dodge_rate;     //!< 飛んでくる物を避ける割合
    Param just_rate;      //!< ジャスト溜めを狙う割合
    Param psycho_rate;    //!< 必殺技が溜まっているときに使う割合
    Param grab_rate;      //!< ダウン中の相手を掴みに行く割合
    Param mash_rate;      //!< 持たれたときに1秒間に連打する回数

    Level(const char* section, float min, float max, float error, float lead_rate, float dodge, float just, float psycho, float grab, float mash)
        : think_min(section, "ThinkMin", min)
        , think_max(section, "ThinkMax", max)
        , aim_error(section, "AimError", error)
        , lead(section, "Lead", lead_rate)
        , dodge_rate(section, "DodgeRate", dodge, 0.0f, 1.0f)
        , just_rate(section, "JustRate", just, 0.0f, 1.0f)
        , psycho_rate(section, "PsychoRate", psycho, 0.0f, 1.0f)
        , grab_rate(section, "GrabRate", grab, 0.0f, 1.0f)
        , mash_rate(section, "MashRate", mash, 0.1f)
    {
    }
};

//! 強さごとの数値(NpcLevel と同じ並び)
const Level LEVELS[] = {
    {  "Npc_EASY", 1.4f, 2.6f, 20.0f, 0.0f, 0.05f, 0.02f, 0.2f, 0.1f, 1.5f},
    {"Npc_NORMAL", 0.8f, 1.6f, 12.0f, 0.25f, 0.25f, 0.06f, 0.4f, 0.3f, 3.0f},
    {  "Npc_HARD", 0.3f, 0.8f, 5.0f, 0.7f, 0.6f, 0.15f, 0.75f, 0.6f, 6.0f},
};
static_assert(std::size(LEVELS) == static_cast<size_t>(PoyPoy::NpcLevel::Max));

const Param PSYCHO_WAIT_MIN("Npc", "PsychoWaitMin", 0.5f, 0.0f);    //!< 必殺技を構えてから放つまでの間の下限(秒)
const Param PSYCHO_WAIT_MAX("Npc", "PsychoWaitMax", 2.0f, 0.0f);    //!< 必殺技を構えてから放つまでの間の上限(秒)

constexpr float HALF_TURN     = 3.14159265f;    //!< 半回転(ラジアン)
constexpr float DIRECTION_MIN = 0.3827f;      //!< 方向ボタンを倒す成分の下限(sin22.5度。8方向のうち一番近い向きになる)
constexpr float TURN_AHEAD    = HALF_TURN * 0.25f;   //!< 体を回すとき、狙う向きのどれだけ先へ倒すか(手前へ倒すと狙う向きまで回らない)
constexpr float AIM_TOLERANCE = 4.0f * HALF_TURN / 180.0f;    //!< 向き終わったとみなすずれ(ラジアン)
constexpr float LEAD_TIME     = 0.5f;     //!< 先読みする時間(秒。投げた物が届くまでの目安)
constexpr float VELOCITY_RATE = 8.0f;     //!< 相手の速さを調べ直す速さ(大きいほどすぐ変わる)

constexpr float REACH_RATE   = 1.2f;     //!< 相手までの距離に対する、投げる距離(少し先へ落とすと、体の高さで当たる)
constexpr float NEAR_RATE    = 0.55f;    //!< 溜めきって投げたとき、頭の上を越えずに当たる一番近い距離の割合
constexpr float FAR_RATE     = 0.8f;     //!< 投げ始める一番遠い距離の割合(溜めている間に離れても届くように余裕を持つ)
constexpr float CHARGE_LIMIT = 0.85f;    //!< ジャスト溜めを狙わないときに溜める上限(偶然ジャストにならないように)
constexpr float THROW_NEAR   = 16.0f;    //!< これより近い相手からは離れる
constexpr float SLAM_RANGE   = 22.0f;    //!< 叩きつけを使う距離
constexpr float AIM_FACING   = 0.7f;     //!< 溜め始めるとき、相手のほうを向いているとみなす範囲(内積)
constexpr float SLAM_FACING  = 0.82f;    //!< 叩きつけるとき、正面とみなす範囲(内積)
constexpr float PSYCHO_NEAR  = 20.0f;    //!< まっすぐ飛ぶ必殺技を使う一番近い距離
constexpr float PSYCHO_FAR   = 120.0f;   //!< まっすぐ飛ぶ必殺技を使う一番遠い距離

constexpr float ITEM_TIME_MAX = 4.0f;     //!< 物を取りに行くのをあきらめるまでの時間(秒)
constexpr float ITEM_RANDOM   = 30.0f;    //!< 物を選ぶときに距離へ足す乱数の幅(みんなが同じ物へ向かわないように)
constexpr float BUFF_RATE     = 0.6f;     //!< アイテムまでの距離に掛ける倍率(小さいほど優先する)
constexpr float GRAB_NEAR     = 45.0f;    //!< ダウン中の相手を掴みに行く距離
constexpr float TARGET_RANDOM = 60.0f;    //!< 狙う相手を選ぶときに距離へ足す乱数の幅

constexpr float DODGE_TIME      = 0.55f;    //!< 当たるまでの時間がこれより短い物を避ける(秒)
constexpr float DODGE_RANGE     = 11.0f;    //!< 体のどれだけ近くを通る物を避けるか
constexpr float DODGE_WAIT      = 0.25f;    //!< 当たるまでの時間がこれより短くなったら避け始める(秒)
constexpr float DODGE_TURN      = 0.06f;    //!< 前転する前に、横を向く時間(秒)
constexpr float DODGE_LENGTH    = 0.12f;    //!< 避ける操作にかける時間(秒)
constexpr float MIN_THREAT      = 10.0f;    //!< 避ける物の、一番遅い速さ
constexpr float BLAST_MARGIN    = 12.0f;    //!< 時限爆弾の爆風から余分に離れる距離
constexpr float WALL_MARGIN     = 20.0f;    //!< 外周の壁に近づきすぎないように空ける距離
constexpr float WALL_RELEASE    = 12.0f;    //!< 壁に沿って逃げるのをやめるまでに、壁ぎわから離れる距離
constexpr float WALL_INWARD     = 0.3f;     //!< 壁に沿って逃げるとき、内側へ寄せる割合
constexpr float WALK_TURN_DOT   = 0.85f;    //!< 今の方向ボタンと行きたい向きが、これより離れたら押し直す(内積。約32度。となりの方向と行き来しないように、22.5度より広くする)
constexpr float FLEE_MARGIN     = 10.0f;    //!< 時限爆弾から逃げ始めたあと、余分に離れる距離
constexpr float BACK_MARGIN     = 8.0f;     //!< 近すぎて離れ始めたあと、余分に離れる距離
constexpr float ITEM_HEIGHT_MAX = 10.0f;    //!< 取りに行く物の高さの上限(足元から物の下側まで。だれかの頭に乗った物は拾えない)

//! @brief 今の強さの数値の取得
const Level& GetLevel()
{
    return LEVELS[static_cast<size_t>(PoyPoy::MatchSetup::Get().npc_level)];
}

//! @brief 高さを無視した差の取得
float3 Flat(const float3& v)
{
    return {v.x, 0.0f, v.z};
}

float Length(const float3& v)
{
    return (float)length(v);
}

//! @brief 向きの取得(長さが0なら奥向き)
float3 Direction(const float3& v)
{
    return Length(v) > 0.001f ? float3(normalize(v)) : float3(0.0f, 0.0f, 1.0f);
}

//! @brief 角度を -π～π に丸める
float WrapAngle(float angle)
{
    return atan2f(sinf(angle), cosf(angle));
}

//! @brief 場に残っていて、誰も持っていない物か
bool IsFree(const PoyPoy::ThrowablePtr& item)
{
    if(!item || item->IsBroken() || !item->GetStatus(Object::StatusBit::Alive))
        return false;
    auto throwable = item->GetComponent<ComponentThrowable>();
    if(!throwable || throwable->IsHeld() || throwable->IsArmed())
        return false;
    auto buff = std::dynamic_pointer_cast<PoyPoy::BuffItem>(item);
    return !buff || !buff->IsApplied();
}
}    // namespace

void ComponentAIInput::Press(PadButton button)
{
    now_ |= 1u << static_cast<u32>(button);
    Input::PressVirtualPad(pad_, button);
}

void ComponentAIInput::Tap(PadButton button)
{
    if((last_ & (1u << static_cast<u32>(button))) == 0)
        Press(button);
}

void ComponentAIInput::StartCharge(PadButton button)
{
    // 押したことが溜めの状態に表れるのは2フレーム後なので、それまで離さない(離すと溜めずに投げてしまう)。
    // それでも始まらないときは、押しっぱなしになっているので、いったん離す
    const u32 bit = 1u << static_cast<u32>(button);
    if((last_ & before_last_ & bit) == 0)
        Press(button);
}

void ComponentAIInput::PressDirection(const float3& dir)
{
    // 画面の上が-Z、右が-X(ComponentStateIdleWalk と同じ)
    if(dir.z < -DIRECTION_MIN)
        Press(PadButton::Up);
    if(dir.z > DIRECTION_MIN)
        Press(PadButton::Down);
    if(dir.x < -DIRECTION_MIN)
        Press(PadButton::Right);
    if(dir.x > DIRECTION_MIN)
        Press(PadButton::Left);
}

void ComponentAIInput::Walk(const float3& dir)
{
    // 8方向のうち一番近い向きへ歩き、はっきりずれるまでは変えない
    const float3 want = Direction(Flat(dir));
    if((float)dot(walk_dir_, want) < WALK_TURN_DOT) {
        const float step  = HALF_TURN * 0.25f;
        const float angle = roundf(atan2f(want.x, want.z) / step) * step;
        walk_dir_         = {sinf(angle), 0.0f, cosf(angle)};
    }
    PressDirection(walk_dir_);
}

void ComponentAIInput::Retreat(const float3& dir)
{
    // 壁ぎわまで来たら左右どちらへ逃げるかを1回だけ決めて、壁から十分に離れるまで変えない
    const float3 pos   = Flat(GetPosition());
    const float3 out   = Direction(pos);
    const float3 side  = {out.z, 0.0f, -out.x};
    const float  limit = PoyPoy::Ring::GetRadius() - WALL_MARGIN;
    const float3 want  = Direction(Flat(dir));
    const bool   blocked = (float)dot(want, out) > 0.0f;
    if(Length(pos) < limit - WALL_RELEASE)
        wall_side_ = 0.0f;
    else if(wall_side_ == 0.0f && blocked && Length(pos) > limit)
        wall_side_ = (float)dot(want, side) >= 0.0f ? 1.0f : -1.0f;

    Walk(blocked && wall_side_ != 0.0f ? side * wall_side_ - out * WALL_INWARD : want);
}

void ComponentAIInput::Drift()
{
    // 壁ぎわまで来たら、歩く向きそのものを内側へ折り返す
    const float3 pos     = Flat(GetPosition());
    const float3 out     = Direction(pos);
    const float  outward = (float)dot(drift_dir_, out);
    if(Length(pos) > PoyPoy::Ring::GetRadius() - WALL_MARGIN && outward > -WALL_INWARD)
        drift_dir_ = Direction(drift_dir_ - out * (outward + (std::max)(outward, WALL_INWARD)));
    Walk(drift_dir_);
}

bool ComponentAIInput::CanApproach(const PoyPoy::ThrowablePtr& item) const
{
    if(!IsFree(item))
        return false;
    const auto  foot   = item->GetFootprint();
    const float bottom = (std::min)((float)foot.start.y, (float)foot.end.y) - foot.radius;
    if(bottom - (float)GetPosition().y > ITEM_HEIGHT_MAX)
        return false;

    // 時限爆弾のそばの物は、逃げるのと取りに行くのを繰り返してしまうので選ばない
    const float3 pos = item->GetWorldMatrix().translate();
    for(const auto& bomb : Scene::Object::GetArray<PoyPoy::TimeBomb>()) {
        if(Length(Flat(pos - bomb->GetWorldMatrix().translate())) < bomb->GetBlastRadius() + BLAST_MARGIN + FLEE_MARGIN)
            return false;
    }
    return true;
}

float3 ComponentAIInput::GetPosition() const
{
    return GetOwner()->GetWorldMatrix().translate();
}

void ComponentAIInput::PreUpdate()
{
    __super::PreUpdate();

    before_last_ = last_;
    last_        = std::exchange(now_, 0u);

    auto pick_up = GetOwner()->GetComponent<ComponentPickUp>();
    auto knock   = GetOwner()->GetComponent<ComponentKnockback>();
    if(!pick_up || !knock)
        return;

    const float dt = GetDeltaTime();
    think_left_    = (std::max)(think_left_ - dt, 0.0f);

    if(knock->IsKnockingBack()) {
        // 持たれたら、方向ボタンを連打して抜け出す
        mash_left_ -= dt;
        if(knock->IsHeld() && mash_left_ <= 0.0f) {
            mash_left_ = 1.0f / GetLevel().mash_rate;
            Tap(Random() < 0.5f ? PadButton::Left : PadButton::Right);
        }
        dodge_wait_ = 0.0f;
        dodge_left_ = 0.0f;
        return;
    }

    if(UpdateDodge(dt))
        return;

    TrackTarget(dt);

    using enum ComponentPickUp::PickUpState;
    switch(pick_up->GetState()) {
    case None:
    case Throwing:
        // 投げ終わったら(落としたときも)、少し間を取る
        if(planned_)
            StartThinking();
        planned_ = false;
        UpdateEmpty(*pick_up, dt);
        break;
    case PickingUp:
        break;
    case Holding:
        UpdateHolding(*pick_up);
        break;
    case Charging:
        UpdateCharging(*pick_up);
        break;
    case PsychoAim:
        UpdatePsychoAim(*pick_up);
        break;
    }
}

bool ComponentAIInput::UpdateDodge(float dt)
{
    // 前転できない間は、避けるかどうかも決めない
    auto dodge = GetOwner()->GetComponent<ComponentDodge>();
    if(dodge_left_ <= 0.0f && !(dodge && dodge->CanDodge())) {
        dodge_wait_ = 0.0f;
        return false;
    }

    const float3               pos = GetPosition();
    std::vector<const Object*> flying;
    for(const auto& item : Scene::Object::GetArray<PoyPoy::Throwable>()) {
        auto throwable = item->GetComponent<ComponentThrowable>();
        if(!throwable || !throwable->IsArmed() || throwable->GetThrower().lock().get() == GetOwner())
            continue;

        const bool judged = std::find(judged_.begin(), judged_.end(), item.get()) != judged_.end();
        if(judged)
            flying.push_back(item.get());
        if(judged || dodge_wait_ > 0.0f || dodge_left_ > 0.0f)
            continue;

        // このまま飛んできたら、いつ、どれだけ近くを通るか
        const float3 velocity = Flat(throwable->GetVelocity());
        const float3 to_me    = Flat(pos - item->GetWorldMatrix().translate());
        const float  speed    = Length(velocity);
        if(speed < MIN_THREAT)
            continue;
        const float  time = (float)dot(to_me, velocity) / (speed * speed);
        const float3 miss = to_me - velocity * time;
        if(time <= 0.0f || time > DODGE_TIME || Length(miss) > DODGE_RANGE)
            continue;

        flying.push_back(item.get());
        if(Random() >= GetLevel().dodge_rate)
            continue;

        const float3 side = float3(cross(float3(0.0f, 1.0f, 0.0f), Direction(velocity)));
        dodge_dir_        = (float)dot(miss, side) >= 0.0f ? side : -side;
        dodge_wait_       = (std::max)(time - DODGE_WAIT, 0.001f);
    }
    judged_ = std::move(flying);

    if(dodge_wait_ > 0.0f) {
        dodge_wait_ -= dt;
        if(dodge_wait_ > 0.0f)
            return false;
        dodge_left_ = DODGE_LENGTH;
    }
    if(dodge_left_ <= 0.0f)
        return false;

    PressDirection(dodge_dir_);
    if(dodge_left_ < DODGE_LENGTH - DODGE_TURN)
        Press(PadButton::LB);
    dodge_left_ -= dt;
    return true;
}

void ComponentAIInput::StartThinking()
{
    const Level& level = GetLevel();
    think_left_        = level.think_min + (level.think_max - level.think_min) * Random();
}

void ComponentAIInput::ChooseTarget(const ComponentPickUp& pick_up)
{
    auto          held_character = pick_up.GetHeldCharacter();
    const Object* held           = held_character ? held_character->GetOwner() : nullptr;

    target_.reset();
    float best = FLT_MAX;
    for(const auto& character : Scene::Object::GetArray<PoyPoy::Character>()) {
        if(character.get() == GetOwner() || character.get() == held || !character->IsTargetable())
            continue;
        const float score = Length(Flat(character->GetWorldMatrix().translate() - GetPosition())) + Random() * TARGET_RANDOM;
        if(score < best) {
            best    = score;
            target_ = character;
        }
    }
    if(auto target = target_.lock()) {
        target_pos_ = target->GetWorldMatrix().translate();
        aim_        = target_pos_;
    }
    target_velocity_ = {0.0f, 0.0f, 0.0f};
}

bool ComponentAIInput::KeepTarget(const ComponentPickUp& pick_up)
{
    auto target = target_.lock();
    if(target && target->IsTargetable())
        return true;
    ChooseTarget(pick_up);
    return !target_.expired();
}

void ComponentAIInput::TrackTarget(float dt)
{
    auto target = target_.lock();
    if(!target || dt <= 0.0f)
        return;
    const float3 pos  = target->GetWorldMatrix().translate();
    const float3 move = Flat(pos - target_pos_) / dt;
    target_velocity_ += (move - target_velocity_) * (std::min)(VELOCITY_RATE * dt, 1.0f);
    target_pos_ = pos;

    // 先読みした場所へ、狙いのずれのぶんだけ回した向きを狙う
    const float3 to    = Flat(pos + target_velocity_ * (LEAD_TIME * GetLevel().lead) - GetPosition());
    const float  angle = atan2f(to.x, to.z) + aim_error_;
    aim_               = GetPosition() + float3(sinf(angle), 0.0f, cosf(angle)) * Length(to);
}

void ComponentAIInput::ChooseItem()
{
    const float3 pos  = GetPosition();
    float        best = FLT_MAX;
    auto         last = item_.lock();    // あきらめた物を、続けて選ばない
    item_.reset();
    item_time_ = 0.0f;
    for(const auto& item : Scene::Object::GetArray<PoyPoy::Throwable>()) {
        if(item == last || !CanApproach(item) || !item->GetComponent<ComponentThrowable>()->IsGrounded())
            continue;
        if(std::dynamic_pointer_cast<PoyPoy::TimeBomb>(item) || std::dynamic_pointer_cast<PoyPoy::FlipInputItem>(item))
            continue;    // 時限爆弾と、操作が逆になるアイテムには近づかない
        const bool  buff  = std::dynamic_pointer_cast<PoyPoy::BuffItem>(item) != nullptr;
        const float score = Length(Flat(item->GetWorldMatrix().translate() - pos)) * (buff ? BUFF_RATE : 1.0f) + Random() * ITEM_RANDOM;
        if(score < best) {
            best  = score;
            item_ = item;
        }
    }
}

void ComponentAIInput::UpdateEmpty(ComponentPickUp& pick_up, float dt)
{
    const float3 pos = GetPosition();

    // 時限爆弾の爆風が届く所にいたら、ほかのことより先に離れる
    for(const auto& bomb : Scene::Object::GetArray<PoyPoy::TimeBomb>()) {
        const float3 away = Flat(pos - bomb->GetWorldMatrix().translate());
        if(Length(away) < bomb->GetBlastRadius() + BLAST_MARGIN + (fleeing_ ? FLEE_MARGIN : 0.0f)) {
            fleeing_ = true;
            Retreat(away);
            return;
        }
    }
    fleeing_ = false;

    // 近くで相手がダウンしたら、掴みに行くかを1回だけ決める
    auto down = down_.lock();
    if(down) {
        auto knock = down->GetComponent<ComponentKnockback>();
        if(!down->IsAlive() || !knock || !knock->IsDown()) {
            down.reset();
            down_.reset();
        }
    }
    if(!down) {
        for(const auto& character : Scene::Object::GetArray<PoyPoy::Character>()) {
            auto knock = character->GetComponent<ComponentKnockback>();
            if(character.get() == GetOwner() || !character->IsAlive() || !knock || !knock->IsDown() || Length(Flat(knock->GetClosestPoint(pos) - pos)) > GRAB_NEAR)
                continue;
            down  = character;
            down_ = character;
            grab_ = Random() < GetLevel().grab_rate;
            break;
        }
    }
    if(down && grab_) {
        if(pick_up.GetTargetCharacter())
            Tap(PadButton::A);
        else
            Walk(down->GetComponent<ComponentKnockback>()->GetClosestPoint(pos) - pos);
        return;
    }

    // 投げた直後などは、少し歩きながら間を取る
    if(think_left_ > 0.0f) {
        Drift();
        return;
    }

    item_time_ += dt;
    if(!CanApproach(item_.lock()) || item_time_ > ITEM_TIME_MAX)
        ChooseItem();
    auto item = item_.lock();
    if(!item) {
        // 拾える物がないときは、真ん中のほうで待つ
        if(Length(Flat(pos)) > PoyPoy::Ring::GetRadius() * 0.5f)
            Walk(-pos);
        return;
    }

    // 拾える物に届いたら拾う。触れるだけで効くアイテムは、そのまま歩いて取る
    if(pick_up.GetTarget()) {
        Tap(PadButton::A);
        return;
    }
    Walk(item->GetWorldMatrix().translate() - pos);
}

void ComponentAIInput::UpdateHolding(ComponentPickUp& pick_up)
{
    const Level& level     = GetLevel();
    auto         character = pick_up.GetHeldCharacter();
    auto         psycho    = GetOwner()->GetComponent<ComponentPsycho>();

    if(!planned_) {
        planned_    = true;
        use_just_   = Random() < level.just_rate;
        use_psycho_ = !use_just_ && !character && psycho && psycho->CanUse() && Random() < level.psycho_rate;
        aim_error_  = (Random() * 2.0f - 1.0f) * level.aim_error * HALF_TURN / 180.0f;
        StartThinking();
        item_.reset();
        ChooseTarget(pick_up);
        const float angle = Random() * 2.0f * HALF_TURN;
        drift_dir_        = {sinf(angle), 0.0f, cosf(angle)};
    }

    // 時限爆弾は考える時間を取らずに投げる
    auto       held  = pick_up.GetHeld();
    const bool hurry = held && dynamic_cast<PoyPoy::TimeBomb*>(held->GetOwner());

    // 全員が吹き飛んでいる間は、起き上がるのを待つ。待てない物(時限爆弾と、抜け出してしまう相手)は先に溜め始める
    if(!KeepTarget(pick_up)) {
        if(hurry || character)
            StartCharge();
        else
            Drift();
        return;
    }

    auto         target   = target_.lock();
    const float3 to       = Flat(target->GetWorldMatrix().translate() - GetPosition());
    const float  distance = Length(to);

    if(think_left_ > 0.0f && !hurry) {
        Drift();
        return;
    }

    // 目の前にいるなら叩きつける(近すぎる相手には、普通に投げても頭の上を越える)
    if(distance < SLAM_RANGE && !hurry) {
        if((float)dot(pick_up.GetForward(), Direction(to)) > SLAM_FACING)
            Tap(PadButton::X);
        else
            Walk(to);
        return;
    }

    float near_range = THROW_NEAR;
    float far_range  = pick_up.GetThrowRange(CHARGE_LIMIT) * FAR_RATE;
    if(use_psycho_ && psycho->IsStraight()) {
        near_range = PSYCHO_NEAR;
        far_range  = PSYCHO_FAR;
    }
    else if(use_psycho_) {
        far_range = pick_up.GetPsychoRange(1.0f) * FAR_RATE;
    }
    else if(use_just_) {
        near_range = pick_up.GetThrowRange(1.0f) * NEAR_RATE;
        far_range  = pick_up.GetThrowRange(1.0f) * FAR_RATE;
    }

    // 近すぎるときは、少し余分に離れてから相手のほうを向く(境目で行ったり来たりしないように)
    backing_ = distance < near_range + (backing_ ? BACK_MARGIN : 0.0f);
    if(distance > far_range)
        Walk(to);
    else if(backing_)
        Retreat(-to);
    else if((float)dot(pick_up.GetForward(), Direction(to)) < AIM_FACING)
        Walk(to);    // 溜め始めると向きがゆっくりしか変わらないので、先に相手のほうを向いておく
    else if(use_psycho_) {
        if(psycho->IsCharged())
            StartCharge(PadButton::RB);
        else
            Tap(PadButton::RB);
        psycho_wait_ = hurry ? 0.0f : PSYCHO_WAIT_MIN + (PSYCHO_WAIT_MAX - PSYCHO_WAIT_MIN) * Random();
    }
    else
        StartCharge();
}

bool ComponentAIInput::TurnToTarget(const ComponentPickUp& pick_up)
{
    const float3 to      = Flat(aim_ - GetPosition());
    const float3 forward = pick_up.GetForward();
    const float  want    = atan2f(to.x, to.z);
    const float  diff    = WrapAngle(want - atan2f(forward.x, forward.z));
    if(fabsf(diff) <= AIM_TOLERANCE)
        return true;

    // 8方向にしか倒せないので、狙う向きの少し先へ倒し、向いた所で離す
    const float angle = fabsf(diff) > HALF_TURN * 0.5f ? want : want + (diff > 0.0f ? TURN_AHEAD : -TURN_AHEAD);
    PressDirection({sinf(angle), 0.0f, cosf(angle)});
    return false;
}

void ComponentAIInput::UpdateCharging(ComponentPickUp& pick_up)
{
    // 狙える相手がいない間は溜めたまま待つ(溜めていられる時間が過ぎれば自動で投げる)
    if(!KeepTarget(pick_up)) {
        Press(PadButton::A);
        return;
    }

    const bool aligned = TurnToTarget(pick_up);
    const bool just    = pick_up.IsJustTiming();
    if(aligned && use_just_ && just)
        return;    // 溜めきった瞬間に離す

    // ジャストを狙わないときは、届く強さになったら離す。溜めきるまでに向けなかったときは、向けたところで投げる
    const float reach = Length(Flat(aim_ - GetPosition())) * REACH_RATE;
    const float limit = pick_up.GetThrowRange(CHARGE_LIMIT);
    const float range = pick_up.GetThrowRange(pick_up.GetChargeRate());
    const bool  ready = use_just_ ? pick_up.GetChargeRate() >= 1.0f : range >= (std::min)(reach, limit);
    if(aligned && ready && !just)
        return;

    Press(PadButton::A);
}

void ComponentAIInput::UpdatePsychoAim(ComponentPickUp& pick_up)
{
    // 狙われた人が気づいて動けるよう、狙いを付けたまま少し待ってから放つ
    psycho_wait_ -= GetDeltaTime();

    // 力を溜める必殺技は、相手に届く強さになって、向き終わるまで押し続ける
    if(auto psycho = GetOwner()->GetComponent<ComponentPsycho>(); psycho && psycho->IsCharged()) {
        const bool  ready = KeepTarget(pick_up) && TurnToTarget(pick_up);
        const float reach = (std::min)(Length(Flat(aim_ - GetPosition())), pick_up.GetPsychoRange(1.0f));
        if(!ready || psycho_wait_ > 0.0f || pick_up.GetPsychoRange(pick_up.GetPsychoChargeRate()) < reach)
            Press(PadButton::RB);
        return;
    }

    if(!KeepTarget(pick_up))
        return;

    // 相手を追う必殺技は、カーソルが狙いたい相手に来るまで送る(その人が無敵で選べないときは、今の相手でよい)
    if(auto aimed = pick_up.GetAimTarget()) {
        auto target = target_.lock();
        if(aimed != target && ComponentPsycho::CanAimAt(*target))
            Tap(PadButton::Right);
        else if(psycho_wait_ <= 0.0f)
            Tap(PadButton::RB);
        return;
    }

    if(TurnToTarget(pick_up) && psycho_wait_ <= 0.0f)
        Tap(PadButton::RB);
}

void ComponentAIInput::GUI()
{
    __super::GUI();

    // GUI内に出現させる
    ImGui::Begin(GetOwner()->GetName().data());
    {
        ImGui::Separator();
        if(ImGui::TreeNode("AI Input")) {
            // 有効/無効
            bool enable = GetStatus(StatusBit::Enable);
            if(ImGui::Checkbox(u8"有効", &enable))
                SetStatus(StatusBit::Enable, enable);

            auto target = target_.lock();
            auto item   = item_.lock();
            ImGui::Text("Target: %s", target ? target->GetName().data() : "-");
            ImGui::Text("Item: %s", item ? item->GetName().data() : "-");
            ImGui::Text("Just: %d  Psycho: %d", use_just_, use_psycho_);

            // GUI上でオーナーから自分を削除します
            if(ImGui::Button(u8"削除"))
                GetOwner()->RemoveComponent(shared_from_this());

            ImGui::TreePop();
        }
    }
    ImGui::End();
}

CEREAL_REGISTER_TYPE(ComponentAIInput)
CEREAL_REGISTER_POLYMORPHIC_RELATION(Component, ComponentAIInput)
