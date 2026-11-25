//---------------------------------------------------------------------------
//! @file   ComponentNpcWander.h
//! @brief  何もしかないNPCに勝手に歩き回らせるコンポーネント
//---------------------------------------------------------------------------
#pragma once
#include <System/Scene.h>
#include <System/Component/Component.h>
#include <System/VectorMath.h>

USING_PTR(ComponentNpcWander);

//! @brief AddComponent されたオブジェクトにランダムな往復歩行をさせる。
//!        歩行→停止を繰り返し、拠点(初期位置)から radius_ 以上離れなくなっていく方向へ進む。
class ComponentNpcWander : public Component
{
public:
    BP_COMPONENT_DECL(ComponentNpcWander, u8"自動歩行");

    void Init() override;

    void Update() override;

private:
    float3 home_    = {0.0f, 0.0f, 0.0f};    //!< 拠点(初期位置)
    float3 dir_     = {0.0f, 0.0f, 1.0f};    //!< 現在の歩行方向(ワールドXZ)
    float  radius_  = 70.0f;                 //!< 拠点から離れてよい半径
    float  timer_   = 0.0f;                  //!< 現状態の残り時間(60fps基準のフレーム数)
    bool   walking_ = false;                 //!< いま歩行中か

    //! @brief 拠点から離れてよい半径の設定
    void SetRadius(float radius) { radius_ = radius; }

    //--------------------------------------------------------------------
    //! @name Cereal処理
    //--------------------------------------------------------------------
    //@{

    //! @brief セーブ
    // @param arc アーカイバ
    // @param ver バージョン
    CEREAL_SAVELOAD(arc, ver)
    {
        arc(CEREAL_NVP(home_),
            CEREAL_NVP(dir_),
            CEREAL_NVP(radius_));
        arc(cereal::make_nvp("Component", cereal::base_class<Component>(this)));
    }
    //@}
};

CEREAL_CLASS_VERSION(ComponentNpcWander, 1);
