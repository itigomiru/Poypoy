#pragma once

// ASCII-only.
// Night sky seen from the moon: stars, a faint milky way and the Earth, drawn
// procedurally behind everything (only where nothing else was drawn). Used only
// by NativeEffects::DrawPass, which owns the render target and the viewport.

#include <d3d11.h>
#include <DirectXMath.h>

struct SkyLook {
    DirectX::XMFLOAT3 earthDir    = { 0.5f, 0.22f, 1.0f };    // direction towards the Earth (any length)
    float             earthRadius = 0.12f;    // apparent radius (radians, 0 = no Earth)
    float             time        = 0.0f;     // seconds; turns the Earth and twinkles the stars
};

namespace NativeSky {

//! Fill the background (depth tested at the far plane, never writes depth). False if the GPU objects could not be created.
bool Draw(ID3D11Device* dev, ID3D11DeviceContext* ctx, const DirectX::XMMATRIX& viewProj, const DirectX::XMFLOAT3& eye, const SkyLook& look);

//! Release GPU objects.
void Shutdown();

}    // namespace NativeSky
