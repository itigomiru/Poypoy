//---------------------------------------------------------------------------
//!	@file	ComponentAIInput.cpp
//! @brief	AI入力
//---------------------------------------------------------------------------
#include <Game/Component/ComponentAIInput.h>
#include <Game/PoyPoy_Player.h>
#include <Game/PoyPoy_ThrowableObject.h>
#include <Game/PoyPoy_Throwable.h>
#include "ComponentPickUp.h"
#include "ComponentStateIdleWalk.h"

#include <limits>

void ComponentAIInput::Init()
{
    __super::Init();

    SetName<Component>("AI Input");

    control_type_ = ControlType::AI;

    if(!target_.lock())
        target_ = SearchTarget();
}

void ComponentAIInput::PreUpdate()
{
    __super::PreUpdate();

    if(Scene::IsPause())
        return;

    if(!GetStatus(StatusBit::Enable))
        return;

    // クールダウンを減少させる
    if(throw_left_ > 0)
        throw_left_--;
    if(skill_left_ > 0)
        skill_left_--;
    if(defend_left_ > 0)
        defend_left_--;
    if(dodge_left_ > 0)
        dodge_left_--;
    if(pickup_left_ > 0)
        pickup_left_--;

    // 投擲後ポーズ中: 仮想キーを出力せず立ち止まる(idle)。明けたらターゲットを再選定して行動へ進む
    if(throw_pause_left_ > 0) {
        --throw_pause_left_;
        action_ = Action::Idle;
        UpdateKeys({});
        if(throw_pause_left_ == 0)
            target_ = SearchTarget();    // ポーズ明け: ランダム再選定
        return;
    }

    // 拾得直後を検知する(IsCarrying() が false→true になったフレームでポーズを始める)
    bool carrying = IsCarrying();
    if(carrying && !was_carrying_) {
        std::uniform_int_distribution<u32> pause_dist(pickup_pause_min_, pickup_pause_max_);
        pickup_pause_left_ = pause_dist(rng_);
    }
    was_carrying_ = carrying;

    // 拾得後ポーズ中: 仮想キーを出力せず立ち止まる(idle)。明けたらターゲットを再選定して行動へ進む
    if(pickup_pause_left_ > 0) {
        --pickup_pause_left_;
        action_ = Action::Idle;
        UpdateKeys({});
        if(pickup_pause_left_ == 0)
            target_ = SearchTarget();    // ポーズ明け: ランダム再選定
        return;
    }

    // ターゲットを取得(無効なら再選定)
    if(!IsTargetValid()) {
        target_ = SearchTarget();
    }
    auto target = GetTarget();

    // このフレームに押下する仮想キーのリスト
    std::vector<int> presses;

    if(target) {
        float  distance  = 0.0f;
        float3 to_target = GetTargetDirection(target, distance);
        float3 front     = GetFrontVector();
        bool   is_front  = (distance > 0.0f) ? ((float)dot(front, to_target) > 0.9f) : false;
        bool   in_attack = (distance <= attack_range_ && distance >= min_distance_);

        if(defend_left_ > 0 && key_defend_ != 0) {
            // 防御中
            action_ = Action::Defend;
            presses.push_back(key_defend_);
        }
        else if(dodge_left_ > 0) {
            // 回避中(横移動)
            action_ = Action::Dodge;
            if(key_dodge_ != 0)
                presses.push_back(key_dodge_);
            AddMoveKeys(presses, dodge_dir_);
        }
        else {
            // ターゲットが近い時に防御・回避を発動することがある
            if(distance <= attack_range_) {
                std::uniform_int_distribution<u32> percent(0, 99);
                if(key_defend_ != 0 && percent(rng_) < defend_percent_)
                    defend_left_ = defend_frames_;
                if(key_dodge_ != 0 && percent(rng_) < dodge_percent_) {
                    dodge_left_ = dodge_frames_;
                    float3 side = cross(to_target, {0, 1, 0});
                    dodge_dir_  = percent(rng_) < 50 ? side : -side;
                }
            }

            if(IsCarrying()) {
                // 投擲位置(投擲距離内かつ近すぎず、正面を向いている)を確保できているか
                // 近すぎると投げ物がターゲットを越えて飛び当たらないため、最小距離以上を要求する
                bool in_throw_spot = (distance >= throw_min_distance_ && distance <= throw_range_ && is_front);

                if(action_key_ != 0 && throw_left_ == 0 && in_throw_spot) {
                    // 投擲位置・クールダウン明け: ランダムな間隔で action キー(= 持ち上げ・投げと同じキー)を押して投げる
                    action_ = Action::Throw;
                    presses.push_back(action_key_);

                    std::uniform_int_distribution<u32> interval(throw_cd_min_, throw_cd_max_);
                    throw_left_ = interval(rng_);

                    // 投擲後: 一定時間停止してから次の行動へ進む(ポーズ明けにターゲットを再選定)
                    std::uniform_int_distribution<u32> pause_dist(throw_pause_min_, throw_pause_max_);
                    throw_pause_left_ = pause_dist(rng_);
                }
                else if(distance < throw_min_distance_) {
                    // 近すぎる: 投擲距離まで下がる(後退)して投げる
                    action_ = Action::Retreat;
                    AddMoveKeys(presses, -to_target);
                }
                else if(!in_throw_spot && distance > min_distance_) {
                    // 投擲位置まで接近(正面を向いていない場合も接近して向きを合わせる)
                    action_ = Action::Approach;
                    AddMoveKeys(presses, to_target);
                }
                else {
                    // 投擲位置を確保済み(クールダウン中): 距離を維持して投擲を待つ
                    action_ = Action::Idle;
                }
            }
            else if(HandlePickup(presses)) {
                // 誰も持っていない物がある: 近寄って拾う(接近・押下は HandlePickup が行う)
            }
            else if(key_skill_ != 0 && in_attack && is_front && distance <= skill_range_ && skill_left_ == 0) {
                // 手持ちなし・攻撃範囲内かつ正面: スキル
                action_ = Action::Skill;
                presses.push_back(key_skill_);
                skill_left_ = skill_cooldown_;
            }
            else if(distance < min_distance_ && distance > 0.0f) {
                // 近すぎる: 後退
                action_ = Action::Retreat;
                AddMoveKeys(presses, -to_target);
            }
            else {
                // 拾える物がなく近すぎでもない: 物待機(手ぶらのままターゲットへ走って行かない)
                action_ = Action::Idle;
            }
        }
    }
    else {
        // ターゲットがいない: 拾える物があればそちらに向かう
        if(!HandlePickup(presses))
            action_ = Action::Idle;
    }

    // 仮想キー入力を物理入力と同じ状態遷移で更新する
    UpdateKeys(presses);
}

