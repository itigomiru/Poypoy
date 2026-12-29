#pragma once
//---------------------------------------------------------------------------
//! @file   GameRender.h
//! @brief  Game mesh draw layer (Stage 4 seam). Loads FBX meshes via Assimp,
//!         draws through a shared static shader/state set. Matrix convention
//!         is baked in: CPU DirectXMath row-vector, cbuffer stores
//!         XMMatrixTranspose(matrix), HLSL uses mul(v, M). All callers pass
//!         plain row-vector matrices and never think about packing.
//---------------------------------------------------------------------------
#include "SurfaceShading.h"
#include "GameSceneObject.h"
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <DirectXMath.h>
#include <vector>
#include <cstdint>

using Microsoft::WRL::ComPtr;

struct GameMeshVert {
    float px, py, pz;
    float nx, ny, nz;
    float u, v;
    // E4 night26: tangent-space basis, stored in loaded/world space alongside
    // the position and normal. Consumed ONLY by the tangent-space PBR variant
    // (m_layoutTbn); Lambert / Material / base-PBR read just the 32B prefix
    // (pos,nrm,uv) through m_layout, so those paths are unaffected.
    float tx, ty, tz;
    float bx, by, bz;
};

class GameRender {
public:
    static GameRender& Get();

    bool Init(ID3D11Device* device, ID3D11DeviceContext* ctx);
    void Shutdown();

    //! Load an FBX (mesh vertices transformed by absolute node transform).
    //! Returns handle (>=1) or 0 on failure. boxOut (optional) receives
    //! [minx,miny,minz,maxx,maxy,maxz] in raw loaded space.
    unsigned LoadMesh(const char* path, float* boxOut = nullptr, int materialIndex = -1);
    //! Number of materials in the file (0 = unreadable).
    static unsigned CountMaterials(const char* path);
    //! Reason for the most recent LoadMesh failure (empty when success).
    static const std::string& LastLoadError();

    //! Draw one instance. model is a row-vector world matrix (world * view *
    //! proj is computed here; transposition for the cbuffer is internal).
    void Draw(unsigned handle, const DirectX::XMMATRIX& model,
              const DirectX::XMFLOAT4& color,
              const DirectX::XMMATRIX& view, const DirectX::XMMATRIX& proj);

    //! Draw with material data (E4-B-B): emissive added to the shaded color,
    //! baseColor.a used as output alpha (blend state is the caller's choice).
    //! Separate PS variant; Draw above keeps the original single PS.
    //! E4-C: optional baseColor/emissive textures (sampled when non-null,
    //! tinted by baseColor.rgb; emissive added in HDR). Null = old flat look.
    void DrawMaterial(unsigned handle, const DirectX::XMMATRIX& model,
                      const DirectX::XMFLOAT4& baseColor, const DirectX::XMFLOAT4& emissive,
                      const DirectX::XMMATRIX& view, const DirectX::XMMATRIX& proj,
                      ID3D11ShaderResourceView* baseSrv = nullptr,
                      ID3D11ShaderResourceView* emissiveSrv = nullptr,
                      bool flatColor = false);

