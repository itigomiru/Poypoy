#pragma once
//---------------------------------------------------------------------------
//! @file   SkinnedRenderer.h
//! @brief  CPU-skinning draw layer for the Stage4 DX11 path (extracted from
//!         --dx11-skin-probe; the probe keeps diagnostics only).
//!
//! The vertex chain is fixed and must not be reordered:
//!   raw * bonePalette(4-bone blend) * mesh-fit * model * view * proj
//! The mesh-fit normalization applies right after the bone palette (bind-pose
//! calibration), before the caller's per-instance world transform.
//!
//! Matrix convention stays inside this layer: the caller uses row-vector
//! DirectXMath matrices; shaders get the CPU-skinned final clip position
//! directly (no matrix CB), so no transposing is involved.
//---------------------------------------------------------------------------
#include <d3d11.h>
#include <wrl/client.h>
#include <DirectXMath.h>
#include <vector>

class SkinnedMesh;

class SkinnedRenderer {
public:
    static SkinnedRenderer& Get();

    //! Must be called with the same device as GameRender/RendererDX11.
    bool Init(ID3D11Device* device, ID3D11DeviceContext* context);
    void Shutdown();
    bool Initialized() const { return ready_; }

    //! Upload one SkinnedMesh; returns a 1-origin handle (0 on failure).
    unsigned LoadMesh(SkinnedMesh* mesh);
    unsigned MeshCount() const { return (unsigned)assets_.size() - 1u; }

    //! Draw one skinned pose. palette must contain the mesh bone matrices; if
    //! empty, bind pose is assumed (identity palette). model is the per-
    //! instance world transform (identity for a probe-style centered draw).
    //! E4-C: optional baseColor/emissive textures (sampled when non-null;
    //! emissive added after shading in HDR). Null = old flat look.
    //! E4 night28 (transparent): baseColor.a feeds the PS output alpha for
    //! SRC_ALPHA blending (opaque blend ignores it); depthWrite=false selects
    //! the no-depth-write DS (used by the transparent pass).
    void Draw(unsigned handle, const std::vector<DirectX::XMFLOAT4X4>& palette,
              const DirectX::XMMATRIX& model,
              const DirectX::XMFLOAT4& baseColor,
              const DirectX::XMMATRIX& view, const DirectX::XMMATRIX& proj,
              ID3D11ShaderResourceView* baseSrv = nullptr,
              ID3D11ShaderResourceView* emissiveSrv = nullptr,
              bool depthWrite = true);

    //! Phase3 (PBR unification): Cook-Torrance PBR draw, math-identical to the
    //! static GameRender PBR (shared PbrShading::FragLib()). Differences by
    //! design: normals/tangents/bitangents are skinned (palette rotation
    //! applied) because GGX is specular-sensitive; rough/metal come from the
    //! caller (same CLI/FBX precedence as static). Best-effort shaders: if
    //! PbrAvailable() is false this is a no-op (caller must stay on Draw()).
    void DrawPbr(unsigned handle, const std::vector<DirectX::XMFLOAT4X4>& palette,
                 const DirectX::XMMATRIX& model,
                 const DirectX::XMFLOAT4& baseColor,
                 const DirectX::XMFLOAT3& eyePos,
                 const DirectX::XMMATRIX& view, const DirectX::XMMATRIX& proj,
                 ID3D11ShaderResourceView* baseSrv,
                 ID3D11ShaderResourceView* emissiveSrv,
                 ID3D11ShaderResourceView* roughSrv,
                 ID3D11ShaderResourceView* metalSrv,
                 ID3D11ShaderResourceView* normalSrv,
                   float rough, float metal, float ambient, float lightIntensity,
                   bool depthWrite = true,
                   // E4 night30 (dev --native-shadow): optional shadow lookup.
                   // Null + flag-off CB = exact pre-night30 skinned math.
                   ID3D11ShaderResourceView* shadowSrv = nullptr,
                   ID3D11Buffer* shadowCb = nullptr,
                   ID3D11SamplerState* shadowCmp = nullptr);

    //! E4 night30 (dev flag --native-shadow): depth-only draw of one skinned
    //! pose into the currently bound shadow DSV (ShadowRenderer::BeginPass
    //! binds it). Reuses the exact per-draw CPU skinning chain, so the cast
    //! silhouette follows the same palette/animation as the color pass.
    void DrawDepth(unsigned handle, const std::vector<DirectX::XMFLOAT4X4>& palette,
                   const DirectX::XMMATRIX& model, const DirectX::XMMATRIX& lightViewProj);

    //! True when the PBR shader pair compiled and the input layout was built.
    bool PbrAvailable() const { return psPbr_ != nullptr; }

    //! Debug aid: tint each vertex by its top bone index (skinning regions).
    void SetDebugColorByBone(bool enable) { debugColorByBone_ = enable; }

private:
    struct Asset {
        SkinnedMesh* mesh = nullptr;
        Microsoft::WRL::ComPtr<ID3D11Buffer> vb;          // DYNAMIC, per-vertex
        Microsoft::WRL::ComPtr<ID3D11Buffer> ib;          // DEFAULT
        UINT indexCount = 0;
        // Phase3: bind-pose per-vertex tangent/bitangent (CPU-computed from
        // the triangle UV basis; SkinnedMesh/assimp untouched). Empty if no
        // valid UVs; skinned PBR then shades flat normals.
        std::vector<DirectX::XMFLOAT3> tan;
        std::vector<DirectX::XMFLOAT3> bit;
    };

    bool CreateResources(ID3D11Device* device);

    ID3D11Device* device_ = nullptr;
    ID3D11DeviceContext* context_ = nullptr;
    bool ready_ = false;
    bool debugColorByBone_ = false;

    Microsoft::WRL::ComPtr<ID3D11VertexShader> vs_;
    Microsoft::WRL::ComPtr<ID3D11PixelShader>  ps_;
    Microsoft::WRL::ComPtr<ID3D11InputLayout>  layout_;
    Microsoft::WRL::ComPtr<ID3D11VertexShader> vsPbr_;     // Phase3 PBR pair
    Microsoft::WRL::ComPtr<ID3D11PixelShader>  psPbr_;
    Microsoft::WRL::ComPtr<ID3D11InputLayout>  layoutPbr_;
    Microsoft::WRL::ComPtr<ID3D11VertexShader> vsDepth_;   // E4 night30 depth-only pair
    Microsoft::WRL::ComPtr<ID3D11PixelShader>  psDepth_;
    Microsoft::WRL::ComPtr<ID3D11InputLayout>  layoutDepth_;
    Microsoft::WRL::ComPtr<ID3D11Buffer>       cbuffer_;   // b0: lightDir+baseColor(+Phase3 eyePos/material)
    Microsoft::WRL::ComPtr<ID3D11RasterizerState> rs_;
    Microsoft::WRL::ComPtr<ID3D11DepthStencilState> ds_;
    Microsoft::WRL::ComPtr<ID3D11DepthStencilState> dsNoWrite_;   // night28 transparent pass
    Microsoft::WRL::ComPtr<ID3D11SamplerState>      sampler_;   // E4-C linear/wrap

    std::vector<Asset> assets_;   // index 0 unused (handle origin)
};
