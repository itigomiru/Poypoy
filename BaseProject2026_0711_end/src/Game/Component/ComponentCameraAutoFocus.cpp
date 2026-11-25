//---------------------------------------------------------------------------
//! @file   ComponentCameraAutoFocus.cpp
//! @brief  見下ろしカメラの自動追尾(注視点Zとfarをプレイヤーに合わせて自動調整)
//---------------------------------------------------------------------------
#include "ComponentCameraAutoFocus.h"
#include "ComponentCameraTopDown.h"
#include <System/Component/ComponentCamera.h>
#include <Game/PoyPoy_Character.h>
#include <System/ImGui.h>
#include <cmath>

void ComponentCameraAutoFocus::Init()
{
    __super::Init();

    // 高さとfarは毎フレーム自動計算するため何もしない
}

void ComponentCameraAutoFocus::Update()
{
    __super::Update();

    auto topdown = GetOwner()->GetComponent<ComponentCameraTopDown>();
    auto cam     = GetOwner()->GetComponent<ComponentCamera>();
    if(!topdown || !cam)
        return;

    // 生存中のキャラクター(プレイヤー)を集める
    auto   chars = Scene::GetObjectsPtr<PoyPoy::Character>();
    float  min_z = 1e9f;
    float  max_z = -1e9f;
    int    count = 0;
    for(auto& c : chars) {
        if(!c || !c->IsAlive())
            continue;
        float3 p = c->GetWorldMatrix().translate().xyz;
        if(p.z < min_z)
            min_z = p.z;
        if(p.z > max_z)
            max_z = p.z;
        count++;
    }
    if(count == 0)
        return;    // プレイヤーが誰もいない間は初期構図のまま

    // 見下ろし中心のZをプレイヤー同士の中央へ追従させる(x,yは固定基準)
    // 画面下=世界+Z側なので中央を+Zへずらし、最遠プレイヤーが画面下のUIに重ならないよう余裕を持つ
    float want_z = (min_z + max_z) * 0.5f + ui_bias_;
    topdown->SetFocusCenter(float3(base_center_.x, base_center_.y, want_z));

    // プレイヤー同士が遠くなったら高さを上げてカメラを引き、両方を画角に収める
    // (TopDownのGUIで高さを動かされた場合は、その値を新しい基準高さとして扱う)
    float cur_h = topdown->GetHeight();
    if(cur_h != last_height_)
        base_height_ = cur_h;
    float spread = max_z - min_z;
    if(spread < 0.0f)
        spread = 0.0f;
    float want_h = base_height_ + spread * spread_gain_;
    if(want_h > height_max_)
        want_h = height_max_;

    // 引き(高さ)は即時に跳ねず、なめらかによくする
    float f = smooth_zoom_ * GetDeltaTime60() / 60.0f;
    if(f > 1.0f)
        f = 1.0f;
    float new_h = last_height_ + (want_h - last_height_) * f;
    topdown->SetHeight(new_h);
    last_height_ = new_h;

    // farは高さ×倍率+余裕。高さを引き上げれば連動して奥まで見えるようにする
    // 遠景がクリップしないよう下限(far_min_)は維持
    float want_far = new_h * far_gain_ + margin_ + ui_bias_;
    if(want_far < far_min_)
        want_far = far_min_;
    if(want_far != far_) {
        far_ = want_far;
        cam->SetNearFar(near_z_, far_);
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

            ImGui::Text(u8"現在のfar: %.1f 高さ: %.1f", far_, last_height_);
            ImGui::DragFloat(u8"far下限", &far_min_, 1.0f, 100.0f, 10000.0f, "%.0f");
            ImGui::DragFloat(u8"far余裕", &margin_, 1.0f, 0.0f, 2000.0f, "%.0f");
            ImGui::DragFloat(u8"far倍率", &far_gain_, 0.05f, 1.0f, 10.0f, "%.2f");
            ImGui::DragFloat(u8"画面下UI余裕(Z+ずらし)", &ui_bias_, 1.0f, 0.0f, 200.0f, "%.0f");
            ImGui::DragFloat(u8"距離→高さ増分", &spread_gain_, 0.05f, 0.0f, 5.0f, "%.2f");
            ImGui::DragFloat(u8"高さ追従の滑らかさ", &smooth_zoom_, 0.05f, 0.05f, 20.0f, "%.2f");
            ImGui::DragFloat(u8"高さ上限", &height_max_, 1.0f, 50.0f, 2000.0f, "%.0f");

            ImGui::TreePop();
        }
    }
    ImGui::End();
}

CEREAL_REGISTER_TYPE(ComponentCameraAutoFocus)
CEREAL_REGISTER_POLYMORPHIC_RELATION(Component, ComponentCameraAutoFocus)
