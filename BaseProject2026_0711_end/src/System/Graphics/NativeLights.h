#pragma once

// ASCII-only.
// Point lights cast by effects (magic circles, bolts, blasts) onto the ground,
// characters and props. NativeEffects collects them from what it is about to
// draw; NativeModelRegistry uploads them before the model pass. The HLSL side
// lives in PbrShading::FragLib().

#include <DirectXMath.h>
#include <d3d11.h>
#include <vector>

struct PointLight {
    DirectX::XMFLOAT3 position = { 0.0f, 0.0f, 0.0f };
    float             range    = 1.0f;                     // no light beyond this distance (world units)
    DirectX::XMFLOAT3 color    = { 1.0f, 1.0f, 1.0f };    // authored for display (decoded to linear)
    float             power    = 1.0f;
};

namespace NativeLights {

//! Add a light (skips dead ones).
void Add(std::vector<PointLight>& lights, const PointLight& light);

//! Upload the strongest lights and bind them to the pixel shader (slot b5).
void Bind(ID3D11Device* dev, ID3D11DeviceContext* ctx, std::vector<PointLight>& lights);

//! Release GPU objects.
void Shutdown();

}    // namespace NativeLights