    //! E4 Phase2 (PBR): Cook-Torrance GGX + Smith + Schlick, ported from the
    //! `--pbr-probe` reference math but driven by REAL vertex normals and the
    //! REAL camera eyePos (the probe used a fake dome normal + fixed eye). The
    //! probe's Reinhard+gamma tonemap is intentionally NOT applied here: output
    //! is linear HDR and the caller's existing blit tonemaps it.
    //! eyePos = camera world position. rough/metal are fallback scalars used when
    //! the optional t2/t3 maps are null. texFlags.x/y/z gate t0/t1/t2/t3 sampling
    //! (base, emissive, roughness, metalness); null maps are never dereferenced.
    //! alpha out = baseColor.a (blend handled by the caller's states, as in
    //! DrawMaterial). lightIntensity scales the direct (diffuse+spec) term so the
    //! physically-normalized (/PI) diffuse lands in the game's HDR exposure -- the
    //! probe folded this into a Reinhard+gamma tonemap that is intentionally not
    //! ported here, so the game supplies its own irradiance scalar.
    //! E4 night26: optional normalSrv (tangent-space normal map). When non-null
    //! AND the mesh carries a tangent basis (always true for textured meshes),
    //! DrawPbr switches to the tangent-space PS (m_psPbrTbn) so surface detail
    //! from the normal map perturbs the shading. When null, it uses the original
    //! flat-normal PBR PS (m_psPbr) exactly as before (bit-identical fallback).
    void DrawPbr(unsigned handle, const DirectX::XMMATRIX& model,
                 const DirectX::XMFLOAT4& baseColor, const DirectX::XMFLOAT4& emissive,
                 const DirectX::XMFLOAT3& eyePos, float rough, float metal, float ambient,
                 float lightIntensity,
                 const DirectX::XMMATRIX& view, const DirectX::XMMATRIX& proj,
                 ID3D11ShaderResourceView* baseSrv = nullptr,
                 ID3D11ShaderResourceView* emissiveSrv = nullptr,
                 ID3D11ShaderResourceView* roughnessSrv = nullptr,
                 ID3D11ShaderResourceView* metallicSrv = nullptr,
                 ID3D11ShaderResourceView* normalSrv = nullptr,
                 // E4 night30 (dev --native-shadow): optional shadow lookup.
                 // All three null (or flag-off CB) = exact pre-night30 math.
                 ID3D11ShaderResourceView* shadowSrv = nullptr,
                 ID3D11Buffer* shadowCb = nullptr,
                 ID3D11SamplerState* shadowCmp = nullptr,
                 SurfaceShading::Style style = SurfaceShading::Style::Default);

    //! PBR PS available? (true after successful Init)
    //! Cut away everything above a world height in the following draws (nullptr = off).
    void SetClipAbove(const float* height);

    bool HasPbrPS() const { return m_psPbr != nullptr; }

    // E4 night29 (Crystal glass, dev flag --native-crystal-glass):
    // Screen-space refraction variant of the tangent-space PBR path for the
    // Crystal meshes. Fully optional: every step is best-effort at Init and
    // every function below returns false when unavailable, so the caller can
    // fall back to DrawPbr (old look) at any time. No effect on other meshes.
    bool CrystalGlassReady() const;

    //! Glass tuning (the caller forwards CLI overrides; tints stay constants
    //! inside this layer).
    void SetGlassParams(float refrScale, float refrMix, float fresnel, float emisScale);

    //! Copy the current HDR scene into the glass background SRV. Call right
    //! before the glass draws (after all opaque geometry, before blended
    //! geometry). The copy texture is reused across frames and lazily
    //! created/resized only when the resolution changes.
    bool PrepareGlass(ID3D11Resource* hdrSource, UINT width, UINT height);

    //! Glass variant of DrawPbr. Requires a normal-mapped mesh (TBN path) AND
    //! a successful PrepareGlass this frame. Returns false when unavailable so
    //! the caller can draw through DrawPbr.
    bool DrawPbrGlass(unsigned handle, const DirectX::XMMATRIX& model,
                      const DirectX::XMFLOAT4& baseColor, const DirectX::XMFLOAT4& emissive,
                      const DirectX::XMFLOAT3& eyePos, float rough, float metal, float ambient,
                      float lightIntensity,
                      const DirectX::XMMATRIX& view, const DirectX::XMMATRIX& proj,
                      ID3D11ShaderResourceView* baseSrv,
                      ID3D11ShaderResourceView* emissiveSrv,
                      ID3D11ShaderResourceView* roughnessSrv,
                      ID3D11ShaderResourceView* metallicSrv,
                      ID3D11ShaderResourceView* normalSrv,
                      ID3D11ShaderResourceView* shadowSrv = nullptr,
                      ID3D11Buffer* shadowCb = nullptr,
                      ID3D11SamplerState* shadowCmp = nullptr);

