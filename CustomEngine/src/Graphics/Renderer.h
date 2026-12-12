// Renderer.h : 1フレーム分のレンダリング処理
#pragma once

#include <wrl/client.h>
#include <d3d11.h>

#include "Core/Types.h"
#include "Core/Math.h"

class GraphicsDevice;
class Shader;
class Mesh;
class Camera;
class Model;
class Texture;

class Renderer {
public:
    Renderer() = default;
    ~Renderer();

    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

    bool Initialize(GraphicsDevice* device, Shader* shader, Mesh* mesh);
    void Render(const Camera& camera, f32 r, f32 g, f32 b, f32 a, f32 depth);
    // モデル + ワールド変換配列で1グループを表す。Scene はノードごとにこれを作る。
    struct DrawGroup {
        const Model* model = nullptr;
        const Math::Float4x4* worlds = nullptr;
        u32 instanceCount = 0;
    };

    // 複数グループを不透明→半透明のグローバル2パスで描画。
    // 半透明は全グループのサブメッシュを1リストに集約しカメラ距離で遠景優先ソートする。
    // バックバッファのクリアはCallerの責務。worlds が nullptr のグループは単位行列1体扱い。
    void RenderGroups(const Camera& camera, Shader& shader,
                      const Texture* defaultAlbedo, const Math::Float3& lightDir,
                      const DrawGroup* groups, u32 groupCount);
    void Shutdown();

private:
    GraphicsDevice* device_ = nullptr;
    Shader*         shader_ = nullptr;
    Mesh*           mesh_   = nullptr;

    Microsoft::WRL::ComPtr<ID3D11RasterizerState>   rasterizerState_;
    Microsoft::WRL::ComPtr<ID3D11DepthStencilState> depthStateOpaque_;
    Microsoft::WRL::ComPtr<ID3D11DepthStencilState> depthStateNoWrite_;
    Microsoft::WRL::ComPtr<ID3D11BlendState>        blendOpaque_;
    Microsoft::WRL::ComPtr<ID3D11BlendState>        blendAlpha_;
    Microsoft::WRL::ComPtr<ID3D11BlendState>        blendAdditive_;
    Microsoft::WRL::ComPtr<ID3D11BlendState>        blendMultiply_;

    bool transparentReported_ = false;
};
