#pragma once
#include "ComponentThrowable.h"
#include <System/Scene.h>
#include <System/Component/Component.h>

USING_PTR(ComponentPickUp);

class ComponentPickUp : public Component
{
public:
    BP_COMPONENT_DECL(ComponentPickUp, u8"持ち上げる");
    void Update() override;
    void LateUpdate() override;

    void GUI() override;

    //! @brief 持ち上げ/投げのキーは ComponentInput::GetActionKey() が正です
    void SetThrowableObj(ComponentThrowablePtr throwable_obj) { throwable_obj_ = throwable_obj; }

    void SetCanPickUp(bool can_pickUp) { can_pickUp_ = can_pickUp; }
    bool GetCanPickUp() const { return can_pickUp_; }

    //! @brief 拾得・投擲キーの設定(インスタンス単位。既定はSPACEで既存動作を維持)
    //! @param [in] key DxLibキーID(KEY_INPUT_*)
    void SetActionKey(int key) { key_action_ = key; }

    //! @brief 拾得・投擲キーの取得
    int GetActionKey() const { return key_action_; }

    //! @brief 拾得実行(キー入力のほか、AI等の外部呼び出しにも開放)
    void ExecutePickUp();

    //! @brief 投擲実行(同上)
    void ExecuteThrow();

    enum class PickUpState {
        None,
        PickingUp,   // アニメーション再生中（もつ）
        Holding,     // 持ち上げている
        Throwing,    // アニメーション再生中（投げる）
    };

    PickUpState GetState() const { return state_; }

private:
    bool can_pickUp_ = false;
    PickUpState state_ = PickUpState::None;
    ComponentThrowablePtr throwable_obj_ = nullptr;
    float hold_time_ = -1.0f;    //!< 保持時間上限の残り(秒。-1は無制限。0で自動で投げる)
    int   key_action_ = KEY_INPUT_SPACE;    //!< 拾得・投擲キー(インスタンス単位。既定SPACE。ランタイム設定のみでセーブ対象外)

    //--------------------------------------------------------------------
    //! @name Cereal処理
    //--------------------------------------------------------------------
    //@{
    //! @brief セーブ
    // @param arc アーカイバ
    // @param ver バージョン
    CEREAL_SAVELOAD(arc, ver) { arc(cereal::make_nvp("Component", cereal::base_class<Component>(this))); }
};
