//---------------------------------------------------------------------------
//!	@file	PoyPoy_Player.h
//! @brief	PoyPoy_Player
//---------------------------------------------------------------------------
#include <Game/PoyPoy_Character.h>

namespace PoyPoy {
USING_PTR(Player);
class Player : public Character
{
public:
    BP_OBJECT_DECL(Player, "PoyPoy::Player");

    //! @brief 初期化
    //! @return 初期化終了
    bool Init() override;

    void Update() override;

    void OnHit(const ComponentCollision::HitInfo& hitInfo);

    //! @brief 移動入力の方向反転設定(押した方向と逆に動く。反転アイテム等の操作混乱デバフ用)
    void SetInputReversed(bool reversed);

    //! @brief 移動入力の方向が反転中か
    bool IsInputReversed() const;

    //! @brief 移動キーと拾得・投擲キーをプレイヤー単位で設定する(ローカル2P対応用。コンポーネント生成後に呼ぶ)
    //! @param [in] up    移動:上キー
    //! @param [in] down  移動:下キー
    //! @param [in] left  移動:左キー
    //! @param [in] right 移動:右キー
    //! @param [in] action 拾得・投擲キー
    void ConfigureControls(int up, int down, int left, int right, int action);

private:
};
}    // namespace PoyPoy

