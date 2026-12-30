#pragma once

// ASCII-only.
// Camera-facing ribbon through a list of points (trails, lightning, dark
// streaks), drawn procedurally (no texture). Used only by
// NativeEffects::DrawPass, which owns the render target, viewport and the
// DxLib state sandwich.

#include <d3d11.h>
#include <DirectXMath.h>

struct RibbonLook
{
    static constexpr int POINT_MAX = 64;

    int               count = 0;                         // points in use (2 or more to be drawn)
    DirectX::XMFLOAT3 points[POINT_MAX]{};               // world, from the head to the tail
    float             headWidth = 1.0f;                  // half width at the first point (world units)
    float             tailWidth = 0.0f;                  // half width at the last point
    DirectX::XMFLOAT3 color     = {1.0f, 1.0f, 1.0f};    // soft outer glow, authored for display (decoded to linear)
    DirectX::XMFLOAT3 core      = {1.0f, 1.0f, 1.0f};    // middle of the ribbon
    float             coreWidth = 0.3f;                  // share of the width filled by the core, 0..1
    float             gain      = 1.0f;                  // brightness
    float             cover     = 0.0f;                  // how much it hides what is behind (0 = pure light, 1 = solid)
    float             headAlpha = 1.0f;                  // strength at the first point
    float             tailAlpha = 0.0f;                  // strength at the last point
    float             headFade  = 0.0f;                  // share of the length over which the head fades in (0 = blunt end)
    float             light     = 0.0f;                  // how much it lights up its surroundings; keep 0 on shapes that
                                                         // change every frame (flames, bolts) or the ground flickers
};

namespace NativeRibbon {

//! Draw one ribbon (depth tested, never writes depth). False if the GPU objects could not be created.
bool Draw(ID3D11Device* dev, ID3D11DeviceContext* ctx, const DirectX::XMMATRIX& viewProj, const DirectX::XMFLOAT3& eye, const RibbonLook& look);

//! Release GPU objects.
void Shutdown();

}    // namespace NativeRibbon
