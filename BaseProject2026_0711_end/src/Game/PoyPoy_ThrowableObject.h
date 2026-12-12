//---------------------------------------------------------------------------
//!	@file	PoyPoy_ThrowableObject.h
//! @brief	PoyPoy_ThrowableObject
//---------------------------------------------------------------------------
#pragma once
#include <System/Scene.h>
#include <Game/PoyPoy_Throwable.h>

//! @brief 投げ物の共通基底クラス。
//!        SetBreakHits() で「実投げヒットでの破壊回数」を設定できる(既定0=壊れない)。
namespace PoyPoy {
USING_PTR(ThrowableObject);
class ThrowableObject : public Throwable
{
public:
    BP_OBJECT_DECL(ThrowableObject, "PoyPoy::ThrowableObject");

    //! @brief 初期化
    //! @return 初期化終了
    bool Init() override;

    void Update() override;

    //! @brief ほかの投げ物の実ヒットで壊れるまでの回数設定(0=壊れない)
    //! @param hits 壊れるまでの実ヒット回数
    void SetBreakHits(int hits) { break_hits_ = hits; }

protected:
    //! @brief 当たり処理(投げ物からの実ヒットを数え、回数が尽きたら Break する)
    //! @param hitInfo 当たった情報
    void OnHit(const ComponentCollision::HitInfo& hitInfo) override;

    //! @brief 破壊処理(既定は削除のみ。派生クラスでオーバーライドして見た目などを足せる)
    virtual void Break();

private:
    int  break_hits_ = 0;    //!< 実投げヒットで消えるまでの残り回数(0=壊れない)
    bool broken_     = false;    //!< 破壊済みか(多重呼び出しガード)
};
}    // namespace PoyPoy
