#pragma once
#include <System/Scene.h>
#include <Game/Component/ComponentState.h>

USING_PTR(ComponentStateIdleWalk);

class ComponentStateIdleWalk : public ComponentState
{
public:
    BP_COMPONENT_DECL(ComponentStateIdleWalk, u8"停止・歩き");

    void Init() override;

    void Update() override;

    ComponentStateIdleWalkPtr SetMoveSpeed(const float speed);

    ComponentStateIdleWalkPtr SetRotateSpeed(const float speed);

    ComponentStateIdleWalkPtr SetKeys(int up, int down, int left, int right);

    //! @brief 移動キーで押している水平方向の取得(操作の反転デバフ込み)
    //! @return 単位ベクトル。何も押していなければ0
    float3 GetInputDirection() const;

    //! @brief 体をすぐにその方向へ向ける
    //! @param dir 水平方向(単位ベクトル)
    void FaceTo(const float3& dir);

    //! @brief 設定されている移動キーの取得(dev検証・GUI表示用)
    inline int GetKeyUp() const { return key_up_; }
    inline int GetKeyDown() const { return key_down_; }
    inline int GetKeyLeft() const { return key_left_; }
    inline int GetKeyRight() const { return key_right_; }

    const float GetMoveSpeed() const;
    const float GetRotateSpeed() const;

    inline const void  SetFrontRotate(float rotate) { front_rot_ = rotate; }
    inline const float GetFrontRotate() const { return front_rot_; }

    //! @brief 移動入力の方向反転設定(押した方向と逆に動く。反転アイテム等の操作混乱デバフ用。セーブ対象外)
    void SetMoveInputReversed(bool reversed) { flip_dir_ = reversed; }

    //! @brief 移動入力が反転しているか
    bool IsMoveInputReversed() const { return flip_dir_; }

    void GUI() override;

private:
    float move_speed_ = 0.3f;     //!< 移動スピード
    float rot_speed_  = 20.0f;    //!< 回転スピード

    int key_up_    = KEY_INPUT_W;
    int key_down_  = KEY_INPUT_S;
    int key_left_  = KEY_INPUT_A;
    int key_right_ = KEY_INPUT_D;

    float aim_turn_time_ = 0.0f;    //!< 投げる向きを続けて変えている時間(秒)
    float front_rot_ = 0.0f;      //!<前方ベクトルの回転角度(0-360度)
    bool  flip_dir_  = false;     //!< 移動入力の方向が反転しているか(前後左右すべて。操作混乱デバフ。セーブ対象外)

    //--------------------------------------------------------------------
    //! @name Cereal処理
    //--------------------------------------------------------------------
    //@{

    //! @brief セーブ
    // @param arc アーカイバ
    // @param ver バージョン
    CEREAL_SAVELOAD(arc, ver)
    {
        arc(CEREAL_NVP(move_speed_),
            CEREAL_NVP(rot_speed_),

            CEREAL_NVP(key_up_),
            CEREAL_NVP(key_down_),
            CEREAL_NVP(key_left_),
            CEREAL_NVP(key_right_),

            CEREAL_NVP(front_rot_));

        arc(cereal::make_nvp("Component", cereal::base_class<Component>(this)));
    }
};

CEREAL_CLASS_VERSION(ComponentStateIdleWalk, 1);
