#pragma once

// ASCII-only.
// Flat glowing magic circle drawn procedurally (no texture). Used only by
// NativeEffects::DrawPass, which owns the render target, viewport and the
// DxLib state sandwich.

#include <d3d11.h>
#include <DirectXMath.h>

struct CircleLook {
    DirectX::XMFLOAT3 center  = { 0.0f, 0.0f, 0.0f };
    float             radius  = 1.0f;
    DirectX::XMFLOAT3 color   = { 1.0f, 1.0f, 1.0f };    // authored for display (decoded to linear)
    float             opacity = 1.0f;
    DirectX::XMFLOAT3 normal  = { 0.0f, 1.0f, 0.0f };    // direction the circle faces (unit)
    DirectX::XMFLOAT3 side    = { 1.0f, 0.0f, 0.0f };    // a unit direction lying in the circle
    float             angle   = 0.0f;    // radians; the inner star turns the other way
    float             light   = 1.0f;    // how much it lights up its surroundings
};

namespace NativeCircle {

//! Draw one circle (depth tested, never writes depth). False if the GPU objects could not be created.
bool Draw(ID3D11Device* dev, ID3D11DeviceContext* ctx, const DirectX::XMMATRIX& viewProj, const CircleLook& look);

//! Release GPU objects.
void Shutdown();

}    // namespace NativeCircle
