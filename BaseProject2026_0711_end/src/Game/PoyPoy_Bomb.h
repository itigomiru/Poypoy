//---------------------------------------------------------------------------
//!	@file	PoyPoy_Bomb.h
//! @brief	PoyPoy_Bomb
//---------------------------------------------------------------------------
#pragma once
#include <Game/Component/ComponentThrowable.h>
#include <Game/PoyPoy_ThrowableObject.h>

namespace PoyPoy {
USING_PTR(Bomb);
USING_PTR(SmallBomb);
USING_PTR(TimeBomb);
USING_PTR(Blast);

//! @brief 爆風の色
enum class BlastColor : u32
{
    Fire,    //!< 炎の色
    Blue,    //!< 青(必殺技のメテオ)
};

class Bomb : public ThrowableObject
{
public:
    BP_OBJECT_DECL(Bomb, "PoyPoy::Bomb");

    //! @brief 初期化
    //! @return 初期化終了
    bool Init() override;

    //! @brief 更新(誘爆予約の残り時間を進める)
    void Update() override;

    //! @brief 描画(本体のガラス玉)
    void Draw() override;

    //! @brief 拾えることが分かるように目立たせる(炎とガラス玉を包む球を光らせる)
    void Highlight(const float3& color) override;

    //! @brief 魔法陣から抜け出してくる途中の見た目にする(ガラス玉も切り取り、炎は抜け出すまで出さない)
    void SetEmerging(float height, bool visible) override;

    //! @brief 魔法陣から抜け出し終わって、いつもの見た目に戻す
    void FinishEmerging() override;

    //! @brief 終了(炎を消す)
    void Exit() override;

    //! @brief 誘爆の予約(爆風に当たったら即爆発せず、少し待ってから爆発する)
    //! @param chain_victims この爆発連鎖で当たり済みの対象(元爆風から受け継いだ shared)
    void ChainDetonate(const std::shared_ptr<std::vector<void*>>& chain_victims);

    //! @brief 着弾で爆発する(直撃ノックバックは通常、直撃ダメージのみ爆風に統合)
    bool ExplodesOnHit() const override { return true; }

    //! @brief ノックバック倍率(爆風で遠くへ吹き飛ぶので2倍)
    float GetKnockbackScale() const override { return 2.0f; }

    //! @brief 爆風の半径の設定
    //! @param radius 半径
    void SetBlastRadius(float radius) { blast_radius_ = radius; }

    //! @brief 爆風の色の設定
    //! @param color 爆風の色
    void SetBlastColor(BlastColor color) { blast_color_ = color; }

    //! @brief Params.ini の値の読み込み(爆風の半径も読む)
    //! @param section セクション名
    void LoadBombParams(const char* section);
    //! @brief 爆風の半径の取得
    //! @return 半径
    float GetBlastRadius() const { return blast_radius_; }

    //! @brief 爆発処理(一瞬大きい球コリジョンの爆風を発生させて消える。誘爆と多重ヒットで複数回呼ばれても一回だけ爆発)
    //! @param chain_victims この爆発連鎖で当たり済みの対象(shared。誘爆時は元爆風から受け継ぎ ダメージの二重掛けを防ぐ)
    void Explode(const std::shared_ptr<std::vector<void*>>& chain_victims = nullptr);

protected:
    //! @brief 設計値の設定(派生クラスでオーバーライドして数値を変える)
    virtual void InitSettings();

    //! @brief オブジェクト名(派生クラスでオーバーライド)
    virtual const char* BombName() const { return "Bomb"; }

    float body_scale_   = 1.0f;     //!< 本体のガラス玉の大きさの倍率(膨らむ演出用)
    float blast_radius_ = 45.0f;    //!< 爆風が当たる半径
    BlastColor blast_color_ = BlastColor::Fire;    //!< 爆風の色
    bool  has_body_     = true;     //!< ガラス玉の本体を持つか(falseなら炎だけのオーブ)

private:
    //! @brief 見た目の中心の取得(カプセルコリジョンの中心と同じ)
    float3 GetBodyCenter() const;

    //! @brief 爆弾を包む炎を、今の位置へ追従させる
    void UpdateFlame();

    float3 highlight_color_ = {0.0f, 0.0f, 0.0f};    //!< 目立たせる色
    bool   emerging_        = false;                 //!< 魔法陣から抜け出している途中か
    bool   emerge_visible_  = true;                  //!< 抜け出している途中の点滅で、見えているか
    float  emerge_height_   = 0.0f;                  //!< 抜け出している魔法陣の高さ
    bool   highlight_       = false;                 //!< 次に描くときに目立たせるか

