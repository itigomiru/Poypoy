//---------------------------------------------------------------------------
//! @file   ComponentBodyMotion.h
//! @brief  体の反動(溜めると反る、投げると踏み込む、倒れるとつぶれる)
//---------------------------------------------------------------------------
#pragma once
#include <System/Component/Component.h>
#include <System/VectorMath.h>

USING_PTR(ComponentBodyMotion);

//! @brief キャラクターの状態に合わせて、体を傾けたり、つぶしたりする。
//!        見た目だけを変えるので、当たり判定や投げる向きには影響しない
class ComponentBodyMotion : public Component
{
public:
    BP_COMPONENT_DECL(ComponentBodyMotion, u8"体の反動");

    void LateUpdate() override;

    //! @brief 勝って喜ぶ動きを始める(指定した方向を向いて跳ねる)
    //! @param direction 向く方向(水平)
    void Cheer(const float3& direction);

private:
    //! @brief 目標へばねのように近づく値(行き過ぎてから戻る)
    struct Spring
    {
        float value = 0.0f;    //!< 今の値
        float speed = 0.0f;    //!< 今の速さ

        void Update(float target, float dt);
    };

    Spring lean_;      //!< 前への傾き(度)
    Spring squash_;    //!< 縦の縮み(0で元の大きさ)

    float3 last_pos_   = {0.0f, 0.0f, 0.0f};    //!< 前の更新での位置
    bool   started_    = false;                 //!< last_pos_ が決まっているか
    bool   was_down_   = false;                 //!< 前の更新で倒れていたか
    bool   was_throw_  = false;                 //!< 前の更新で投げている途中だったか
    float  cheer_time_ = -1.0f;                 //!< 喜び始めてからの時間(秒。負なら喜んでいない)
    float3 cheer_dir_  = {0.0f, 0.0f, 1.0f};    //!< 喜ぶときに向く方向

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

CEREAL_CLASS_VERSION(ComponentBodyMotion, 1);
