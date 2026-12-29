//---------------------------------------------------------------------------
//! @file   ComponentCameraAutoFocus.cpp
//! @brief  見下ろしカメラの自動追尾(全員が画面に収まる一番近い位置を計算する)
//---------------------------------------------------------------------------
#include "ComponentCameraAutoFocus.h"
#include "ComponentCameraTopDown.h"
#include "ComponentPickUp.h"
#include <System/Component/ComponentCamera.h>
#include <Game/PoyPoy_Character.h>
#include <Game/PoyPoy_HitFeel.h>
#include <Game/PoyPoy_Params.h>
#include <System/ImGui.h>
#include <algorithm>
#include <cfloat>
#include <cmath>

namespace {
const PoyPoy::Param DISTANCE_MIN("Camera", "DistanceMin", 150.0f, 10.0f);    //!< 一番近づいたときの距離
const PoyPoy::Param DISTANCE_MAX("Camera", "DistanceMax", 600.0f, 10.0f);    //!< 一番離れたときの距離
const PoyPoy::Param MARGIN_TOP("Camera", "MarginTop", 30.0f, 0.0f, 300.0f);          //!< 画面の上の余白(1280x720基準)
const PoyPoy::Param MARGIN_BOTTOM("Camera", "MarginBottom", 150.0f, 0.0f, 300.0f);    //!< 画面の下の余白(下の枠に隠れない高さ。1280x720基準)
const PoyPoy::Param MARGIN_SIDE("Camera", "MarginSide", 70.0f, 0.0f, 500.0f);        //!< 画面の左右の余白(1280x720基準)
const PoyPoy::Param ZOOM_OUT("Camera", "ZoomOutSpeed", 6.0f);     //!< 引く速さ(大きいほど速い)
const PoyPoy::Param ZOOM_IN("Camera", "ZoomInSpeed", 1.5f);       //!< 寄る速さ(引くより遅くして、画面が行ったり来たりしないようにする)
const PoyPoy::Param FOLLOW_SPEED("Camera", "FollowSpeed", 6.0f);    //!< 中心を追う速さ(大きいほど速い)

const PoyPoy::Param CLOSE_DISTANCE("Camera", "CloseUpDistance", 85.0f, 40.0f);    //!< 勝者に寄ったときの距離
const PoyPoy::Param CLOSE_PITCH("Camera", "CloseUpPitch", 12.0f, 8.0f, 80.0f);    //!< 勝者に寄ったときの、見下ろす角度(度)
constexpr float CLOSE_HEIGHT = 11.0f;     //!< 勝者に寄ったときに画面の中央にする、足元からの高さ(下の枠に足が隠れないよう低めにする)
constexpr float CLOSE_SPEED = 3.5f;       //!< 勝者に寄る速さ(大きいほど速い)

constexpr float SCREEN_W    = 1280.0f;    //!< 余白の基準にする画面の幅
constexpr float SCREEN_H    = 720.0f;     //!< 余白の基準にする画面の高さ
constexpr float BODY_HEIGHT = 36.0f;      //!< 画面に収める、足元からの高さ(頭の上の番号まで)
constexpr float NEAR_Z      = 1.0f;       //!< 描画する一番近い距離
constexpr float FAR_MIN     = 2000.0f;    //!< 描画する一番遠い距離の下限(遠景が切れないようにする)
constexpr float FAR_RATE    = 3.5f;       //!< カメラまでの距離に対する、描画する一番遠い距離の倍率
constexpr float FAR_MARGIN  = 400.0f;     //!< 描画する一番遠い距離に足す余裕

//! 画面の1方向(横か縦)で、全部の点が収まるカメラの位置の範囲
struct Range
{
    float plus;                //!< 画面の正の側(右か上)に見える幅(奥行き1に対して)
    float minus;               //!< 画面の負の側(左か下)に見える幅(奥行き1に対して)
    float low  = -FLT_MAX;     //!< 正の側の端の点から決まる下限
    float high = FLT_MAX;      //!< 負の側の端の点から決まる上限

    //! @brief 収める点を加える
    void Add(float pos, float depth)
    {
        low  = (std::max)(low, pos - plus * depth);
        high = (std::min)(high, pos + minus * depth);
    }
    //! @brief 全部の点が収まる、一番前の奥行き
    float FrontDepth() const { return (high - low) / (plus + minus); }
    //! @brief 指定した奥行きにカメラを置くときの、両端の余りが同じになる位置
    float Center(float depth) const { return (low + high) * 0.5f + Slope() * depth; }
    //! @brief 奥行きを1進めたときに Center() が変わる量
    float Slope() const { return (plus - minus) * 0.5f; }
};

//! @brief 今の値を目標へなめらかに近づける割合(フレームレートが変わっても同じ速さになる)
float SmoothRate(float speed, float dt)
{
    return 1.0f - expf(-speed * dt);
}
}    // namespace

std::vector<float3> ComponentCameraAutoFocus::CollectPoints() const
{
    std::vector<float3> points;
    for(auto& character : Scene::Object::GetArray<PoyPoy::Character>()) {
        if(!character->IsAlive())
            continue;
        const float3 pos = character->GetWorldMatrix().translate();
        points.push_back(float3(pos.x, 0.0f, pos.z));
        points.push_back(float3(pos.x, BODY_HEIGHT, pos.z));

        // 投げる力を溜めている間は、落ちる場所も見えるようにする
        float3 aim;
        if(auto pick_up = character->GetComponent<ComponentPickUp>(); pick_up && pick_up->GetAimPoint(&aim))
            points.push_back(aim);
    }
    return points;
}

