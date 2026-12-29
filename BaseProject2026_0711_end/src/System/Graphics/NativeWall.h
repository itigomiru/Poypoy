#pragma once

// ASCII-only.
// Round translucent energy wall with sparks rising along it, drawn procedurally
// (no texture). Used only by NativeEffects::DrawPass, which owns the render
// target, viewport and the DxLib state sandwich.

#include <d3d11.h>
#include <DirectXMath.h>

struct WallLook {
    static constexpr int SPOT_MAX = 8;

    DirectX::XMFLOAT3 center     = { 0.0f, 0.0f, 0.0f };    // y = ground height
    float             radius     = 1.0f;
    float             height     = 1.0f;    // above the ground
    float             time       = 0.0f;    // seconds, drives the flow
    float             opacity    = 1.0f;    // strength of the wall
    int               sparks     = 0;       // number of rising sparks
    float             sparkSize  = 1.0f;    // world units
    float             sparkSpeed = 1.0f;    // world units per second
    DirectX::XMFLOAT3 color      = { 1.0f, 1.0f, 1.0f };    // authored for display (decoded to linear)
    DirectX::XMFLOAT3 spotColor  = { 1.0f, 1.0f, 1.0f };    // color of the parts inside a spot
    float             spotBoost  = 1.0f;    // brightness of those parts, 1 = unchanged
    float             spotRadius = 1.0f;    // a spot is a ball; the wall changes where the ball cuts it
    int               spotCount  = 0;
    DirectX::XMFLOAT3 spots[SPOT_MAX]{};    // ball centers (world)
};

namespace NativeWall {

//! Draw the wall (depth tested, never writes depth). False if the GPU objects could not be created.
bool Draw(ID3D11Device* dev, ID3D11DeviceContext* ctx, const DirectX::XMMATRIX& viewProj, const DirectX::XMFLOAT3& camRight,
          const DirectX::XMFLOAT3& camUp, const WallLook& look);

//! Release GPU objects.
void Shutdown();

}    // namespace NativeWall
