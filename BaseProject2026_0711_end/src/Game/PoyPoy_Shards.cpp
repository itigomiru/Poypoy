//---------------------------------------------------------------------------
//!	@file	PoyPoy_Shards.cpp
//! @brief	PoyPoy_Shards
//---------------------------------------------------------------------------

#include "PoyPoy_Params.h"
#include "PoyPoy_Shards.h"
#include <System/Component/ComponentModel.h>
#include <System/Graphics/NativeEffects.h>
#include <algorithm>
#include <random>

namespace PoyPoy {
namespace {
const Param PIECES("Shards", "Pieces", 7.0f, 0.0f, 50.0f);    //!< 破片の数
const Param SCALE_MIN("Shards", "ScaleMin", 0.22f, 0.01f);    //!< 破片の大きさ(元のモデルに対する倍率)の下限
const Param SCALE_MAX("Shards", "ScaleMax", 0.42f, 0.01f);    //!< 破片の大きさの上限
const Param SPEED_SIDE("Shards", "SpeedSide", 26.0f);    //!< 横へ飛び散る速さ(1秒あたりの距離)
const Param SPEED_UP("Shards", "SpeedUp", 30.0f);    //!< 上へ跳ねる速さの上限
constexpr float GRAVITY      = 80.0f;    //!< 破片の重力加速度
constexpr float SPIN_SPEED   = 9.0f;     //!< 破片の回る速さ(ラジアン/秒)
const Param LIFE_TIME("Shards", "LifeTime", 0.9f, 0.05f);    //!< 消えるまでの時間(秒)
constexpr float SHRINK_TIME  = 0.35f;    //!< 消える前に縮んでいく時間(秒)
constexpr float GROUND_Y     = 1.0f;     //!< 破片が止まる高さ
const Param DUST_RATE("Shards", "DustRate", 1.8f, 0.1f);    //!< 土煙の広がり(投げ物の半径に対する倍率)
}    // namespace

//! @brief 投げ物の今の場所から破片を散らす
void Shards::Spawn(const Throwable& item)
{
    static std::mt19937 rng{std::random_device{}()};
    std::uniform_real_distribution<float> unit(0.0f, 1.0f);
    std::uniform_real_distribution<float> side(-1.0f, 1.0f);

    const auto   foot   = item.GetFootprint();
    const float3 center = (foot.start + foot.end) * 0.5f;

    static const int dust = NativeEffects::LoadPreset("landdust");
    NativeEffects::Play(dust, DirectX::XMFLOAT3(center.x, center.y, center.z), foot.radius * DUST_RATE);

    if(item.GetModelPath().empty())
        return;

    auto shards = Scene::Object::Create<Shards>();
    shards->SetName("Shards");
    const int pieces = static_cast<int>(PIECES);
    for(int i = 0; i < pieces; ++i) {
        // 長い物は、端から端まで全体が砕けて見えるように並べる
        const float  rate  = (i + 0.5f) / pieces;
        const float  angle = unit(rng) * 360.0f * DegToRad;
        const float3 out   = float3(cosf(angle), 0.0f, sinf(angle));

        Piece piece;
        piece.pos      = foot.start + (foot.end - foot.start) * rate + out * (foot.radius * 0.4f);
        piece.velocity = out * (SPEED_SIDE * (0.4f + 0.6f * unit(rng))) + float3(0.0f, SPEED_UP * (0.4f + 0.6f * unit(rng)), 0.0f);
        piece.axis     = normalize(float3(side(rng), 0.3f, side(rng)));
        piece.angle    = angle;
        piece.scale    = item.GetModelScale() * (SCALE_MIN + (SCALE_MAX - SCALE_MIN) * unit(rng));
        piece.model    = shards->AddComponent<ComponentModel>(item.GetModelPath());
        shards->pieces_.push_back(piece);
    }
    shards->ApplyPose();
}

//! @brief 更新
void Shards::Update()
{
    Super::Update();

    const float dt = GetDeltaTime();
    time_ += dt;
    if(time_ >= LIFE_TIME) {
        Scene::Object::Release(SharedThis());
        return;
    }

    for(auto& piece : pieces_) {
        piece.velocity += float3(0.0f, -GRAVITY * dt, 0.0f);
        piece.pos      += piece.velocity * dt;
        if((float)piece.pos.y <= GROUND_Y) {
            piece.pos.y    = GROUND_Y;
            piece.velocity = float3(0.0f, 0.0f, 0.0f);
        }
        else
            piece.angle += SPIN_SPEED * dt;
    }
    ApplyPose();
}

//! @brief 破片の位置・回転・大きさを見た目へ反映する
void Shards::ApplyPose()
{
    const float shrink = std::clamp((LIFE_TIME - time_) / SHRINK_TIME, 0.01f, 1.0f);
    for(auto& piece : pieces_) {
        if(auto model = piece.model.lock())
            model->SetMatrix(mul(mul(matrix::scale(piece.scale * shrink), matrix::rotateAxis(piece.axis, piece.angle)), matrix::translate(piece.pos)));
    }
}
}    // namespace PoyPoy
