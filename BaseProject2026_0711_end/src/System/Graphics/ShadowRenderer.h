#pragma once
//---------------------------------------------------------------------------
//! @file   ShadowRenderer.h
//! @brief  Stage4 E4 night30: single directional-light shadow map for the
//!         native DX11 paths. Lazily created 2D D32 depth map + DSV + SRV,
//!         cleared and reused every pass (never per-frame allocations). The
//!         light uses the SAME direction as every native pass
//!         (normalize(0.35,-1,-0.4)); only the projection is ours (a light
//!         ortho built with the row-vector convention). Receivers sample the
//!         map through the SHADOW cbuffer (lightVP + bias + on-flag); with
//!         the flag off or a null SRV the PBR math is exactly the old math.
//!         Cascades/spot/point shadows = out of scope.
//---------------------------------------------------------------------------
#include <d3d11.h>
#include <wrl/client.h>
#include <DirectXMath.h>

using Microsoft::WRL::ComPtr;

class ShadowRenderer {
public:
    static ShadowRenderer& Get();

    //! Create the small always-bound param CB (cheap, done in GameRender::Init
    //! so receivers can bind it unconditionally). Depth map stays lazy.
    bool Init(ID3D11Device* device, ID3D11DeviceContext* ctx);
    void Shutdown();

    //! Depth-map size (power of two, default 2048; recreated only on change).
    bool BeginPass(UINT size, float bias, float normalOffset,
                   const DirectX::XMMATRIX& lightViewProj);

    //! Row-vector light VP (LookToLH + OrthographicLH, z in [0,1]). travel =
    //! direction the light travels. The eye sits UPSTREAM of the light, centered
    //! on `center`, and is snapped to whole texels so a moving focus does not
    //! make shadow edges shimmer.
    static DirectX::XMMATRIX BuildLightVP(const DirectX::XMFLOAT3& travel,
                                          const DirectX::XMFLOAT3& center,
                                          float orthoExtent, float range, UINT mapSize);

    ID3D11ShaderResourceView* Srv() const { return srv_.Get(); }
    ID3D11Buffer*             CbShadow() const { return cb_.Get(); }   // b1 (b2 on glass)
    ID3D11SamplerState*       CmpSampler() const { return cmp_.Get(); }
    bool HasMap() const { return srv_ != nullptr; }

private:
    ShadowRenderer() = default;
    struct ShadowCB {
        DirectX::XMFLOAT4X4 lightVP;   // row-vector, stored transposed as usual
        float  bias;                   // depth units (ortho is linear)
        float  flag;                   // 1 = shadowed shading on
        float  invTexel;               // 1/mapSize for the PCF taps
        float  normalOffset;           // world units along N (acne guard)
    };

    ID3D11Device*        device_ = nullptr;
    ID3D11DeviceContext* ctx_    = nullptr;
    ComPtr<ID3D11Texture2D>          depth_;
    ComPtr<ID3D11DepthStencilView>   dsv_;
    ComPtr<ID3D11ShaderResourceView> srv_;
    ComPtr<ID3D11Buffer>             cb_;
    ComPtr<ID3D11SamplerState>       cmp_;
    ComPtr<ID3D11DepthStencilState>  dsWrite_;   // for the depth-only pass
    UINT mapSize_ = 0;
};
