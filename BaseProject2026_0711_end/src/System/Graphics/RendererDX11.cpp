//---------------------------------------------------------------------------
//! Reusable DX11 render core implementation (ASCII-only).
//---------------------------------------------------------------------------
#include "RendererDX11.h"

RendererDX11& RendererDX11::Get()
{
    static RendererDX11 instance;
    return instance;
}

RendererDX11::~RendererDX11()
{
    Shutdown();
}

bool RendererDX11::Init(HWND hwnd, unsigned width, unsigned height)
{
    if(hwnd == nullptr || width == 0 || height == 0)
        return false;

    Shutdown();
    m_width  = width;
    m_height = height;

    UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
    D3D_FEATURE_LEVEL levels[] = { D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1 };
    D3D_FEATURE_LEVEL fl = D3D_FEATURE_LEVEL_11_0;
    HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags, levels, 3,
                                   D3D11_SDK_VERSION, &m_device, &fl, &m_context);
    if(FAILED(hr))
        return false;

    Microsoft::WRL::ComPtr<IDXGIDevice>  dxgiDev;
    Microsoft::WRL::ComPtr<IDXGIAdapter> adapter;
    if(FAILED(m_device.As(&dxgiDev)) || FAILED(dxgiDev->GetAdapter(&adapter)) ||
       FAILED(adapter->GetParent(IID_PPV_ARGS(&m_factory))))
        return false;

    DXGI_SWAP_CHAIN_DESC scd{};
    scd.BufferCount = 2;
    scd.BufferDesc.Width  = width;
    scd.BufferDesc.Height = height;
    scd.BufferDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    scd.BufferDesc.RefreshRate.Numerator = 0;
    scd.BufferDesc.RefreshRate.Denominator = 0;
    scd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    scd.OutputWindow = hwnd;
    scd.SampleDesc.Count = 1;
    scd.Windowed = TRUE;
    scd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
    if(FAILED(m_factory->CreateSwapChain(m_device.Get(), &scd, &m_swap)))
        return false;

    if(FAILED(m_swap->GetBuffer(0, IID_PPV_ARGS(&m_back))))
        return false;
    if(FAILED(m_device->CreateRenderTargetView(m_back.Get(), nullptr, &m_rtv)))
        return false;

    D3D11_TEXTURE2D_DESC dd{};
    dd.Width = width; dd.Height = height; dd.MipLevels = 1; dd.ArraySize = 1;
    dd.Format = DXGI_FORMAT_D32_FLOAT; dd.SampleDesc.Count = 1;
    dd.Usage = D3D11_USAGE_DEFAULT; dd.BindFlags = D3D11_BIND_DEPTH_STENCIL;
    if(FAILED(m_device->CreateTexture2D(&dd, nullptr, &m_depth)))
        return false;
    if(FAILED(m_device->CreateDepthStencilView(m_depth.Get(), nullptr, &m_dsv)))
        return false;

    m_vp.TopLeftX = 0; m_vp.TopLeftY = 0;
    m_vp.Width = (float)width; m_vp.Height = (float)height;
    m_vp.MinDepth = 0.0f; m_vp.MaxDepth = 1.0f;

    return true;
}

void RendererDX11::Shutdown()
{
    m_dsv.Reset();
    m_depth.Reset();
    m_rtv.Reset();
    m_back.Reset();
    m_swap.Reset();
    m_factory.Reset();
    m_context.Reset();
    m_device.Reset();
}

void RendererDX11::Begin(const float rgba[4])
{
    if(!Ready()) return;
    m_context->OMSetRenderTargets(1, m_rtv.GetAddressOf(), m_dsv.Get());
    m_context->ClearRenderTargetView(m_rtv.Get(), rgba);
    m_context->ClearDepthStencilView(m_dsv.Get(), D3D11_CLEAR_DEPTH, 1.0f, 0);
    m_context->RSSetViewports(1, &m_vp);
}

HRESULT RendererDX11::End()
{
    if(!Ready()) return E_FAIL;
    return m_swap->Present(1, 0);
}
