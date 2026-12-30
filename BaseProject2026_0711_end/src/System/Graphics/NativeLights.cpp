//---------------------------------------------------------------------------
//! @file   NativeLights.cpp
//! @brief  Point lights cast by effects (see NativeLights.h). ASCII only.
//!         Flags: --fx-light= (strength, 0 = off), --ground-tone= (ground brightness).
//---------------------------------------------------------------------------
#include "System/Graphics/NativeLights.h"
#include "System/Graphics/PbrShading.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <wrl/client.h>

using namespace DirectX;
using Microsoft::WRL::ComPtr;

namespace {

constexpr UINT  LIGHT_SLOT  = 5;       // b4, b10 and b11 belong to the engine
constexpr float GAIN_MAX    = 3.0f;    // limit of the boost given to dark hues
constexpr float LUMA_BRIGHT = 0.45f;   // hues at least this bright get no boost
constexpr float GAMMA       = 2.2f;

const float g_power      = PbrShading::FlagFloat(L"--fx-light=", 2.0f);
const float g_groundTone = PbrShading::FlagFloat(L"--ground-tone=", 0.42f);

struct LightsCB {
    XMFLOAT4 info;    // light count, ground tone, 0, 0
    XMFLOAT4 posRange[PbrShading::kLightMax];
    XMFLOAT4 color[PbrShading::kLightMax];
};

ComPtr<ID3D11Buffer> g_cb;

float Weight(const PointLight& light) { return light.power * light.range; }

//! Purple and blue look much darker than yellow at the same power; lift them.
float HueGain(const XMFLOAT3& linear)
{
    const float luma = 0.2126f * linear.x + 0.7152f * linear.y + 0.0722f * linear.z;
    return std::clamp(LUMA_BRIGHT / (std::max)(luma, 0.001f), 1.0f, GAIN_MAX);
}

}    // namespace

namespace NativeLights {

void Add(std::vector<PointLight>& lights, const PointLight& light)
{
    if(light.power > 0.0f && light.range > 0.0f)
        lights.push_back(light);
}

void Bind(ID3D11Device* dev, ID3D11DeviceContext* ctx, std::vector<PointLight>& lights)
{
    if(g_cb == nullptr) {
        D3D11_BUFFER_DESC desc{};
        desc.ByteWidth      = sizeof(LightsCB);
        desc.Usage          = D3D11_USAGE_DYNAMIC;
        desc.BindFlags      = D3D11_BIND_CONSTANT_BUFFER;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        if(FAILED(dev->CreateBuffer(&desc, nullptr, &g_cb)))
            return;
    }

    std::sort(lights.begin(), lights.end(), [](const PointLight& a, const PointLight& b) { return Weight(a) > Weight(b); });
    const size_t count = (std::min)(lights.size(), static_cast<size_t>(PbrShading::kLightMax));

    LightsCB cb{};
    cb.info = XMFLOAT4(static_cast<float>(count), g_groundTone, 0.0f, 0.0f);
    for(size_t i = 0; i < count; ++i) {
        const PointLight& light = lights[i];
        const XMFLOAT3    linear(powf(light.color.x, GAMMA), powf(light.color.y, GAMMA), powf(light.color.z, GAMMA));
        const float       power = light.power * g_power * HueGain(linear);
        cb.posRange[i] = XMFLOAT4(light.position.x, light.position.y, light.position.z, light.range);
        cb.color[i]    = XMFLOAT4(linear.x * power, linear.y * power, linear.z * power, 0.0f);
    }

    D3D11_MAPPED_SUBRESOURCE mapped{};
    if(SUCCEEDED(ctx->Map(g_cb.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        memcpy(mapped.pData, &cb, sizeof(cb));
        ctx->Unmap(g_cb.Get(), 0);
    }
    ctx->PSSetConstantBuffers(LIGHT_SLOT, 1, g_cb.GetAddressOf());
}

void Shutdown() { g_cb.Reset(); }

}    // namespace NativeLights