    int  flame_    = -1;       //!< 炎エフェクトの再生番号(-1は未再生)
    bool exploded_ = false;    //!< 爆発済みか

    float chain_left_  = -1.0f;    //!< 誘爆予約の残り時間(秒。負なら予約なし)
    float chain_delay_ = 0.17f;    //!< 誘爆の遅延時間(秒。爆風に当たってから爆発までの待ち)

    std::shared_ptr<std::vector<void*>> pending_victims_;    //!< 誘爆予約時に元爆風から受け継いだ当たり済みリスト
};

//! @brief 小さい爆弾(標準のボムより爆風が小さく軽い。ノックバック倍率は同じ)
class SmallBomb : public Bomb
{
public:
    BP_OBJECT_DECL(SmallBomb, "PoyPoy::SmallBomb");

protected:
    //! @brief 設計値の設定(標準のボムから小さい分だけ上書き)
    void InitSettings() override;

    //! @brief オブジェクト名
    const char* BombName() const override { return "SmallBomb"; }
};

//! @brief 時限爆弾。木箱から出てきて、拾わなくても一定時間後に大爆発する。
//!        しゃがんでやり過ごすか、拾って相手へ投げつける。
class TimeBomb : public Bomb
{
public:
    BP_OBJECT_DECL(TimeBomb, "PoyPoy::TimeBomb");

    //! @brief 更新(導火線の残り時間を進め、点滅させる)
    void Update() override;

protected:
    //! @brief 設計値の設定(標準のボムから爆風を大きくする)
    void InitSettings() override;

    //! @brief オブジェクト名
    const char* BombName() const override { return "TimeBomb"; }

private:
    float fuse_left_ = 3.5f;    //!< 爆発までの残り時間(秒)
};

//! @brief 爆風(爆発地点に一瞬だけ出る大きい球コリジョンと、広がる炎。当たったキャラへダメージとノックバック)
class Blast : public Object
{
public:
    BP_OBJECT_DECL(Blast, "PoyPoy::Blast");

    //! @brief 爆風を発生させる(指定位置に指定半径の球コリジョンを作り、数フレームで消える)
    //! @param pos             爆心位置
    //! @param radius          爆風の半径(球コリジョンの半径)
    //! @param damage          ダメージ(受け側がしゃがみ中は倍率軽減)
    //! @param thrower         投げ主(爆風の影響を受けない)
    //! @param knockback_scale ノックバック倍率(爆弾は2倍)
    //! @param chain_victims   この爆発連鎖で当たり済みの対象(shared。誘爆の爆風は元爆風から受け継ぐ)
    //! @param color           爆風の色
    //! @return 発生させた爆風
    static std::shared_ptr<Blast> Spawn(const float3& pos, float radius, float damage, const std::weak_ptr<Object>& thrower, float knockback_scale = 1.0f,
                                        const std::shared_ptr<std::vector<void*>>& chain_victims = nullptr, BlastColor color = BlastColor::Fire);

    //! @brief 爆風が相手に当たったときに、一緒に壊す投げ物の設定(必殺技用)
    //! @param source 爆風を起こした投げ物
    void SetSource(const std::weak_ptr<ComponentThrowable>& source) { source_ = source; }

    //! @brief 初期化(大きい球コリジョンを生成する)
    //! @return 初期化終了
    bool Init() override;

    //! @brief 更新(短時間後に消える)
    void Update() override;

    //! @brief 描画(炎のエフェクトが使えないときだけ、範囲を示す球を表示する)
    void Draw() override;

    //! @brief 当たり処理(当たったCharacterへダメージとノックバックを適用、当たったBombは誘爆)
    //! @param hitInfo 当たった情報
    void OnHit(const ComponentCollision::HitInfo& hitInfo) override;

private:
    float                 radius_          = 30.0f;    //!< 爆風の半径(Spawnで設定)
    float                 damage_          = 0.0f;     //!< 爆風ダメージ(Spawnで設定)
    float                 knockback_scale_ = 1.0f;     //!< ノックバック倍率(Spawnで設定、爆弾は2倍)
    std::weak_ptr<Object> thrower_;                    //!< 投げ主(爆風除外用、Spawnで設定)
    std::weak_ptr<ComponentThrowable> source_;         //!< 相手に当たったら一緒に壊す投げ物(なければ空)
    float                 life_left_       = 0.1f;     //!< 消えるまでの残り時間(秒)
    std::shared_ptr<std::vector<void*>> victims_ = std::make_shared<std::vector<void*>>();    //!< 処理済みの対象ID(対象ごとに一回だけ適用。誘爆した爆風とは同一のリストを共有し二重ダメージを防ぐ)
};
}    // namespace PoyPoy
