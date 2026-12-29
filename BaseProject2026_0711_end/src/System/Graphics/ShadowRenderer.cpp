//---------------------------------------------------------------------------
//! @file   ShadowRenderer.cpp
//! @brief  Stage4 E4 night30: shadow map owner (see ShadowRenderer.h). ASCII
//!         comments only. Resources are created lazily, reused across frames
//!         and recreated only when the map size changes.
//---------------------------------------------------------------------------
#include "System/Graphics/ShadowRenderer.h"
#include "System/Graphics/PbrShading.h"

#include <cmath>
#include <cstring>

using namespace DirectX;

ShadowRenderer& ShadowRenderer::Get()
{
    static ShadowRenderer s_inst;
    return s_inst;
}

XMMATRIX ShadowRenderer::BuildLightVP(const XMFLOAT3& travel, const XMFLOAT3& center,
                                      float orthoExtent, float range, UINT mapSize)
{
    const XMVECTOR d  = XMVector3Normalize(XMVectorSet(travel.x, travel.y, travel.z, 0.0f));
    const XMVECTOR up = XMVectorSet(1.0f, 0.0f, 0.0f, 0.0f);   // never parallel to a down-light
    // Snap the focus to the texel grid in light space.
    const XMMATRIX rot   = XMMatrixLookToLH(XMVectorZero(), d, up);
    const float    texel = (mapSize > 0) ? (orthoExtent * 2.0f / (float)mapSize) : 1.0f;
    XMFLOAT3 c; XMStoreFloat3(&c, XMVector3TransformNormal(XMLoadFloat3(&center), rot));
    c.x = floorf(c.x / texel) * texel;
    c.y = floorf(c.y / texel) * texel;
    const XMMATRIX view = rot * XMMatrixTranslation(-c.x, -c.y, -c.z + range * 0.5f);
    const XMMATRIX proj = XMMatrixOrthographicLH(orthoExtent * 2.0f, orthoExtent * 2.0f, 0.0f, range);
    return view * proj;
}

bool ShadowRenderer::Init(ID3D11Device* device, ID3D11DeviceContext* ctx)
{
    if (cb_ != nullptr) return true;
    device_ = device; ctx_ = ctx;
    if (device == nullptr || ctx == nullptr) return false;

    // Param CB: always bindable so the receivers can read flag=0 safely even
    // before any map exists.
    D3D11_BUFFER_DESC cbd{}; cbd.ByteWidth = (UINT)sizeof(ShadowCB);
    cbd.Usage = D3D11_USAGE_DYNAMIC; cbd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    cbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if (FAILED(device->CreateBuffer(&cbd, nullptr, &cb_))) return false;
    // Deterministic "shadows off" initial state (flag=0): receivers take the
    // identical pre-night30 code path until a BeginPass enables them.
    ShadowCB init{};
    init.flag = 0.0f; init.bias = 0.0f;
    D3D11_MAPPED_SUBRESOURCE mp0{};
    if (SUCCEEDED(ctx->Map(cb_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mp0))) {
        memcpy(mp0.pData, &init, sizeof(ShadowCB));
        ctx->Unmap(cb_.Get(), 0);
    }

    // Depth-write state for the cast pass.
    D3D11_DEPTH_STENCIL_DESC dsd{};
    dsd.DepthEnable    = TRUE;
    dsd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
    dsd.DepthFunc      = D3D11_COMPARISON_LESS_EQUAL;
    dsd.StencilEnable  = FALSE;
    if (FAILED(device->CreateDepthStencilState(&dsd, &dsWrite_))) return false;

    // Comparison sampler: PCF taps SampleCmpLevelZero against the stored z.
    // Border (1,1,1,1) = outside the ortho volume reads LIT, so geometry that
    // falls outside the shadow map simply draws unshadowed (documented limit).
    // The COMPARISON filter is mandatory: SampleCmp through a plain filter is
    // undefined behaviour.
    D3D11_SAMPLER_DESC sd{};
    sd.Filter         = D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;
    sd.AddressU       = D3D11_TEXTURE_ADDRESS_BORDER;
    sd.AddressV       = D3D11_TEXTURE_ADDRESS_BORDER;
    sd.AddressW       = D3D11_TEXTURE_ADDRESS_BORDER;
    sd.ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL;
    sd.BorderColor[0] = 1.0f; sd.BorderColor[1] = 1.0f; sd.BorderColor[2] = 1.0f; sd.BorderColor[3] = 1.0f;
    sd.MinLOD = 0.0f; sd.MaxLOD = 0.0f;
    if (FAILED(device->CreateSamplerState(&sd, &cmp_))) return false;
    return true;
}

