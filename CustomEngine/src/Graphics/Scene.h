// Scene.h : シーン階層ノードとモデル配置の合成管理
// ノードは親を持たせ local * parentWorld(行ベクトル)でワールド変換を合成する。
// model を持つノードを描画し、持たないノードはグループ(変換のみの中間ノード)として扱う。
#pragma once

#include <vector>

#include "Core/Types.h"
#include "Core/Math.h"

class Model;
class Renderer;
class Shader;
class Camera;
class Texture;

namespace SceneGraph {
    struct Node {
        Math::Float4x4 local;        // デフォルトは単位行列(Float4x4 のメンバ初期化)
        s32 parent = -1;             // 親ノード index, -1 はルート
        const Model* model = nullptr;
    };
}

class Scene {
public:
    s32 AddNode(const Math::Float4x4& local, s32 parent = -1);
    void SetModel(s32 node, const Model* model);
    void SetLocal(s32 node, const Math::Float4x4& local);
    void Clear();

    s32 NodeCount() const { return static_cast<s32>(nodes_.size()); }

    // 親チェーンを遡りワールド変換(行ベクトル)を合成する
    Math::Float4x4 WorldMatrix(s32 node) const;

    void Render(Renderer& renderer, Shader& shader, const Camera& camera,
                const Texture* defaultAlbedo, const Math::Float3& lightDir) const;

private:
    static constexpr s32 kMaxDepth = 64;
    std::vector<SceneGraph::Node> nodes_;
};