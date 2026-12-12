// GraphicsDevice.h : Direct3D11 デバイス・スワップチェーン・深度バッファの管理
#pragma once

#include <windows.h>
#include <d3d11.h>
#include <dxgi.h>
#include <wrl/client.h>

#include "Core/Types.h"

class GraphicsDevice {
public:
    GraphicsDevice() = default;
    ~GraphicsDevice();

    GraphicsDevice(const GraphicsDevice&) = delete;
    GraphicsDevice& operator=(const GraphicsDevice&) = delete;

    bool Initialize(HWND hwnd, u32 width, u32 height);
    void Shutdown();
    void Resize(u32 width, u32 height);

    void Clear(f32 r, f32 g, f32 b, f32 a, f32 depth);
    void Present(bool vsync);

    ID3D11Device*        GetDevice() const { return device_.Get(); }
    ID3D11DeviceContext* GetContext() const { return context_.Get(); }
    u32 Width() const { return width_; }
    u32 Height() const { return height_; }

private:
    bool CreateDeviceAndSwapChain(HWND hwnd, u32 width, u32 height);
    bool CreateRenderTargetViews();
    void ApplyViewport();

    Microsoft::WRL::ComPtr<ID3D11Device>            device_;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext>     context_;
    Microsoft::WRL::ComPtr<IDXGISwapChain>          swapChain_;
    Microsoft::WRL::ComPtr<ID3D11RenderTargetView>  renderTargetView_;
    Microsoft::WRL::ComPtr<ID3D11Texture2D>         depthStencilBuffer_;
    Microsoft::WRL::ComPtr<ID3D11DepthStencilView>  depthStencilView_;

    u32 width_  = 0;
    u32 height_ = 0;
};
