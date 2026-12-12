// Model.h : 読み込み済み3Dモデルのデータ構造 (Mesh 集合 + Material 集合)
#pragma once

#include <string>
#include <memory>
#include <vector>

#include "Core/Types.h"
#include "Core/Math.h"
#include "Graphics/Mesh.h"

class Texture;

namespace ModelData {

    // シェーダ/入力レイアウトと一致させる頂点形式
    struct LitVertex {
        Math::Float3 position;
        Math::Float3 normal;
        Math::Float2 texCoord;
    };

    enum class BlendMode { Opaque, AlphaBlend, Additive, Multiply };

    struct Material {
        Math::Float3 baseColor = { 1.0f, 1.0f, 1.0f };
        f32   opacity   = 1.0f;
        bool  twoSided  = false;
        BlendMode blend = BlendMode::Opaque;

        // マテリアルの albedo テクスチャ(所有せず参照のみ。TextureManager が保持)
        const Texture* albedo = nullptr;
    };

    struct SubMesh {
        std::unique_ptr<Mesh> mesh;
        u32 materialIndex = 0;
        Math::Float3 center = { 0.0f, 0.0f, 0.0f };  // 半透明ソート用の代表点
        Math::Float2 uvMin = { 0.0f, 0.0f };         // テクスチャUV範囲(検証/確認用)
        Math::Float2 uvMax = { 0.0f, 0.0f };
    };

} // namespace ModelData

class Model {
public:
    const std::string& Name() const { return name_; }
    void SetName(const std::string& name) { name_ = name; }

    const std::vector<ModelData::SubMesh>& SubMeshes() const { return submeshes_; }
    const std::vector<ModelData::Material>& Materials() const { return materials_; }

    void AddSubMesh(std::unique_ptr<Mesh> mesh, u32 materialIndex, const Math::Float3& center,
                    const Math::Float2& uvMin = { 0.0f, 0.0f }, const Math::Float2& uvMax = { 0.0f, 0.0f }) {
        ModelData::SubMesh sm;
        sm.mesh = std::move(mesh);
        sm.materialIndex = materialIndex;
        sm.center = center;
        sm.uvMin = uvMin;
        sm.uvMax = uvMax;
        submeshes_.push_back(std::move(sm));
    }
    u32 AddMaterial(const ModelData::Material& m) {
        materials_.push_back(m);
        return static_cast<u32>(materials_.size() - 1);
    }

    void SetBounds(const Math::Float3& center, f32 radius) { center_ = center; radius_ = radius; }
    const Math::Float3& Center() const { return center_; }
    f32 Radius() const { return radius_; }

    u32 VertexCount() const { return vertexCount_; }
    void AddVertexCount(u32 n) { vertexCount_ += n; }

private:
    std::string name_;
    std::vector<ModelData::SubMesh> submeshes_;
    std::vector<ModelData::Material> materials_;
    Math::Float3 center_ = { 0, 0, 0 };
    f32 radius_ = 0.0f;
    u32 vertexCount_ = 0;
};