void ComponentCameraAutoFocus::Update()
{
    __super::Update();

    auto topdown = GetOwner()->GetComponent<ComponentCameraTopDown>();
    auto cam     = GetOwner()->GetComponent<ComponentCamera>();
    if(!topdown || !cam)
        return;

    // 攻撃が当たったときの揺れ。引いていても寄っていても、画面では同じ幅に見えるようにする
    const float  tan_y = tanf(cam->GetFovy() * 0.5f * DegToRad);
    const float2 shake = PoyPoy::HitFeel::GetShake();
    topdown->SetShake(float2(shake.x, shake.y) * (2.0f * tan_y / SCREEN_H));

    // 試合が決まったら、勝者だけを正面の低い所から大きく映す
    if(auto target = close_up_.lock()) {
        const float  rate = SmoothRate(CLOSE_SPEED, GetDeltaTime());
        const float3 pos  = target->GetWorldMatrix().translate();
        distance_        += (CLOSE_DISTANCE - distance_) * rate;
        topdown->SetPitch(topdown->GetPitch() + (CLOSE_PITCH - topdown->GetPitch()) * rate);
        topdown->SetFocusCenter(pos + float3(0.0f, CLOSE_HEIGHT, 0.0f));
        topdown->SetHeight(distance_);
        topdown->SetSmooth(CLOSE_SPEED);
        return;
    }

    const auto points = CollectPoints();
    if(points.empty())
        return;    // 誰もいない間は、今の構図のまま

    // カメラの向きは変わらないので、向きに沿った3つの軸(右・上・奥)で位置を考える
    const float  pitch = topdown->GetPitch() * DegToRad;
    const float  yaw   = topdown->GetScreenYaw() * DegToRad;
    const float3 screen_up(sinf(yaw), 0.0f, cosf(yaw));
    const float3 front = screen_up * cosf(pitch) + float3(0.0f, -sinf(pitch), 0.0f);
    const float3 up    = screen_up * sinf(pitch) + float3(0.0f, cosf(pitch), 0.0f);
    const float3 right = cross(up, front);

    // 余白を除いた画面の端が、奥行き1に対してどれだけ離れて見えるか
    const float tan_x = tan_y * cam->GetAspectRatio();
    const float side  = tan_x * (1.0f - 2.0f * MARGIN_SIDE / SCREEN_W);
    Range       range_x{side, side};
    Range       range_y{tan_y * (1.0f - 2.0f * MARGIN_TOP / SCREEN_H), tan_y * (1.0f - 2.0f * MARGIN_BOTTOM / SCREEN_H)};
    for(const auto& point : points) {
        const float depth = dot(point, front);
        range_x.Add(dot(point, right), depth);
        range_y.Add(dot(point, up), depth);
    }

    // カメラの高さは奥行きに比例して変わるので、地面までの距離と奥行きは互いに求められる
    const float base     = up.y * range_y.Center(0.0f);
    const float slope    = up.y * range_y.Slope() + front.y;
    auto        distance = [&](float depth) { return -(base + slope * depth) / front.y; };
    auto        depth_of = [&](float length) { return (-front.y * length - base) / slope; };

    // 引くときは速く、寄るときはゆっくり動かす
    need_             = distance((std::min)(range_x.FrontDepth(), range_y.FrontDepth()));
    const float want  = std::clamp(need_, DISTANCE_MIN.Get(), (std::max)(DISTANCE_MIN.Get(), DISTANCE_MAX.Get()));
    const float speed = want > distance_ ? ZOOM_OUT : ZOOM_IN;
    distance_         = started_ ? distance_ + (want - distance_) * SmoothRate(speed, GetDeltaTime()) : want;

    // 今の距離で、余りが上下左右で同じになる位置に置く
    const float  depth  = depth_of(distance_);
    const float3 camera = right * range_x.Center(depth) + up * range_y.Center(depth) + front * depth;
    topdown->SetFocusCenter(camera + front * distance_);
    topdown->SetHeight(distance_);
    topdown->SetSmooth(FOLLOW_SPEED);
    if(!started_) {
        started_ = true;
        topdown->SnapToFocus();
    }

    // 引いたぶん奥まで描く
    const float want_far = (std::max)(distance_ * FAR_RATE + FAR_MARGIN, FAR_MIN);
    if(want_far != far_) {
        far_ = want_far;
        cam->SetNearFar(NEAR_Z, far_);
    }
}

void ComponentCameraAutoFocus::GUI()
{
    __super::GUI();

    // GUI内に出現させる
    ImGui::Begin(GetOwner()->GetName().data());
    {
        ImGui::Separator();
        if(ImGui::TreeNode(u8"自動追尾カメラ")) {
            // GUI上でオーナーから自分を削除します
            if(ImGui::Button(u8"削除"))
                GetOwner()->RemoveComponent(shared_from_this());

            ImGui::Text(u8"距離: %.1f (全員を収めるのに必要: %.1f) far: %.1f", distance_, need_, far_);
            ImGui::Text(u8"余白と速さは data/Game/Params.ini の [Camera] で調整します");

            ImGui::TreePop();
        }
    }
    ImGui::End();
}

CEREAL_REGISTER_TYPE(ComponentCameraAutoFocus)
CEREAL_REGISTER_POLYMORPHIC_RELATION(Component, ComponentCameraAutoFocus)
