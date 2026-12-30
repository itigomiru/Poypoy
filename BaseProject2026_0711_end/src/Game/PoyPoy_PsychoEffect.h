//---------------------------------------------------------------------------
//!	@file	PoyPoy_PsychoEffect.h
//! @brief	必殺技の、弾が消えたあとにも残る演出
//---------------------------------------------------------------------------
#pragma once
#include <Game/Component/ComponentPsycho.h>
#include <System/Graphics/NativeRibbon.h>
#include <System/Scene.h>

namespace PoyPoy {
USING_PTR(PsychoEffect);

//! @brief 必殺技の演出。放った足元の魔法陣、当たった所の電撃と闇、薄れていく軌跡のどれか1つを出して、すぐに消える。
//!        見た目だけで、当たり判定は持たない
class PsychoEffect : public Object
{
public:
    BP_OBJECT_DECL(PsychoEffect, "PoyPoy::PsychoEffect");

    //! @brief 放った人の足元に、広がる魔法陣を出す
    //! @param type 必殺技の種類
    //! @param pos  足元の位置
    static void SpawnLaunch(PsychoType type, const float3& pos);

    //! @brief 当たった所に、種類ごとの演出を出す(爆発する種類は爆風があるので何も出さない)
    //! @param type 必殺技の種類
    //! @param pos  当たった位置
    static void SpawnHit(PsychoType type, const float3& pos);

    //! @brief 弾が消えたあと、軌跡をその場で薄くしていく
    //! @param trail 消えるときの軌跡
    static void SpawnTrail(const RibbonLook& trail);

    //! @brief 構えている人の足元に、伸び縮みする魔法陣と立ちのぼるオーラを描く(このフレームだけ)
    //! @param type 必殺技の種類
    //! @param pos  足元の位置
    //! @param time 構え始めてからの時間(秒)
    static void DrawAura(PsychoType type, const float3& pos, float time);

    //! @brief 折れ曲がった稲妻を1本描く(このフレームだけ)
    //! @param from   根元
    //! @param to     先
    //! @param jitter 折れ曲がる幅
    //! @param width  太さ
    //! @param alpha  濃さ
    //! @param seed   形を決める番号(同じ番号なら同じ形)
    static void DrawBolt(const float3& from, const float3& to, float jitter, float width, float alpha, u32 seed);

    //! @brief 番号から決まる、ばらついた向きの取得
    //! @param seed 番号
    //! @return 単位ベクトル
    static float3 RandomDirection(u32 seed);

    //! @brief 更新(演出を進め、時間が来たら消える)
    void Update() override;

private:
    //! @brief 演出の種類
    enum class Kind : u32
    {
        Launch,     //!< 足元の魔法陣
        Thunder,    //!< 電撃
        Dark,       //!< 闇
        Trail,      //!< 薄れていく軌跡
    };

    //! @brief 演出を作る
    static PsychoEffectPtr Spawn(Kind kind, const float3& pos, float life);

    void DrawLaunch(float rate) const;
    void DrawThunder(float rate) const;
    void DrawDark(float rate) const;
    void DrawTrail(float rate) const;

    Kind       kind_ = Kind::Launch;            //!< 演出の種類
    PsychoType type_ = PsychoType::Thunder;     //!< 必殺技の種類
    float3     pos_  = {0.0f, 0.0f, 0.0f};      //!< 位置
    float      time_ = 0.0f;                    //!< 出してからの時間(秒)
    float      life_ = 0.0f;                    //!< 消えるまでの時間(秒)
    RibbonLook trail_{};                        //!< 薄れていく軌跡
};
}    // namespace PoyPoy