void ShadowRenderer::Shutdown()
{
    depth_ = nullptr; dsv_ = nullptr; srv_ = nullptr; cb_ = nullptr;
    cmp_ = nullptr; dsWrite_ = nullptr; mapSize_ = 0;
    device_ = nullptr; ctx_ = nullptr;
}

bool ShadowRenderer::BeginPass(UINT size, float bias, float normalOffset,
                               const XMMATRIX& lightViewProj)
{
    if (device_ == nullptr || ctx_ == nullptr) return false;
    if (size == 0) return false;
    if (depth_ == nullptr || mapSize_ != size) {
        srv_ = nullptr; dsv_ = nullptr; depth_ = nullptr;
        D3D11_TEXTURE2D_DESC td{};
        td.Width = size; td.Height = size; td.MipLevels = 1; td.ArraySize = 1;
        // TYPELESS + typed views: D32 depth view for the cast pass, R32 float
        // view for the receiver (DXGI_FORMAT_D32_FLOAT_SRV would be a newer
        // DXGI enum than the project's SDK exposes; typeless is D3D11.0 core).
        td.Format = DXGI_FORMAT_R32_TYPELESS;
        td.SampleDesc.Count = 1; td.Usage = D3D11_USAGE_DEFAULT;
        td.BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
        if (FAILED(device_->CreateTexture2D(&td, nullptr, &depth_))) { mapSize_ = 0; return false; }
        D3D11_DEPTH_STENCIL_VIEW_DESC dvd{};
        dvd.Format = DXGI_FORMAT_D32_FLOAT;
        dvd.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;
        if (FAILED(device_->CreateDepthStencilView(depth_.Get(), &dvd, &dsv_))) { depth_ = nullptr; mapSize_ = 0; return false; }
        // Shader-readable view of the same surface.
        D3D11_SHADER_RESOURCE_VIEW_DESC svd{};
        svd.Format = DXGI_FORMAT_R32_FLOAT;
        svd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
        svd.Texture2D.MipLevels = 1;
        if (FAILED(device_->CreateShaderResourceView(depth_.Get(), &svd, &srv_))) {
            dsv_ = nullptr; depth_ = nullptr; mapSize_ = 0; return false;
        }
        mapSize_ = size;
    }

    // Upload params (flag=1: receivers do the shadow term from now on).
    ShadowCB cb{};
    XMStoreFloat4x4(&cb.lightVP, XMMatrixTranspose(lightViewProj));
    cb.bias = bias;
    cb.flag = 1.0f;
    cb.invTexel = 1.0f / (float)size;
    cb.normalOffset = normalOffset;
    D3D11_MAPPED_SUBRESOURCE mp{};
    if (FAILED(ctx_->Map(cb_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mp))) return false;
    memcpy(mp.pData, &cb, sizeof(ShadowCB));
    ctx_->Unmap(cb_.Get(), 0);

    // The map may still be bound for reading from the previous frame.
    ID3D11ShaderResourceView* none[2] = { nullptr, nullptr };
    ctx_->PSSetShaderResources(5, 2, none);

    // Depth-only OM state: no color target, shadow DSV, cleared to far=1.
    ctx_->OMSetRenderTargets(0, nullptr, dsv_.Get());
    ctx_->ClearDepthStencilView(dsv_.Get(), D3D11_CLEAR_DEPTH, 1.0f, 0);
    ctx_->OMSetDepthStencilState(dsWrite_.Get(), 0);
    D3D11_VIEWPORT vp{ 0.0f, 0.0f, (FLOAT)size, (FLOAT)size, 0.0f, 1.0f };
    ctx_->RSSetViewports(1, &vp);
    D3D11_RECT sc{ 0, 0, (LONG)size, (LONG)size };
    ctx_->RSSetScissorRects(1, &sc);
    return true;
}
