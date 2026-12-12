// Renderer.cpp : レンダリング処理の実装
#include "Graphics/Renderer.h"

#include <algorithm>
#include <vector>

#include "Graphics/GraphicsDevice.h"
#include "Graphics/Shader.h"
#include "Graphics/Mesh.h"
#include "Graphics/Camera.h"
#include "Graphics/Model.h"
#include "Resources/Texture.h"

#include "Core/Log.h"

using Microsoft::WRL::ComPtr;

namespace {
    // HLSL の cbuffer PerFrame と一致させる
    struct PerFrameData {
        Math::Float4x4 viewProj;
    };
}

Renderer::~Renderer() {
    Shutdown();
}

bool Renderer::Initialize(GraphicsDevice* device, Shader* shader, Mesh* mesh) {
    if (!device || !shader || !mesh) {
        Log::Error("Renderer::Initialize : invalid dependency.");
        return false;
    }
    device_ = device;
    shader_ = shader;
    mesh_   = mesh;

    D3D11_RASTERIZER_DESC rd{};
    rd.FillMode = D3D11_FILL_SOLID;
    rd.CullMode = D3D11_CULL_NONE;            // Phase 1 は巻順序依存を避ける
    rd.FrontCounterClockwise = FALSE;
    rd.DepthBias = 0;
    rd.SlopeScaledDepthBias = 0.0f;
    rd.DepthBiasClamp = 0.0f;
    rd.DepthClipEnable = TRUE;
    rd.ScissorEnable = FALSE;
    rd.AntialiasedLineEnable = FALSE;
    if (FAILED(device_->GetDevice()->CreateRasterizerState(&rd, rasterizerState_.ReleaseAndGetAddressOf()))) {
        Log::Error("CreateRasterizerState failed.");
        return false;
    }

    // 深度: 不透明(書き込み有) / 半透明(書き込み無)
    D3D11_DEPTH_STENCIL_DESC dd{};
    dd.DepthEnable = TRUE;
    dd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
    dd.DepthFunc = D3D11_COMPARISON_LESS;
    dd.StencilEnable = FALSE;
    if (FAILED(device_->GetDevice()->CreateDepthStencilState(&dd, depthStateOpaque_.ReleaseAndGetAddressOf()))) {
        Log::Error("CreateDepthStencilState(opaque) failed.");
        return false;
    }
    dd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    if (FAILED(device_->GetDevice()->CreateDepthStencilState(&dd, depthStateNoWrite_.ReleaseAndGetAddressOf()))) {
        Log::Error("CreateDepthStencilState(transparent) failed.");
        return false;
    }

    // ブレンドステート: Opaque / Alpha / Additive / Multiply
    D3D11_BLEND_DESC bd{};
    bd.AlphaToCoverageEnable = FALSE;
    auto& rt = bd.RenderTarget[0];
    rt.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;

    rt.BlendEnable = FALSE;
    rt.SrcBlend = D3D11_BLEND_ONE;
    rt.DestBlend = D3D11_BLEND_ZERO;
    rt.BlendOp = D3D11_BLEND_OP_ADD;
    rt.SrcBlendAlpha = D3D11_BLEND_ONE;
    rt.DestBlendAlpha = D3D11_BLEND_ZERO;
    rt.BlendOpAlpha = D3D11_BLEND_OP_ADD;
    if (FAILED(device_->GetDevice()->CreateBlendState(&bd, blendOpaque_.ReleaseAndGetAddressOf()))) {
        Log::Error("CreateBlendState(opaque) failed."); return false;
    }

    rt.BlendEnable = TRUE;
    rt.SrcBlend = D3D11_BLEND_SRC_ALPHA;
    rt.DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
    rt.BlendOp = D3D11_BLEND_OP_ADD;
    rt.SrcBlendAlpha = D3D11_BLEND_ONE;
    rt.DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
    rt.BlendOpAlpha = D3D11_BLEND_OP_ADD;
    if (FAILED(device_->GetDevice()->CreateBlendState(&bd, blendAlpha_.ReleaseAndGetAddressOf()))) {
        Log::Error("CreateBlendState(alpha) failed."); return false;
    }

    rt.SrcBlend = D3D11_BLEND_SRC_ALPHA;
    rt.DestBlend = D3D11_BLEND_ONE;
    rt.SrcBlendAlpha = D3D11_BLEND_ONE;
    rt.DestBlendAlpha = D3D11_BLEND_ONE;
    if (FAILED(device_->GetDevice()->CreateBlendState(&bd, blendAdditive_.ReleaseAndGetAddressOf()))) {
        Log::Error("CreateBlendState(additive) failed."); return false;
    }

    // multiply: 結果 = src * dest (src*dest + 0 として加算, D3D11 に MODULATE は無い)
    rt.SrcBlend = D3D11_BLEND_DEST_COLOR;
    rt.DestBlend = D3D11_BLEND_ZERO;
    rt.BlendOp = D3D11_BLEND_OP_ADD;
    rt.SrcBlendAlpha = D3D11_BLEND_ONE;
    rt.DestBlendAlpha = D3D11_BLEND_ZERO;
    rt.BlendOpAlpha = D3D11_BLEND_OP_ADD;
    if (FAILED(device_->GetDevice()->CreateBlendState(&bd, blendMultiply_.ReleaseAndGetAddressOf()))) {
        Log::Error("CreateBlendState(multiply) failed."); return false;
    }

    return true;
}

