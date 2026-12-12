// Scene.cpp : シーン階層合成と描画実装
#include "Graphics/Scene.h"

#include <vector>

#include "Graphics/Renderer.h"
#include "Graphics/Shader.h"
#include "Graphics/Camera.h"
#include "Graphics/Model.h"

s32 Scene::AddNode(const Math::Float4x4& local, s32 parent) {
    SceneGraph::Node n;
    n.local = local;
    n.parent = parent;
    n.model = nullptr;
    nodes_.push_back(n);
    return static_cast<s32>(nodes_.size() - 1);
}

void Scene::SetModel(s32 node, const Model* model) {
    if (node < 0 || node >= static_cast<s32>(nodes_.size())) return;
    nodes_[static_cast<size_t>(node)].model = model;
}

void Scene::SetLocal(s32 node, const Math::Float4x4& local) {
    if (node < 0 || node >= static_cast<s32>(nodes_.size())) return;
    nodes_[static_cast<size_t>(node)].local = local;
}

void Scene::Clear() {
    nodes_.clear();
}

Math::Float4x4 Scene::WorldMatrix(s32 node) const {
    if (node < 0 || node >= static_cast<s32>(nodes_.size())) return Math::Float4x4::Identity();
    const SceneGraph::Node& n = nodes_[static_cast<size_t>(node)];
    Math::Float4x4 w = n.local;
    s32 depth = 0;
    s32 p = n.parent;
    while (p >= 0 && depth < kMaxDepth) {
        w = Math::Float4x4::Multiply(w, nodes_[static_cast<size_t>(p)].local);
        p = nodes_[static_cast<size_t>(p)].parent;
        ++depth;
    }
    return w;
}

void Scene::Render(Renderer& renderer, Shader& shader, const Camera& camera,
                   const Texture* defaultAlbedo, const Math::Float3& lightDir) const {
    if (nodes_.empty()) return;

    // 全ノードのワールド変換を先に計算(描画中ポインタが有効なように保持)
    std::vector<Math::Float4x4> worlds(nodes_.size());
    for (size_t i = 0; i < nodes_.size(); ++i) {
        worlds[i] = WorldMatrix(static_cast<s32>(i));
    }

    // model を持つノードをグループ化し、1回のグローバル2パスで描画(透明は全体でソート)
    std::vector<Renderer::DrawGroup> groups;
    groups.reserve(nodes_.size());
    for (size_t i = 0; i < nodes_.size(); ++i) {
        if (!nodes_[i].model) continue;
        Renderer::DrawGroup g;
        g.model = nodes_[i].model;
        g.worlds = &worlds[i];
        g.instanceCount = 1;
        groups.push_back(g);
    }
    if (groups.empty()) return;

    renderer.RenderGroups(camera, shader, defaultAlbedo, lightDir,
        groups.data(), static_cast<u32>(groups.size()));
}