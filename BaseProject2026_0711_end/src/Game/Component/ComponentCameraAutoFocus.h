//---------------------------------------------------------------------------
//! @file   ComponentCameraAutoFocus.h
//! @brief  見下ろしカメラの自動追尾(注視点Zとfarをプレイヤーに合わせて自動調整)
//---------------------------------------------------------------------------
#pragma once
#include <System/Scene.h>
#include <System/Component/Component.h>
#include <System/VectorMath.h>

USING_PTR(ComponentCameraAutoFocus);

//! @brief ComponentCameraTopDown に重ねる自動追尾コンポーネント。
//!        生存中のキャラクター(プレイヤー)がいる間、見下ろし中心のZを
//!        プレイヤー同士の中央へ動かし、プレイヤー間距離に応じて
//!        カメラ高さ(見える範囲)とfarを自動で引き上げる。
//!        TopDown と ComponentCamera と同じオーナーに AddComponent して使う。
class ComponentCameraAutoFocus : public Component
{
public:
    BP_COMPONENT_DECL(ComponentCameraAutoFocus, u8"自動追尾カメラ");

    void Init() override;

    void Update() override;

    void GUI() override;

    //! @brief 中心のx,y(自動追尾するのはZだけなので固定基準にする)
    void SetBaseCenter(float3 center) { base_center_ = center; }

    //! @brief farの下限(これ以上は縮めない。遠景のクリップ防止)
    void SetFarMin(float far_value) { far_min_ = far_value; }

private:
    float3 base_center_ = {0.0f, 0.0f, 0.0f};    //!< 見下ろし中心の固定基準(x,yのみ使用)
    float  far_min_     = 2000.0f;               //!< farの下限
    float  margin_      = 400.0f;                //!< 最遠プレイヤーに加算する余裕
    float  ui_bias_     = 30.0f;                 //!< 画面下のUIを避けるため注視点を+Z(画面下側)へずらす量

    float  base_height_ = 150.0f;                //!< 自動高さの基準(TopDownのGUIで変えられる)
    float  last_height_ = 150.0f;                //!< 直前に自分が設定した高さ(GUI編集検出用)
    float  height_max_  = 600.0f;                //!< 自動高さの上限
    float  spread_gain_ = 0.5f;                  //!< プレイヤー間距離1に対して高さを上げる量
    float  smooth_zoom_ = 3.0f;                  //!< 高さ(引き)の追従の滑らかさ(大きいほど速い)
    float  far_gain_    = 3.5f;                  //!< 高さに対してfarを上げる倍率(視錐台の遠端覆域目安)

    float near_z_ = 1.0f;    //!< 毎回SetNearFarを呼ぶため保持するnear値
    float far_    = 2000.0f; //!< 現在のfar(GUI表示用)

    //--------------------------------------------------------------------
    //! @name Cereal処理
    //--------------------------------------------------------------------
    //@{

    //! @brief セーブ
    // @param arc アーカイバ
    // @param ver バージョン
    CEREAL_SAVELOAD(arc, ver)
    {
        arc(CEREAL_NVP(base_center_),
            CEREAL_NVP(far_min_),
            CEREAL_NVP(margin_),
            CEREAL_NVP(ui_bias_),
            CEREAL_NVP(base_height_),
            CEREAL_NVP(height_max_),
            CEREAL_NVP(spread_gain_),
            CEREAL_NVP(far_gain_),
            CEREAL_NVP(smooth_zoom_));
        arc(cereal::make_nvp("Component", cereal::base_class<Component>(this)));
    }
    //@}
};

CEREAL_CLASS_VERSION(ComponentCameraAutoFocus, 3);