void Renderer::Render(const Camera& camera, f32 r, f32 g, f32 b, f32 a, f32 depth) {
    if (!device_ || !shader_ || !mesh_) return;

    ID3D11DeviceContext* context = device_->GetContext();
    if (!context) return;

    device_->Clear(r, g, b, a, depth);

    PerFrameData data{};
    data.viewProj = camera.ViewProjection();
    shader_->SetPerFrameData(context, &data, sizeof(data));
    shader_->Apply(context);

    context->RSSetState(rasterizerState_.Get());
    context->OMSetBlendState(blendOpaque_.Get(), nullptr, 0xffffffff);
    context->OMSetDepthStencilState(depthStateOpaque_.Get(), 0);

    mesh_->Draw(context);
}

void Renderer::RenderGroups(const Camera& camera, Shader& shader,
                            const Texture* defaultAlbedo, const Math::Float3& lightDir,
                            const DrawGroup* groups, u32 groupCount) {
    if (!device_ || !groups) return;
    ID3D11DeviceContext* context = device_->GetContext();
    if (!context) return;

    // バックバッファのクリアはCaller(Scene/Engine)が1度行う。ここでは行わない。
    shader.Apply(context);
    context->RSSetState(rasterizerState_.Get());

    struct ModelFrameData {
        Math::Float4x4 viewProj;
        Math::Float4x4 model;      // インスタンス/ノードのワールド変換
        Math::Float4   lightDir;
        Math::Float4   baseColor;
    };
    ModelFrameData data{};
    data.viewProj = camera.ViewProjection();
    data.lightDir = Math::Float4{ lightDir.x, lightDir.y, lightDir.z, 0.0f };

    const Math::Float3 camPos = camera.Position();
    static const ModelData::Material kFallback{};

    auto isTransparent = [](const ModelData::Material& m) {
        return m.blend != ModelData::BlendMode::Opaque || m.opacity < 0.999f;
    };
    auto pickBlend = [&](ModelData::BlendMode b) -> ID3D11BlendState* {
        switch (b) {
            case ModelData::BlendMode::Additive:  return blendAdditive_.Get();
            case ModelData::BlendMode::Multiply:  return blendMultiply_.Get();
            default:                              return blendAlpha_.Get();
        }
    };
    auto draw = [&](const ModelData::SubMesh& sm, const ModelData::Material& m,
                    const Math::Float4x4& world) {
        data.model = world;
        data.baseColor = Math::Float4{ m.baseColor.x, m.baseColor.y, m.baseColor.z, m.opacity };
        shader.SetPerFrameData(context, &data, static_cast<u32>(sizeof(data)));
        const Texture* albedo = m.albedo ? m.albedo : defaultAlbedo;
        if (albedo && albedo->GetSRV()) {
            ID3D11ShaderResourceView* srv = albedo->GetSRV();
            context->PSSetShaderResources(0, 1, &srv);
        }
        sm.mesh->Draw(context);
    };

    // 透明描画項目(全グループ×インスタンス×サブメッシュ)
    struct DrawItem {
        const ModelData::SubMesh* sm;
        const ModelData::Material* mat;
        const Math::Float4x4* world;
        f32 dist2;
    };

    const Math::Float4x4 identity = Math::Float4x4::Identity();

    // --- 不透明パス: 全グループを深度書込 ON で描画し、透明項目を集める ---
    context->OMSetBlendState(blendOpaque_.Get(), nullptr, 0xffffffff);
    context->OMSetDepthStencilState(depthStateOpaque_.Get(), 0);
    std::vector<DrawItem> transparents;
    for (u32 gi = 0; gi < groupCount; ++gi) {
        const DrawGroup& g = groups[gi];
        if (!g.model) continue;
        const auto& submeshes = g.model->SubMeshes();
        const auto& materials = g.model->Materials();
        const Math::Float4x4* worlds = g.worlds ? g.worlds : &identity;
        const u32 count = g.instanceCount ? g.instanceCount : 1;
        for (u32 u = 0; u < count; ++u) {
            const Math::Float4x4& world = worlds[u];
            for (const auto& sm : submeshes) {
                if (!sm.mesh) continue;
                const ModelData::Material& m =
                    (sm.materialIndex < materials.size()) ? materials[sm.materialIndex] : kFallback;
                if (!isTransparent(m)) { draw(sm, m, world); continue; }
                const Math::Float3 c = Math::TransformPoint(world, sm.center);
                const f32 dx = c.x - camPos.x, dy = c.y - camPos.y, dz = c.z - camPos.z;
                transparents.push_back({ &sm, &m, &world, dx * dx + dy * dy + dz * dz });
            }
        }
    }

    // --- グローバル遠景優先ソート(全グループの透明を1リストでソート) ---
    std::sort(transparents.begin(), transparents.end(),
        [](const DrawItem& a, const DrawItem& b) { return a.dist2 > b.dist2; });

    // ソート正当性チェック(初回のみ): dist2 が非増加 = 遠景優先で正しい
    if (!transparentReported_ && !transparents.empty()) {
        bool orderOk = true;
        for (size_t i = 1; i < transparents.size(); ++i) {
            if (transparents[i].dist2 > transparents[i - 1].dist2 + 1e-4f) { orderOk = false; break; }
        }
        Log::Info("TransparentSort global: %u items order=%s firstDist2=%.3f lastDist2=%.3f",
            static_cast<u32>(transparents.size()), orderOk ? "OK" : "FAIL",
            transparents.front().dist2, transparents.back().dist2);
        if (!orderOk) Log::Warn("Global transparent sort FAILED.");
        transparentReported_ = true;
    }

    if (!transparents.empty()) {
        context->OMSetDepthStencilState(depthStateNoWrite_.Get(), 0);
        for (const DrawItem& it : transparents) {
            context->OMSetBlendState(pickBlend(it.mat->blend), nullptr, 0xffffffff);
            draw(*it.sm, *it.mat, *it.world);
        }
    }
}

void Renderer::Shutdown() {
    rasterizerState_.Reset();
    depthStateOpaque_.Reset();
    depthStateNoWrite_.Reset();
    blendOpaque_.Reset();
    blendAlpha_.Reset();
    blendAdditive_.Reset();
    blendMultiply_.Reset();
    transparentReported_ = false;
    device_ = nullptr;
    shader_ = nullptr;
    mesh_   = nullptr;
}
