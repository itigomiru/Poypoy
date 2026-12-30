//---------------------------------------------------------------------------
//!	@file	PoyPoy_Bomb.cpp
//! @brief	PoyPoy_Bomb
//---------------------------------------------------------------------------

#include "PoyPoy_Bomb.h"
#include "PoyPoy_HitFeel.h"
#include "PoyPoy_Params.h"
#include "Component/ComponentThrowable.h"
#include "Component/ComponentCrouch.h"
#include "Component/ComponentKnockback.h"
#include "Component/ComponentPsycho.h"
#include "PoyPoy_Character.h"
#include <System/Component/ComponentCollisionSphere.h>
#include <System/Graphics/DebugDraw3D.h>
#include <System/Graphics/NativeEffects.h>
#include <System/Scene.h>
#include <algorithm>
#include <utility>

namespace {
constexpr float CORE_RATE             = 0.6f;     //!< 半径に対する、炎の中で光る芯の大きさ
constexpr float GLASS_CORE_RATE       = 0.38f;    //!< 半径に対する、ガラス玉の中で光る芯の大きさ
constexpr float HIGHLIGHT_MARGIN      = 1.5f;     //!< 目立たせる球を本体より大きくする量
constexpr float HIGHLIGHT_RIM         = 4.0f;     //!< 目立たせる球の縁の濃さ
constexpr float FLAME_LIGHT_RANGE     = 5.0f;     //!< 炎が周りを照らす距離(半径の倍数)
constexpr float FLAME_LIGHT_POWER     = 3.0f;     //!< 炎が周りを照らす強さ
constexpr float GROUND_HEIGHT         = 0.0f;     //!< 地面の高さ(爆風のドームと地面の境目を光らせる用)
constexpr float TIME_BOMB_SCALE       = 5.0f;     //!< 時限爆弾の大きさ(半径)
constexpr float TIME_BOMB_PULSE_SIZE  = 0.15f;    //!< 時限爆弾が膨らむ割合
constexpr float TIME_BOMB_PULSE_SPEED = 20.0f;    //!< 時限爆弾が膨らむ速さ
constexpr DirectX::XMFLOAT3 FLAME_COLOR = {1.0f, 0.55f, 0.20f};    //!< 炎が周りを照らす色
constexpr DirectX::XMFLOAT3 BLUE_DOME = {0.25f, 0.62f, 1.0f};    //!< 青い爆風のドームの色
constexpr float FUSE_WAIT             = 0.01f;    //!< メテオで落としている間、これより短くしない残り時間(秒)

//! @brief ガラス玉の中で光る芯の大きさの倍率を取得
//! @return 半径に対する倍率(エフェクト無効時はガラス玉が描かれないので、芯を本体の大きさにする)
float GetGlassCoreRate()
{
    return NativeEffects::Enabled() ? GLASS_CORE_RATE : 1.0f;
}
}    // namespace