    // E4 night30 (dev flag --native-shadow): depth-only draw of a static mesh
    // into the currently bound shadow DSV (ShadowRenderer::BeginPass binds it;
    // the caller restores color state afterwards). mvp = model * lightViewProj.
    void DrawDepth(unsigned handle, const DirectX::XMMATRIX& model,
                   const DirectX::XMMATRIX& lightViewProj);

    //! Draw a whole scene of per-object transforms (Stage4 step 2/3). Static
    //! entries combine fit*S*R*T and go through Draw; skinned entries go
    //! through SkinnedRenderer with the AnimationController bone palette
    //! (order raw * palette * mesh-fit * transform, kept inside that layer).
    //! Defined in GameRender.cpp.
    void DrawScene(const std::vector<GameSceneObject>& objects,
                   const DirectX::XMMATRIX& view, const DirectX::XMMATRIX& proj);

    bool Initialized() const { return m_vs != nullptr; }

private:
    struct MeshData {
        ComPtr<ID3D11Buffer> vb, ib;
        UINT                 indexCount = 0;
    };

    GameRender() = default;

    ID3D11Device*          m_device = nullptr;
    ID3D11DeviceContext*   m_ctx    = nullptr;
    ComPtr<ID3D11VertexShader> m_vs;
    ComPtr<ID3D11VertexShader> m_vsTbn;    // E4 night26 tangent-space PBR variant VS
    ComPtr<ID3D11PixelShader>  m_ps;
    ComPtr<ID3D11PixelShader>  m_psMat;    // E4-B-B material variant
    ComPtr<ID3D11PixelShader>  m_psPbr;    // E4 Phase2 PBR variant (flat normal)
    ComPtr<ID3D11PixelShader>  m_psPbrTbn; // E4 night26 PBR variant (normal-mapped)
    ComPtr<ID3D11PixelShader>  m_psPbrGlass; // E4 night29 Crystal glass (TBN + screen refraction)
    ComPtr<ID3D11PixelShader>  m_psDepth;    // E4 night30 depth-only PS (shadow cast pass)
    ComPtr<ID3D11InputLayout>  m_layout;
    ComPtr<ID3D11InputLayout>  m_layoutTbn; // E4 night26 5-element layout (adds tan/bit)
    ComPtr<ID3D11Buffer>       m_cb;
    ComPtr<ID3D11Buffer>       m_cbMat;    // E4-B-B material variant
    ComPtr<ID3D11Buffer>       m_cbPbr;    // E4 Phase2 PBR variant
    void BindClip();
    ComPtr<ID3D11Buffer>       m_cbClip;   // world clip plane (VS b4)
    ComPtr<ID3D11Buffer>       m_cbGlass;  // E4 night29 glass params (b1)
    ComPtr<ID3D11RasterizerState> m_rs;
    ComPtr<ID3D11SamplerState>    m_sampler;   // E4-C texture sampling (linear/wrap)
    ComPtr<ID3D11SamplerState>    m_samplerClamp; // E4 night29 background copy (linear/clamp)
    // E4 night29 glass background (HDR copy; reused, resized lazily)
    ComPtr<ID3D11Texture2D>          m_glassBg;
    ComPtr<ID3D11ShaderResourceView> m_glassSrv;
    UINT     m_glassW = 0, m_glassH = 0;
    DirectX::XMFLOAT2 m_glassInvVP = { 0.0f, 0.0f };
    // E4 night29 glass tuning (defaults; caller may override via SetGlassParams)
    float    m_gRefrScale = 0.10f;   // screen-space refraction offset strength
    float    m_gRefrMix   = 0.65f;    // how much of the shaded color the refraction replaces
    float    m_gFresnel   = 0.45f;     // fresnel rim reflection strength
    float    m_gEmisScale = 0.8f;     // emissive multiplier (crystal glow)
    DirectX::XMFLOAT4 m_gRefrTint  = { 0.62f, 0.92f, 0.88f, 1.0f }; // teal tint on the refracted background
    DirectX::XMFLOAT4 m_gFresTint  = { 0.55f, 0.68f, 0.66f, 1.0f }; // fresnel rim color (white-teal)
    bool                       m_ready = false;
    std::vector<MeshData>      m_meshes;   // index 0 unused
};
