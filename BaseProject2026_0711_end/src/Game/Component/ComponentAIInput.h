//---------------------------------------------------------------------------
//! @file   ComponentAIInput.h
//! @brief  NPCの操作を考えるコンポーネント
//---------------------------------------------------------------------------
#pragma once
#include <System/Scene.h>
#include <System/Component/Component.h>
#include <System/Input/InputKey.h>
#include <Game/PoyPoy_Character.h>
#include <Game/PoyPoy_Throwable.h>
#include <random>
#include <vector>

USING_PTR(ComponentAIInput);
USING_PTR(ComponentPickUp);

//! @brief 周りの様子から次の行動を決めて、仮想パッドのボタンを押すコンポーネント。
//!        押したあとの動き(拾う・溜める・必殺技・前転)は、人が操作するときと同じ処理が行う。
//!        強さは MatchSetup::npc_level で決まり、数値は Params.ini の [Npc_～] で変えられる。
class ComponentAIInput : public Component
{
public:
    BP_COMPONENT_DECL(ComponentAIInput, u8"AI入力");

    void PreUpdate() override;

    void GUI() override;

    //! @brief 使う仮想パッドの設定
    //! @param pad 仮想パッドの番号(0～VIRTUAL_PAD_MAX-1)
    void SetPad(int pad) { pad_ = pad; }

private:
    //! @brief ボタンを押す(押し続けるときは毎フレーム呼ぶ)
    void Press(Input::PadButton button);

    //! @brief ボタンを1回押す(前のフレームで押していたら、いったん離す)
    void Tap(Input::PadButton button);

    //! @brief 溜め始める(始まるまで毎フレーム呼ぶ)
    void StartCharge(Input::PadButton button = Input::PadButton::A);

    //! @brief 向きに一番近い8方向へ、方向ボタンを倒す
    //! @param dir 水平の向き(ワールド座標)
    void PressDirection(const float3& dir);

    //! @brief 向きに一番近い方向ボタンを押して歩く
    //! @param dir 歩く向き(長さは問わない)
    void Walk(const float3& dir);

    //! @brief 何かから離れるように歩く(外周の壁ぎわでは、壁に沿って逃げる)
    //! @param dir 離れる向き
    void Retreat(const float3& dir);

    //! @brief 間を取っている間、決めた向きへ歩く(外周の壁ぎわでは内側へ折り返す)
    void Drift();

    //! @brief 取りに行ける物か(拾えない高さにある物と、時限爆弾のそばの物には行かない)
    bool CanApproach(const PoyPoy::ThrowablePtr& item) const;

    //! @brief 飛んでくる物に気づいたら、横へ前転する
    //! @return 避けている途中ならtrue(ほかの行動はしない)
    bool UpdateDodge(float dt);

    //! @brief 何も持っていないときの行動(危ない物から離れる・拾う)
    void UpdateEmpty(ComponentPickUp& pick_up, float dt);

    //! @brief 持っているときの行動(狙う相手を決めて、投げられる距離まで動く)
    void UpdateHolding(ComponentPickUp& pick_up);

    //! @brief 溜めている間の行動(相手へ向いて、届く強さになったら離す)
    void UpdateCharging(ComponentPickUp& pick_up);

    //! @brief 必殺技を構えている間の行動(相手へ向いたら放つ)
    void UpdatePsychoAim(ComponentPickUp& pick_up);

    //! @brief 狙う相手のほうへ体を回す
    //! @return 向き終わっていればtrue
    bool TurnToTarget(const ComponentPickUp& pick_up);

    //! @brief 次の行動までの間を取り始める
    void StartThinking();

    //! @brief 狙う相手を選ぶ(近い相手ほど選びやすい)
    //! @param pick_up 自分が持っている相手を除く用
    void ChooseTarget(const ComponentPickUp& pick_up);

    //! @brief 狙う相手が吹き飛んだら、ほかの相手に変える
    //! @param pick_up 自分が持っている相手を除く用
    //! @return 狙える相手がいればtrue
    bool KeepTarget(const ComponentPickUp& pick_up);

    //! @brief 取りに行く物を選ぶ
    void ChooseItem();

    //! @brief 狙う相手の動きを調べて、当たりそうな場所を求める
    void TrackTarget(float dt);

    //! @brief 自分の位置の取得
    float3 GetPosition() const;

    //! @brief 0～1の乱数の取得
    float Random() { return std::uniform_real_distribution<float>(0.0f, 1.0f)(rng_); }

    int pad_  = 0;    //!< 仮想パッドの番号
    u32 now_         = 0;    //!< このフレームで押したボタン(1ビットずつ)
    u32 last_        = 0;    //!< 前のフレームで押したボタン
    u32 before_last_ = 0;    //!< 2つ前のフレームで押したボタン

    std::weak_ptr<PoyPoy::Character> target_;    //!< 狙う相手
    std::weak_ptr<PoyPoy::Character> down_;      //!< 掴むかどうかを決め終わった、ダウン中の相手
    std::weak_ptr<PoyPoy::Throwable> item_;      //!< 取りに行く物
    std::vector<const Object*>       judged_;    //!< 避けるかどうかを決め終わった、飛んでいる物

    float3 target_pos_      = {0.0f, 0.0f, 0.0f};    //!< 狙う相手の前のフレームの位置
    float3 target_velocity_ = {0.0f, 0.0f, 0.0f};    //!< 狙う相手の速さ(1秒あたり)
    float3 aim_             = {0.0f, 0.0f, 0.0f};    //!< 投げ込む場所
    float3 walk_dir_        = {0.0f, 0.0f, 1.0f};    //!< 歩いている向き
    float3 drift_dir_       = {0.0f, 0.0f, 1.0f};    //!< 間を取っているときに歩く向き
    float3 dodge_dir_       = {0.0f, 0.0f, 1.0f};    //!< 避ける向き

    bool  grab_        = false;    //!< ダウン中の相手を掴みに行くか
    bool  planned_     = false;    //!< 持っている物の投げ方を決めたか
    bool  use_just_    = false;    //!< ジャスト溜めを狙うか
    bool  use_psycho_  = false;    //!< 必殺技を使うか
    bool  backing_     = false;    //!< 近すぎる相手から離れているところか
    bool  fleeing_     = false;    //!< 時限爆弾から逃げているところか
    float aim_error_   = 0.0f;     //!< 狙いのずれ(ラジアン)
    float psycho_wait_ = 0.0f;     //!< 構えた必殺技を放つまでの残り(秒)
    float think_left_  = 0.0f;     //!< 次の行動までの残り(秒)
    float item_time_   = 0.0f;     //!< 今の物を取りに行っている時間(秒)
    float wall_side_   = 0.0f;     //!< 壁に沿って逃げる向き(1か-1。0なら壁ぎわではない)
    float dodge_wait_  = 0.0f;     //!< 避け始めるまでの残り(秒)
    float dodge_left_  = 0.0f;     //!< 避けている残り(秒)
    float mash_left_   = 0.0f;     //!< 抜け出すために、次に押すまでの残り(秒)

    std::mt19937 rng_{std::random_device{}()};    //!< 乱数(NPCごとに別の行動になるように1つずつ持つ)

    //--------------------------------------------------------------------
    //! @name Cereal処理
    //--------------------------------------------------------------------
    //@{
    //! @brief セーブ
    // @param arc アーカイバ
    // @param ver バージョン
    CEREAL_SAVELOAD(arc, ver)
    {
        arc(CEREAL_NVP(pad_));
        arc(cereal::make_nvp("Component", cereal::base_class<Component>(this)));
    }
    //@}
};
