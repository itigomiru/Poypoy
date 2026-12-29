//---------------------------------------------------------------------------
//!	@file	PoyPoy_Throwable.cpp
//! @brief	PoyPoy_Throwable
//---------------------------------------------------------------------------

#include "PoyPoy_Throwable.h"
#include <System/Component/ComponentModel.h>

namespace PoyPoy {
//! @brief 初期化
//! @return 初期化終了
bool Throwable::Init()
{
    return Super::Init();
}

//! @brief 拾えることが分かるように目立たせる(モデルを縁取る)
void Throwable::Highlight(const float3& color)
{
    if(auto mdl = GetComponent<ComponentModel>())
        mdl->OutlineOnce(color);
}

//! @brief 魔法陣から抜け出してくる途中の見た目にする
void Throwable::SetEmerging(float height, bool visible)
{
    if(auto mdl = GetComponent<ComponentModel>()) {
        mdl->SetClipAbove(height);
        mdl->SetStatus(Component::StatusBit::NoDraw, !visible);
    }
}

//! @brief 魔法陣から抜け出し終わって、いつもの見た目に戻す
void Throwable::FinishEmerging()
{
    if(auto mdl = GetComponent<ComponentModel>()) {
        mdl->ClearClipAbove();
        mdl->SetStatus(Component::StatusBit::NoDraw, false);
    }
}

}    // namespace PoyPoy
