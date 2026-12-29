#pragma once

// ASCII-only.
// Translucent spheres whose edge glows more than their middle (glass balls,
// expanding blast domes). Used only by NativeEffects::DrawPass, which owns the
// render target, viewport and the DxLib state sandwich.

#include <d3d11.h>
#include <DirectXMath.h>

struct SphereLook {
    DirectX::XMFLOAT3 center    = { 0.0f, 0.0f, 0.0f };
    float             radius    = 1.0f;
    DirectX::XMFLOAT3 color     = { 1.0f, 1.0f, 1.0f };    // authored for display (decoded to linear)
    float             opacity   = 1.0f;     // overall strength 0..1
    float             body      = 0.1f;     // strength at the middle
    float             rim       = 0.6f;     // extra strength at the silhouette
    float             highlight = 0.0f;     // strength of the glass-like white glint
    float             band      = 0.0f;     // strength of the bright line where it meets the ground
    float             groundY   = 0.0f;     // ground height used by the bright line
    float             bandWidth = 1.0f;     // height of the bright line (world units)
    float             clipAbove = 1.0e9f;   // nothing is drawn above this world height
};

namespace NativeSphere {

//! Draw one sphere (depth tested, never writes depth). False if the GPU objects could not be created.
bool Draw(ID3D11Device* dev, ID3D11DeviceContext* ctx, const DirectX::XMMATRIX& viewProj, const DirectX::XMFLOAT3& eye, const SphereLook& look);

//! Release GPU objects.
void Shutdown();

}    // namespace NativeSphere
