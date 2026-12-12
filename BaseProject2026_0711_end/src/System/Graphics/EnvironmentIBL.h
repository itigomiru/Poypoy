#pragma once
//---------------------------------------------------------------------------
//! @file   EnvironmentIBL.h
//! @brief  Stage4 E4 night30c (dev flag --native-ibl): image-based lighting for
//!         the native DX11 PBR. Generates a procedural sky cube-map ONCE at
//!         Init (6 faces, float, full precomputed mip chain) and owns its SRV +
//!         linear sampler + a small always-bound param CB (on-flag / intensity /
//!         ambient-scale / maxMip). Receivers sample it through the IBL cbuffer;
//!         with the flag off or a null SRV the PBR math is exactly the old math
//!         (the CB defaults ambScale=1 and flag=0). No external HDR asset and no
//!         cubemap loader is involved - the sky is self-contained. Diffuse IBL
//!         (albedo & metallic aware) + specular IBL (roughness -> mip, existing
//!         FSchlick F0); the GGX/Smith/Schlick direct terms are untouched.
//---------------------------------------------------------------------------
#include <d3d11.h>
#include <wrl/client.h>

using Microsoft::WRL::ComPtr;

class EnvironmentIBL {
public:
    static EnvironmentIBL& Get();

    //! Create the always-bound param CB (cheap) and, when --native-ibl is set,
    //! the procedural sky cube-map + SRV + sampler. Done once in GameRender::Init;
    //! the CB is created even when IBL is off so receivers can bind it
    //! unconditionally (flag=0 => old math). Scene re-entry safe (re-Init after
    //! Shutdown rebuilds; nothing is allocated per frame).
    void Init(ID3D11Device* device, ID3D11DeviceContext* ctx);
    void Shutdown();

    ID3D11ShaderResourceView* Srv() const { return srv_.Get(); }       // t6 (t7 on glass)
    ID3D11Buffer*             Cb() const { return cb_.Get(); }        // b2 (b3 on glass)
    ID3D11SamplerState*       Sampler() const { return smp_.Get(); }  // s2 (s3 on glass)
    bool HasMap() const { return srv_ != nullptr; }
    float EnvMipMax() const { return envMipMax_; }

private:
    EnvironmentIBL() = default;
    struct IblCB {
        float iblOn;          // 1 = IBL shading on (gates everything in the PS)
        float iblIntensity;   // overall IBL energy scale
        float iblAmbScale;    // scalar-ambient multiplier (avoids double-add)
        float envMipMax;      // highest cube mip index (roughness -> mip level)
    };

    //! Generate the 6-face sky and build the cube texture + SRV + sampler.
    //! Sets envMipMax_. Best-effort: a failure leaves srv_ null (IBL silently off).
    void BuildSky(ID3D11Device* device);

    ID3D11Device*        device_ = nullptr;
    ID3D11DeviceContext* ctx_    = nullptr;
    ComPtr<ID3D11Texture2D>           cube_;
    ComPtr<ID3D11ShaderResourceView>  srv_;
    ComPtr<ID3D11SamplerState>        smp_;
    ComPtr<ID3D11Buffer>              cb_;
    float envMipMax_ = 0.0f;
};