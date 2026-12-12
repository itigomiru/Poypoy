#pragma once

// ASCII-only.
// Reusable DX11 device/swapchain/present core the game's render path can drive
// once DxLib is replaced. Self-contained (no DxLib). Wraps device creation,
// a windowed swapchain, render-target/depth/viewport, and clear/present so the
// particle system, ImGui and model renderer can share one device + backbuffer.

#include <d3d11.h>
#include <dxgi1_2.h>
#include <wrl/client.h>

class RendererDX11 {
public:
    static RendererDX11& Get();

    // Create device + windowed swapchain on the given HWND (client w x h).
    bool Init(HWND hwnd, unsigned width, unsigned height);
    void Shutdown();

    bool Ready() const { return m_swap != nullptr; }

    ID3D11Device*         Device() const { return m_device.Get(); }
    ID3D11DeviceContext*  Ctx()    const { return m_context.Get(); }
    IDXGISwapChain*       Swap()   const { return m_swap.Get(); }
    ID3D11RenderTargetView* Rtv()  const { return m_rtv.Get(); }
    ID3D11DepthStencilView* Dsv()  const { return m_dsv.Get(); }

    // Bind backbuffer + depth and clear color+depth.
    void Begin(const float rgba[4]);

    // Present a rendered frame (vsync). Returns the Present HRESULT.
    HRESULT End();

    unsigned Width()  const { return m_width; }
    unsigned Height() const { return m_height; }

private:
    RendererDX11() = default;
    ~RendererDX11();
    RendererDX11(const RendererDX11&) = delete;
    RendererDX11& operator=(const RendererDX11&) = delete;

    Microsoft::WRL::ComPtr<ID3D11Device>          m_device;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext>   m_context;
    Microsoft::WRL::ComPtr<IDXGIFactory1>         m_factory;
    Microsoft::WRL::ComPtr<IDXGISwapChain>        m_swap;
    Microsoft::WRL::ComPtr<ID3D11Texture2D>       m_back;
    Microsoft::WRL::ComPtr<ID3D11RenderTargetView> m_rtv;
    Microsoft::WRL::ComPtr<ID3D11Texture2D>       m_depth;
    Microsoft::WRL::ComPtr<ID3D11DepthStencilView> m_dsv;
    D3D11_VIEWPORT m_vp{};
    unsigned m_width  = 0;
    unsigned m_height = 0;
};
