//---------------------------------------------------------------------------
//! @file   ComponentCameraAutoFocus.h
//! @brief  見下ろしカメラの自動追尾(全員が画面に収まる一番近い位置を計算する)
//---------------------------------------------------------------------------
#pragma once
#include <System/Scene.h>
#include <System/Component/Component.h>
#include <System/VectorMath.h>
#include <vector>

USING_PTR(ComponentCameraAutoFocus);

//! @brief ComponentCameraTopDown に重ねる自動追尾コンポーネント。
//!        生存中のキャラクター全員と、投げる人が狙っている着地点が、画面の端や下の枠に
//!        隠れずに収まる一番近い位置を計算して、注視点とカメラまでの距離を動かす。
//!        TopDown と ComponentCamera と同じオーナーに AddComponent して使う(余白や速さは Params.ini の [Camera])。
class ComponentCameraAutoFocus : public Component
{
public:
    BP_COMPONENT_DECL(ComponentCameraAutoFocus, u8"自動追尾カメラ");

    void Update() override;

    void GUI() override;

    //! @brief 1人だけを大きく映す(試合が決まったあと、勝者に寄る)
    //! @param target 映すキャラクター
    void CloseUp(const std::weak_ptr<Object>& target) { close_up_ = target; }

private:
    //! @brief 画面に収める点を集める
    //! @return 点の一覧(生存者がいなければ空)
    std::vector<float3> CollectPoints() const;

    std::weak_ptr<Object> close_up_;    //!< 大きく映すキャラクター(空なら全員を映す)

    float distance_ = 0.0f;       //!< 今のカメラまでの距離
    float need_     = 0.0f;       //!< 全員を収めるのに必要な距離(GUI表示用)
    float far_      = 2000.0f;    //!< 今のfar
    bool  started_  = false;      //!< 最初の構図に合わせたか

    //--------------------------------------------------------------------
    //! @name Cereal処理
    //--------------------------------------------------------------------
    //@{

    //! @brief セーブ
    // @param arc アーカイバ
    // @param ver バージョン
    CEREAL_SAVELOAD(arc, ver)
    {
        arc(cereal::make_nvp("Component", cereal::base_class<Component>(this)));
    }
    //@}
};

CEREAL_CLASS_VERSION(ComponentCameraAutoFocus, 4);