ComponentAIInputPtr ComponentAIInput::SetTarget(ObjectPtr target)
{
    target_ = target;
    return std::dynamic_pointer_cast<ComponentAIInput>(shared_from_this());
}

ObjectPtr ComponentAIInput::GetTarget() const
{
    return target_.lock();
}

ComponentAIInputPtr ComponentAIInput::SetMoveKeys(int up, int down, int left, int right)
{
    key_up_    = up;
    key_down_  = down;
    key_left_  = left;
    key_right_ = right;
    return std::dynamic_pointer_cast<ComponentAIInput>(shared_from_this());
}

ComponentAIInputPtr ComponentAIInput::SetActionKeys(int attack, int defend, int dodge, int skill)
{
    SetActionKey(attack);    // 持ち上げ・投げと同じキー
    key_defend_ = defend;
    key_dodge_  = dodge;
    key_skill_  = skill;
    return std::dynamic_pointer_cast<ComponentAIInput>(shared_from_this());
}

ComponentAIInputPtr ComponentAIInput::SetRange(float attack_range, float min_distance, float skill_range)
{
    attack_range_ = attack_range;
    min_distance_ = min_distance;
    skill_range_  = skill_range;
    return std::dynamic_pointer_cast<ComponentAIInput>(shared_from_this());
}

ComponentAIInputPtr ComponentAIInput::SetCooldown(u32 throw_cd_min, u32 throw_cd_max)
{
    throw_cd_min_ = throw_cd_min;
    throw_cd_max_ = throw_cd_max;
    return std::dynamic_pointer_cast<ComponentAIInput>(shared_from_this());
}

