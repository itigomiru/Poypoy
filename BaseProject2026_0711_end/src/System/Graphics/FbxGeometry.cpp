//---------------------------------------------------------------------------
//! @file   FbxGeometry.cpp
//! @brief  静的FBXメッシュのCPUジオメトリ抽出
//---------------------------------------------------------------------------
#include "System/Graphics/FbxGeometry.h"

#include <assimp/Importer.hpp>
#include <assimp/postprocess.h>
#include <assimp/scene.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <string>
#include <unordered_map>

//===========================================================================
//! コンストラクタ
//===========================================================================
FbxGeometry::FbxGeometry() = default;

//===========================================================================
//! デストラクタ
//===========================================================================
FbxGeometry::~FbxGeometry() = default;

//===========================================================================
//! FBXファイルを読み込み静的メッシュジオメトリを抽出する
//! @param  [in]    path    FBXファイルパス
//! @retval true    読み込みと抽出に成功
//! @retval false   読み込みまたは抽出に失敗(error()に理由)
//===========================================================================
bool FbxGeometry::load(std::string_view path)
{
    // 状態をリセット
    vertices_.clear();
    indices_.clear();
    aabbMin_ = VECTOR{ 1e30f, 1e30f, 1e30f };
    aabbMax_ = VECTOR{ -1e30f, -1e30f, -1e30f };
    meshCount_     = 0;
    degenCount_    = 0;
    badIndexCount_ = 0;
    nanCount_      = 0;
    error_.clear();
    is_valid_ = false;

    std::string fbxPath(path);
    Assimp::Importer importer;
    const aiScene* scene = importer.ReadFile(fbxPath.c_str(),
                                             aiProcess_Triangulate | aiProcess_ValidateDataStructure);
    if(scene == nullptr) {
        error_ = importer.GetErrorString() ? importer.GetErrorString() : "load failed";
        return false;
    }
    if(!scene->HasMeshes()) {
        error_ = "no meshes";
        return false;
    }

    // mesh -> 絶対変換。GameRender::CollectMeshXforms を踏襲
    std::unordered_map<unsigned, aiMatrix4x4> xforms;
    std::function<void(const aiNode*, const aiMatrix4x4&)> collect;
    collect = [&](const aiNode* node, const aiMatrix4x4& parent) {
        aiMatrix4x4 abs = parent * node->mTransformation;
        for(unsigned m = 0; m < node->mNumMeshes; ++m) {
            xforms[node->mMeshes[m]] = abs;
        }
        for(unsigned c = 0; c < node->mNumChildren; ++c) {
            collect(node->mChildren[c], abs);
        }
    };
    if(scene->mRootNode != nullptr) {
        collect(scene->mRootNode, aiMatrix4x4());
    }

    meshCount_ = scene->mNumMeshes;

    // モデル空間の頂点と三角形インデックスを抽出(スケールは焼き込まない)
    for(unsigned m = 0; m < scene->mNumMeshes; ++m) {
        const aiMesh* mesh = scene->mMeshes[m];
        u32 base = (u32)vertices_.size();
        aiMatrix4x4 T = xforms.count(m) ? xforms[m] : aiMatrix4x4();
        for(unsigned i = 0; i < mesh->mNumVertices; ++i) {
            aiVector3D p = T * mesh->mVertices[i];
            if(!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z)) {
                nanCount_++;
            }
            vertices_.push_back(VECTOR{ p.x, p.y, p.z });
            aabbMin_.x = std::min(aabbMin_.x, p.x); aabbMax_.x = std::max(aabbMax_.x, p.x);
            aabbMin_.y = std::min(aabbMin_.y, p.y); aabbMax_.y = std::max(aabbMax_.y, p.y);
            aabbMin_.z = std::min(aabbMin_.z, p.z); aabbMax_.z = std::max(aabbMax_.z, p.z);
        }
        for(unsigned fi = 0; fi < mesh->mNumFaces; ++fi) {
            const aiFace& face = mesh->mFaces[fi];
            if(face.mNumIndices != 3) {
                badIndexCount_++;
                continue;
            }
            u32 i0 = face.mIndices[0];
            u32 i1 = face.mIndices[1];
            u32 i2 = face.mIndices[2];
            if(i0 >= mesh->mNumVertices || i1 >= mesh->mNumVertices || i2 >= mesh->mNumVertices) {
                badIndexCount_++;
                continue;
            }
            if(i0 == i1 || i1 == i2 || i0 == i2) {
                degenCount_++;
                continue;
            }
            indices_.push_back(base + i0);
            indices_.push_back(base + i1);
            indices_.push_back(base + i2);
        }
    }

    is_valid_ = (nanCount_ == 0) && (badIndexCount_ == 0) &&
                !vertices_.empty() && !indices_.empty();
    return true;
}

//===========================================================================
//! モデル空間の頂点配列を取得
//===========================================================================
const std::vector<VECTOR>& FbxGeometry::vertices() const
{
    return vertices_;
}

//===========================================================================
//! 三角形インデックス配列を取得(3要素=1三角形)
//===========================================================================
const std::vector<u32>& FbxGeometry::indices() const
{
    return indices_;
}

//===========================================================================
//! AABB最小値(モデル空間)を取得
//===========================================================================
const VECTOR& FbxGeometry::aabbMin() const
{
    return aabbMin_;
}

//===========================================================================
//! AABB最大値(モデル空間)を取得
//===========================================================================
const VECTOR& FbxGeometry::aabbMax() const
{
    return aabbMax_;
}

//===========================================================================
//! メッシュ数を取得
//===========================================================================
u32 FbxGeometry::meshCount() const
{
    return meshCount_;
}

//===========================================================================
//! 頂点数を取得
//===========================================================================
u32 FbxGeometry::vertexCount() const
{
    return (u32)vertices_.size();
}

//===========================================================================
//! 三角形数を取得
//===========================================================================
u32 FbxGeometry::triangleCount() const
{
    return (u32)(indices_.size() / 3);
}

//===========================================================================
//! 除去した縮退三角形数を取得
//===========================================================================
u32 FbxGeometry::degenCount() const
{
    return degenCount_;
}

//===========================================================================
//! 検出した不正index数を取得
//===========================================================================
u32 FbxGeometry::badIndexCount() const
{
    return badIndexCount_;
}

//===========================================================================
//! 検出したNaN/Inf頂点数を取得
//===========================================================================
u32 FbxGeometry::nanCount() const
{
    return nanCount_;
}

//===========================================================================
//! エラー情報を取得(成功時は空)
//===========================================================================
const std::string& FbxGeometry::error() const
{
    return error_;
}

//===========================================================================
//! ジオメトリが有効かどうか
//===========================================================================
bool FbxGeometry::isValid() const
{
    return is_valid_;
}