namespace PoyPoy {
//! @brief 初期化
//! @return 初期化終了
bool Bomb::Init()
{
    // コリジョン生成前に設計値を設定する(派生クラスが数値を変える)
    InitSettings();

    Super::Init();

    SetName(BombName());

    // カプセルコリジョンは原点が端にあるので、見た目の球を当たり判定の中心に合わせる
    if(auto mdl = GetComponent<ComponentModel>())
        mdl->SetTranslate({0.0f, GetHeight() * 0.5f, 0.0f});

    // 投げ物として実ヒット(オーバーラップ除く)したら爆発する
    if(auto throwable = GetComponent<ComponentThrowable>()) {
        std::weak_ptr<Bomb> weak = std::dynamic_pointer_cast<Bomb>(SharedThis());
        throwable->SetContactFunc([weak]() {
            if(auto self = weak.lock(); self && !self->exploded_) {
                auto th = self->GetComponent<ComponentThrowable>();
                // 投げて攻撃判定がONのものだけが着弾で爆発する(設置状態は爆発しない)
                if(th && th->IsArmed())
                    self->Explode();
            }
        });
    }

    return true;
}

//! @brief 更新(誘爆予約の残り時間を進める。予約が尽きたら継承リストで爆発する)
void Bomb::Update()
{
    Super::Update();

    if(!exploded_ && !emerging_)
        UpdateFlame();

    if(exploded_ || chain_left_ < 0.0f)
        return;

    chain_left_ -= GetDeltaTime();
    if(chain_left_ > 0.0f)
        return;

    // 予約時刻到来。元爆風の当たり済みリストを受け継いで爆発する
    Explode(pending_victims_);
}

//! @brief 見た目の中心の取得(カプセルコリジョンの中心と同じ)
float3 Bomb::GetBodyCenter() const
{
    const matrix world = GetWorldMatrix();
    return world.translate() + normalize(float3(world._21, world._22, world._23)) * (GetHeight() * 0.5f);
}

//! @brief 爆弾を包む炎を、今の位置へ追従させる
void Bomb::UpdateFlame()
{
    const float3            translate = GetBodyCenter();
    const DirectX::XMFLOAT3 pos(translate.x, translate.y, translate.z);

    // シーンが切り替わると再生中のエフェクトは全部消えるので、消えていたら出し直す
    if(!NativeEffects::IsPlaying(flame_)) {
        static const int orb   = NativeEffects::LoadPreset("fireorb");      // 全体が炎
        static const int shell = NativeEffects::LoadPreset("fireshell");    // 本体の表面から立つ炎
        flame_                 = NativeEffects::Play(has_body_ ? shell : orb, pos, GetRadius());
    }
    NativeEffects::SetPosition(flame_, pos);
}

//! @brief 描画(本体のガラス玉)
void Bomb::Draw()
{
    Super::Draw();

    const bool highlight = std::exchange(highlight_, false);
    if(exploded_)
        return;

    const float3 pos = GetBodyCenter();
    if(highlight) {
        SphereLook ring;
        ring.center = DirectX::XMFLOAT3(pos.x, pos.y, pos.z);
        ring.radius = GetRadius() * body_scale_ + HIGHLIGHT_MARGIN;
        ring.color  = DirectX::XMFLOAT3(highlight_color_.x, highlight_color_.y, highlight_color_.z);
        ring.body   = 0.0f;
        ring.rim    = HIGHLIGHT_RIM;
        NativeEffects::DrawSphere(ring);
    }

    if(emerging_ && !emerge_visible_)
        return;
    NativeEffects::DrawLight({DirectX::XMFLOAT3(pos.x, pos.y, pos.z), GetRadius() * FLAME_LIGHT_RANGE, FLAME_COLOR, FLAME_LIGHT_POWER});
    if(!has_body_)
        return;

    SphereLook   glass;
    glass.center    = DirectX::XMFLOAT3(pos.x, pos.y, pos.z);
    glass.radius    = GetRadius() * body_scale_;
    glass.color     = DirectX::XMFLOAT3(1.0f, 0.64f, 0.32f);    // 薄いオレンジ
    glass.body      = 0.30f;
    glass.rim       = 0.70f;
    glass.highlight = 1.0f;
    if(emerging_)
        glass.clipAbove = emerge_height_;
    NativeEffects::DrawSphere(glass);
}

//! @brief 拾えることが分かるように目立たせる(炎とガラス玉を包む球を光らせる)
void Bomb::Highlight(const float3& color)
{
    // エフェクト無効時は球を描けないので、ほかの投げ物と同じ縁取りにする
    if(!NativeEffects::Enabled()) {
        Super::Highlight(color);
        return;
    }
    highlight_color_ = color;
    highlight_       = true;
}

//! @brief 魔法陣から抜け出してくる途中の見た目にする
void Bomb::SetEmerging(float height, bool visible)
{
    Super::SetEmerging(height, visible);
    emerging_       = true;
    emerge_visible_ = visible;
    emerge_height_  = height;
}

//! @brief 魔法陣から抜け出し終わって、いつもの見た目に戻す
void Bomb::FinishEmerging()
{
    Super::FinishEmerging();
    emerging_ = false;
}

//! @brief 終了(炎を消す)
void Bomb::Exit()
{
    NativeEffects::Stop(flame_);
    flame_ = -1;

    Super::Exit();
}

//! @brief 誘爆の予約(爆風に当たったら chain_delay_ 秒待ってから爆発する。
//!        爆風は数フレーム当たり続けるので、予約済みなら再予約しない)
void Bomb::ChainDetonate(const std::shared_ptr<std::vector<void*>>& chain_victims)
{
    if(exploded_ || chain_left_ >= 0.0f)
        return;

    chain_left_      = chain_delay_;
    pending_victims_ = chain_victims;
}

//! @brief Params.ini の値の読み込み(爆風の半径も読む)
void Bomb::LoadBombParams(const char* section)
{
    LoadParams(section);
    SetBlastRadius(Params::Get(section, "BlastRadius", blast_radius_, 0.1f));
}

//! @brief 設計値の設定(重くて跳ねにくい。爆発するのでバウンドは抑える)
void Bomb::InitSettings()
{
    // 見た目は薄いオレンジのガラス玉(Drawで描く)。中で芯が光り、UpdateFlameで表面から炎を出す
    SetModelPath("data/Game/Models/Primitive/FireOrb.x");
    SetModelScale(4.0f * GetGlassCoreRate());
    SetRadius(4.0f);
    SetHeight(12.0f);
    SetThrowSpeed(45.0f);
    SetWeight(30.0f);
    SetBounce(0.15f);
    SetFriction(20.0f);
    SetGravityAccel(98.0f);
    SetSpin(120.0f);
    SetDamage(30.0f);     // 爆風ダメージ(しゃがみ中は倍率軽減)
    SetLiftTime(3.0f);    // 投げてすぐ着弾爆発するので短く持つ
    SetMeteorRadius(30.0f);
    LoadBombParams("Bomb");    // Params.ini の値で上書きする
}

//! @brief 設計値の設定(標準のボムから小さい分だけ上書き)
void SmallBomb::InitSettings()
{
    Super::InitSettings();

    // 小さい方は本体のない炎のオーブにして、大きい爆弾と見分けられるようにする
    has_body_ = false;
    SetModelScale(2.5f * CORE_RATE);
    SetRadius(2.5f);
    SetHeight(8.0f);
    SetThrowSpeed(55.0f);    // 軽いので標準より速めに飛ばす
    SetWeight(15.0f);
    SetDamage(15.0f);
    SetLiftTime(4.0f);
    SetBlastRadius(25.0f);
    SetMeteorRadius(20.0f);
    LoadBombParams("SmallBomb");    // Params.ini の値で上書きする
}

//! @brief 設計値の設定(標準のボムから爆風を大きくする)
void TimeBomb::InitSettings()
{
    Super::InitSettings();

    SetModelScale(TIME_BOMB_SCALE * GetGlassCoreRate());
    SetRadius(TIME_BOMB_SCALE);
    SetDamage(35.0f);
    SetLiftTime(-1.0f);    // 導火線が時間制限の代わりになる
    SetBlastRadius(60.0f);
    SetMeteorRadius(36.0f);
    LoadBombParams("TimeBomb");    // Params.ini の値で上書きする
    fuse_left_ = Params::Get("TimeBomb", "Fuse", fuse_left_, 0.1f);
}

//! @brief 更新(導火線の残り時間を進め、点滅させる)
void TimeBomb::Update()
{
    Super::Update();

    fuse_left_ -= GetDeltaTime();
    // メテオで落としている間に時間が切れたら、地面に着くまで待つ
    auto shot = GetComponent<ComponentPsychoShot>();
    if(shot && shot->IsMeteor())
        fuse_left_ = (std::max)(fuse_left_, FUSE_WAIT);
    if(fuse_left_ <= 0.0f) {
        Explode();
        return;
    }

    // 膨らんだり縮んだりして爆発が近いことを知らせる(残り時間が少ないほど速い)
    if(auto mdl = GetComponent<ComponentModel>()) {
        const float speed = TIME_BOMB_PULSE_SPEED / (fuse_left_ + 0.5f);
        body_scale_       = 1.0f + TIME_BOMB_PULSE_SIZE * sinf(fuse_left_ * speed);
        mdl->SetScaleAxisXYZ(TIME_BOMB_SCALE * GetGlassCoreRate() * body_scale_);
    }
}

//! @brief 爆発処理(一瞬大きい球コリジョンの爆風を発生させて消える)
void Bomb::Explode(const std::shared_ptr<std::vector<void*>>& chain_victims)
{
    // 誘爆や当たり多重で複数回呼ばれても一回だけ爆発する
    if(exploded_)
        return;
    exploded_  = true;
    float3 pos = GetWorldMatrix().translate();

    // 爆風(一瞬だけ大きい球コリジョン。ダメージとノックバックはBlast側が処理/投げ主は除外/爆弾はノックバック2倍)
    // 誘爆の爆風は元爆風の当たり済みリストを共有するので、同じキャラにダメージが二重にかからない
    auto throwable = GetComponent<ComponentThrowable>();
    Blast::Spawn(pos, blast_radius_, GetDamage() * (throwable ? throwable->GetDamageRate() : 1.0f), throwable ? throwable->GetThrower() : std::weak_ptr<Object>{}, GetKnockbackScale(), chain_victims, blast_color_);
    if(auto shot = GetComponent<ComponentPsychoShot>(); shot && shot->IsBomber())
        HitFeel::OnPsychoBlast();

    // 爆発した爆弾は消える
    Scene::Object::Release(SharedThis());
}

//! @brief 爆風を発生させる(指定位置に指定半径の球コリジョンを作り、数フレームで消える)
std::shared_ptr<Blast> Blast::Spawn(const float3& pos, float radius, float damage, const std::weak_ptr<Object>& thrower, float knockback_scale,
                                    const std::shared_ptr<std::vector<void*>>& chain_victims, BlastColor color)
{
    auto blast              = Scene::Object::Create<Blast>();
    blast->radius_          = radius;
    blast->damage_          = damage;
    blast->thrower_         = thrower;
    blast->knockback_scale_ = knockback_scale;
    // 誘爆の爆風は元爆風と同じ当たり済みリストを共有する(同一連鎖でダメージの二重掛け防止)
    blast->victims_         = chain_victims ? chain_victims : std::make_shared<std::vector<void*>>();

    // 半径はInitの時点では未知なのでここで設定する
    if(auto sphere = blast->GetComponent<ComponentCollisionSphere>())
        sphere->SetRadius(radius);

    blast->SetTranslate(pos);
    HitFeel::OnBlast(damage);

    // 当たる範囲いっぱいまで広がる炎と煙、範囲を示す半透明のドーム
    static const int        smoke      = NativeEffects::LoadPreset("blastsmoke");
    static const int        fire       = NativeEffects::LoadPreset("fireblast");
    static const int        smoke_blue = NativeEffects::LoadPreset("blastsmoke_blue");
    static const int        fire_blue  = NativeEffects::LoadPreset("fireblast_blue");
    const bool              blue       = color == BlastColor::Blue;
    const DirectX::XMFLOAT3 center(pos.x, pos.y, pos.z);
    NativeEffects::Play(blue ? smoke_blue : smoke, center, radius);
    NativeEffects::Play(blue ? fire_blue : fire, center, radius);
    if(blue)
        NativeEffects::PlayDome(center, radius, GROUND_HEIGHT, BLUE_DOME);
    else
        NativeEffects::PlayDome(center, radius, GROUND_HEIGHT);
    return blast;
}

//! @brief 初期化(大きい球コリジョンを生成する)
//! @return 初期化終了
bool Blast::Init()
{
    Super::Init();

    SetName("Blast");

    // キャラ体躯とボムにはオーバーラップ(物理的に押し合わず当たりコールバックだけ発火)で検出する。
    // ボムを検出することで爆風がボムに当たった誘爆ができる。
    // ノックバック受け(ENEMY/hits=THROWABLE)や拾得判定(PLAYER/hits=THROWABLE)は対象外なので影響しない
    AddComponent<ComponentCollisionSphere>()
        ->SetCollisionGroup(ComponentCollision::CollisionGroup::ETC)
        ->SetHitCollisionGroup((u32)ComponentCollision::CollisionGroup::PLAYER | (u32)ComponentCollision::CollisionGroup::ENEMY |
                                (u32)ComponentCollision::CollisionGroup::THROWABLE)
        ->SetOverlapCollisionGroup((u32)ComponentCollision::CollisionGroup::PLAYER | (u32)ComponentCollision::CollisionGroup::ENEMY |
                                    (u32)ComponentCollision::CollisionGroup::THROWABLE);

    return true;
}

//! @brief 更新(短時間後に消える)
void Blast::Update()
{
    Super::Update();

    life_left_ -= GetDeltaTime();
    if(life_left_ <= 0.0f)
        Scene::Object::Release(SharedThis());
}

//! @brief 描画(炎のエフェクトが使えないときだけ、範囲を示す球を表示する)
void Blast::Draw()
{
    if(NativeEffects::Enabled())
        return;
    DebugDraw3D::WireSphere(cast(GetTranslate()), radius_, 16, GetColor(255, 150, 0), GetColor(255, 150, 0), TRUE);
}

//! @brief 当たり処理(当たったCharacterへダメージとノックバックを適用、当たったBombは誘爆)
void Blast::OnHit(const ComponentCollision::HitInfo& hit_info)
{
    if(!hit_info.hit_ || !hit_info.hit_collision_)
        return;

    auto owner = hit_info.hit_collision_->GetOwnerPtr();

    // 爆風がボムに当たったら誘爆を予約する(即爆発ではなく少し待ってから爆発/同じ当たり済みリストを渡す/Explode側で一回だけ爆発)
    if(auto bomb = std::dynamic_pointer_cast<Bomb>(owner)) {
        bomb->ChainDetonate(victims_);
        return;
    }

    // キャラクターのみ対象(地面や壁はグループ設定で当たらない)
    auto character = std::dynamic_pointer_cast<Character>(owner);
    if(!character || !character->IsAlive() || character->IsDying())
        return;

    // 投げ主は爆風の影響を受けない
    if(auto thrower = thrower_.lock(); thrower && thrower == owner)
        return;

    // 無敵時間中・前転回避中の相手にはダメージも与えない(爆弾の直撃直後だけは爆風ダメージを通す)
    auto knock = character->GetComponent<ComponentKnockback>();
    if(knock && knock->IsBlastInvincible())
        return;

    // 球は数フレーム重なり続けるので、同じ爆風連鎖で対象ごとに一回だけ適用する(誘爆先ともリスト共有)
    void* id = character.get();
    if(std::find(victims_->begin(), victims_->end(), id) != victims_->end())
        return;
    victims_->push_back(id);
    if(auto source = source_.lock())
        source->Shatter();

    // ダメージ(しゃがみ中は倍率軽減/HP0ならダウン体になる)
    float damage = damage_;
    if(auto crouch = character->GetComponent<ComponentCrouch>(); crouch && crouch->IsCrouching())
        damage *= crouch->GetDamageScale();
    character->ApplyDamage(damage);

    // 当てた回数を投げ主の得点に加える
    if(auto attacker = std::dynamic_pointer_cast<Character>(thrower_.lock()))
        attacker->AddDirectHit();

    // 吹き飛ばし(しゃがみ・無敵時間の判定はComponentKnockback側で行う/爆弾由来の爆風は倍率2倍)。この爆風で倒れた体も飛ばす
    if(knock)
        knock->KnockBack(character->GetWorldMatrix().translate() - GetWorldMatrix().translate(), knockback_scale_);
}

}    // namespace PoyPoy