//---------------------------------------------------------------------------
// 内部処理
//---------------------------------------------------------------------------
ObjectPtr ComponentAIInput::SearchTarget()
{
    auto owner = GetOwnerPtr();
    if(!owner)
        return nullptr;

    // ターゲットになる敵キャラを候補に集める(自分自身は除く)
    std::vector<ObjectPtr> candidates;

    for(auto& character : Scene::Object::GetArray<PoyPoy::Player>()) {
        if(!character || character.get() == owner.get())
            continue;

        // 死亡キャラは狙わない
        if(!character->IsAlive())
            continue;

        candidates.push_back(character);
    }

    if(candidates.empty())
        return nullptr;

    // 候補からランダムに一つ選ぶ
    std::uniform_int_distribution<size_t> pick(0, candidates.size() - 1);
    return candidates[pick(rng_)];
}

bool ComponentAIInput::IsCarrying() const
{
    auto owner = GetOwnerPtr();
    if(!owner)
        return false;

    auto pick_up = owner->GetComponent<ComponentPickUp>();
    // develop側は is_pickup_ 廃止・状態遷移(PickUpState)になったため保持判定を状態で行う
    return pick_up && pick_up->GetState() == ComponentPickUp::PickUpState::Holding;
}

bool ComponentAIInput::IsTargetValid() const
{
    auto target = GetTarget();
    if(!target)
        return false;

    // 死亡キャラはターゲットとして無効(削除済みなら lock できない)
    if(auto character = std::dynamic_pointer_cast<PoyPoy::Character>(target))
        return character->IsAlive();

    return true;
}

ObjectPtr ComponentAIInput::SearchPickupItem(float3& out_dir, float& out_distance) const
{
    out_dir      = {0, 0, 0};
    out_distance = std::numeric_limits<float>::max();

    auto owner = GetOwnerPtr();
    if(!owner)
        return nullptr;

    // 誰も持っていない投げ物を候補に集める
    // ThrowableObject だと Rock/Crate(Throwable直結) が漏れるため基底 Throwable で全種を対象にする
    std::vector<ObjectPtr> candidates;
    std::vector<float3>    dirs;

    for(auto& item : Scene::Object::GetArray<PoyPoy::Throwable>()) {
        if(!item || item.get() == owner.get())
            continue;

        // 誰かが所持中の物・飛翔中(投げて空中にある)の物は対象外
        if(auto throwable = item->GetComponent<ComponentThrowable>(); throwable && (throwable->IsHeld() || throwable->IsArmed()))
            continue;

        float3 dir = item->GetWorldTranslate() - owner->GetWorldTranslate();
        dir.y      = 0.0f;

        float distance = (float)length(dir);
        if(distance <= pickup_search_range_) {
            candidates.push_back(item);
            dirs.push_back(dir);
        }
    }

    if(candidates.empty())
        return nullptr;

    // 候補からランダムに一つ選ぶ
    std::uniform_int_distribution<size_t> pick(0, candidates.size() - 1);
    size_t index = pick(rng_);

    float3 dir = dirs[index];
    out_distance = (float)length(dir);
    if(out_distance > 0.0f)
        dir = normalize(dir);

    out_dir = dir;

    return candidates[index];
}

ObjectPtr ComponentAIInput::GetPickupItem()
{
    // 確保済みの物がまだ拾えるか確認(且在びず所持中でなく飛翔中でなければ維持)
    if(auto item = pickup_item_.lock()) {
        if(auto throwable = item->GetComponent<ComponentThrowable>(); throwable && !throwable->IsHeld() && !throwable->IsArmed())
            return item;
    }

    // 確保が無効的话ランダムに選び直す
    float3 dir;
    float  distance;
    pickup_item_ = SearchPickupItem(dir, distance);
    return pickup_item_.lock();
}

bool ComponentAIInput::HandlePickup(std::vector<int>& presses)
{
    if(IsCarrying())
        return false;

    // 拾い対象を確保する(既に確保且つ拾える物なら維持。無効ならランダムで選び直す)
    ObjectPtr item = GetPickupItem();
    if(!item)
        return false;

    float3 to_item  = item->GetWorldTranslate() - GetOwner()->GetWorldTranslate();
    to_item.y       = 0.0f;
    float  distance = (float)length(to_item);
    if(distance > 0.0f)
        to_item = normalize(to_item);

    action_ = Action::Pickup;

    if(distance > pickup_range_) {
        // 拾える距離まで接近
        AddMoveKeys(presses, to_item);
    }
    else if(action_key_ != 0 && pickup_left_ == 0) {
        // アクションキーで持ち上げる。実処理は ComponentPickUp が持つ
        presses.push_back(action_key_);
        pickup_left_ = pickup_cooldown_;
    }

    return true;
}

