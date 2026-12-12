//---------------------------------------------------------------------------
//! @file   FbxGeometry.h
//! @brief  静的FBXメッシュのCPUジオメトリ抽出
//---------------------------------------------------------------------------
#pragma once

#include <string>
#include <string_view>
#include <vector>

//===========================================================================
//! 静的FBXメッシュのCPUジオメトリ抽出
//! @note   ノード階層の絶対変換をモデル空間頂点へ焼き込み、縮退三角形・
//!         不正index・NaN/Infを検査する。LOD簡略化や衝突精度を落とす
//!         最適化は行わない。スケールは焼き込まない(呼び出し側で適用)。
//===========================================================================
class FbxGeometry
{
public:
    //----------------------------------------------------------
    //! @name   初期化
    //----------------------------------------------------------
    //@{

    //  コンストラクタ
    FbxGeometry();

    //  デストラクタ
    virtual ~FbxGeometry();

    //  FBXファイルを読み込み静的メッシュジオメトリを抽出
    //! @param  [in]    path    FBXファイルパス
    //! @retval true    読み込みと抽出に成功
    //! @retval false   読み込みまたは抽出に失敗(error()に理由)
    bool load(std::string_view path);

    //@}
    //----------------------------------------------------------
    //! @name  取得
    //----------------------------------------------------------
    //@{

    //! モデル空間の頂点配列を取得
    const std::vector<VECTOR>& vertices() const;

    //! 三角形インデックス配列を取得(3要素=1三角形)
    const std::vector<u32>& indices() const;

    //! AABB最小値(モデル空間)を取得
    const VECTOR& aabbMin() const;

    //! AABB最大値(モデル空間)を取得
    const VECTOR& aabbMax() const;

    //! メッシュ数を取得
    u32 meshCount() const;

    //! 頂点数を取得
    u32 vertexCount() const;

    //! 三角形数を取得
    u32 triangleCount() const;

    //! 除去した縮退三角形数を取得
    u32 degenCount() const;

    //! 検出した不正index数を取得
    u32 badIndexCount() const;

    //! 検出したNaN/Inf頂点数を取得
    u32 nanCount() const;

    //! エラー情報を取得(成功時は空)
    const std::string& error() const;

    //! ジオメトリが有効かどうか
    bool isValid() const;

    //@}

private:
    std::vector<VECTOR> vertices_;     //!< モデル空間の頂点配列
    std::vector<u32>    indices_;      //!< 三角形インデックス配列
    VECTOR              aabbMin_ = {}; //!< AABB最小値(モデル空間)
    VECTOR              aabbMax_ = {}; //!< AABB最大値(モデル空間)
    u32                 meshCount_     = 0; //!< メッシュ数
    u32                 degenCount_    = 0; //!< 除去した縮退三角形数
    u32                 badIndexCount_ = 0; //!< 不正index数
    u32                 nanCount_      = 0; //!< NaN/Inf頂点数
    std::string         error_;              //!< エラー情報
    bool                is_valid_ = false;   //!< ジオメトリが有効かどうか
};