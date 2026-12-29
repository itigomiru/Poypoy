//---------------------------------------------------------------------------
//!	@file	PoyPoy_Player.h
//! @brief	PoyPoy_Player
//---------------------------------------------------------------------------
#pragma once
#include <Game/PoyPoy_Character.h>
#include <Game/PoyPoy_MatchSetup.h>

namespace PoyPoy {
USING_PTR(Player);
class Player : public Character
{
public:
    BP_OBJECT_DECL(Player, "PoyPoy::Player");

    static constexpr const char* MODEL_PATH = "data/Game/Models/Player/Player1.mv1";    //!< モデルのパス

    //! @brief アニメーション一覧の取得(ロード画面で先に読むときにも使う)
    static const std::vector<Animation::Desc>& GetAnimations();

    //! @brief 初期化
    //! @return 初期化終了
    bool Init() override;

    void Update() override;

    void OnHit(const ComponentCollision::HitInfo& hitInfo) override;

    //! @brief 移動入力の方向反転設定(押した方向と逆に動く。反転アイテム等の操作混乱デバフ用)
    void SetInputReversed(bool reversed);

    //! @brief 移動入力の方向が反転中か
    bool IsInputReversed() const;

    //! @brief 操作キーをプレイヤー単位で設定する(ローカル2P対応用。コンポーネント生成後に呼ぶ)
    //! @param [in] keys 操作キー一式
    void ConfigureControls(const PlayerKeys& keys);

    //! @brief 選んだキャラクターの性能と必殺技を反映する(HPと必殺技エネルギーは満タンになる)
    //! @param [in] spec   キャラクターの性能
    //! @param [in] psycho 必殺技の種類
    void ApplySpec(const CharacterSpec& spec, PsychoType psycho);

private:
};
}    // namespace PoyPoy