float3 ComponentAIInput::GetFrontVector() const
{
    auto owner = GetOwnerPtr();
    if(!owner)
        return {0, 0, -1};

    // モデルがある場合はモデルの前方(-Z軸)を前方とする
    if(auto mdl = owner->GetComponent<ComponentModel>()) {
        matrix m   = mdl->GetWorldMatrix();
        float3 vec = {-m._31, 0.0f, -m._33};
        if((float)length(vec) > 0.0f)
            return normalize(vec);
    }

    // モデルがない場合はオーナーの前方(-Z軸)を前方とする
    float3 vec = owner->GetWorldVectorAxisZ();
    vec.y      = 0.0f;
    if((float)length(vec) > 0.0f)
        return -normalize(vec);

    return {0, 0, -1};
}

float3 ComponentAIInput::GetTargetDirection(const ObjectPtr& target, float& distance) const
{
    auto owner = GetOwnerPtr();

    float3 dir = target->GetWorldTranslate() - owner->GetWorldTranslate();
    dir.y      = 0.0f;

    distance = (float)length(dir);
    if(distance > 0.0f)
        dir = normalize(dir);

    return dir;
}

void ComponentAIInput::AddMoveKeys(std::vector<int>& presses, const float3& dir) const
{
    auto owner = GetOwnerPtr();
    if(!owner || (float)length(dir) <= 0.0f)
        return;

    // 移動キーは ComponentStateIdleWalk が正。
    // IdleWalk が読まないキーIDを押しても反応しないため、
    // 読む側のキー設定と同じキーを押してやる
    int up    = key_up_;
    int down  = key_down_;
    int left  = key_left_;
    int right = key_right_;

    if(auto walk = owner->GetComponent<ComponentStateIdleWalk>()) {
        auto keys = walk->GetMoveKeys();
        up        = keys.up_;
        down      = keys.down_;
        left      = keys.left_;
        right     = keys.right_;
    }

    // 移動キーはオーナーのローカル軸で処理される(ComponentStateIdleWalkと同じ)
    // 欲しいワールド方向をローカル成分に変換してキーを選ぶ
    matrix mat = owner->GetMatrix();

    float lx = dot(dir, mat.axisX());
    float lz = dot(dir, mat.axisZ());

    if(lz < -0.1f)
        presses.push_back(up);
    if(lz > 0.1f)
        presses.push_back(down);
    if(lx > 0.1f)
        presses.push_back(left);
    if(lx < -0.1f)
        presses.push_back(right);
}

const char* ComponentAIInput::ActionName(Action action)
{
    switch(action) {
    case Action::Approach:
        return "接近";
    case Action::Retreat:
        return "後退";
    case Action::Pickup:
        return "拾取";
    case Action::Attack:
        return "攻撃";
    case Action::Throw:
        return "投擲";
    case Action::Defend:
        return "防御";
    case Action::Dodge:
        return "回避";
    case Action::Skill:
        return "スキル";
    default:
        return "待機";
    }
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

            // GUI上でオーナーから自分を削除します
            if(ImGui::Button(u8"削除"))
                GetOwner()->RemoveComponent(shared_from_this());

            auto target = GetTarget();

            float distance = 0.0f;
            if(target)
                (void)GetTargetDirection(target, distance);

            ImGui::Text(u8"ターゲット: %s", target ? target->GetName().data() : u8"なし");
            ImGui::Text(u8"距離: %.2f", distance);
            ImGui::Text(u8"行動: %s", ActionName(action_));
            ImGui::Text(u8"投擲CD残: %u / スキルCD残: %u", throw_left_, skill_left_);

            float3 pickup_dir{0, 0, 0};
            float  pickup_distance = 0.0f;
            bool   has_item        = SearchPickupItem(pickup_dir, pickup_distance) != nullptr;

            ImGui::Text(u8"拾具距離: %.2f / 手持ち: %s", has_item ? pickup_distance : 0.0f, IsCarrying() ? u8"有" : u8"無");
            ImGui::Text(u8"拾取CD残: %u", pickup_left_);

            ImGui::TreePop();
        }
    }
    ImGui::End();
}

CEREAL_REGISTER_TYPE(ComponentAIInput)
CEREAL_REGISTER_POLYMORPHIC_RELATION(Component, ComponentAIInput)
