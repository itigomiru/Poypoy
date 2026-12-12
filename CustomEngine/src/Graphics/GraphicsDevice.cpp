// GraphicsDevice.cpp : Direct3D11 デバイス管理の実装
#include "Graphics/GraphicsDevice.h"

#include "Core/Config.h"
#include "Core/Log.h"

using Microsoft::WRL::ComPtr;

GraphicsDevice::~GraphicsDevice() {
    Shutdown();
}

bool GraphicsDevice::Initialize(HWND hwnd, u32 width, u32 height) {
    if (width == 0 || height == 0) {
        Log::Error("GraphicsDevice::Initialize : invalid size (%ux%u).", width, height);
        return false;
    }
    if (!CreateDeviceAndSwapChain(hwnd, width, height)) return false;

    width_  = width;
    height_ = height;

    if (!CreateRenderTargetViews()) return false;

    Log::Info("GraphicsDevice initialized (%ux%u).", width, height);
    return true;
}

bool GraphicsDevice::CreateDeviceAndSwapChain(HWND hwnd, u32 width, u32 height) {
    DXGI_SWAP_CHAIN_DESC sc{};
    sc.BufferCount = 2;
    sc.BufferDesc.Width = width;
    sc.BufferDesc.Height = height;
    sc.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sc.BufferDesc.RefreshRate.Numerator = 0;
    sc.BufferDesc.RefreshRate.Denominator = 0;
    sc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sc.OutputWindow = hwnd;
    sc.SampleDesc.Count = Config::kMSAASampleCount;
    sc.SampleDesc.Quality = 0;
    sc.Windowed = TRUE;
    sc.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
    sc.Flags = 0;

    D3D_FEATURE_LEVEL featureLevel = D3D_FEATURE_LEVEL_11_0;

    struct Attempt { D3D_DRIVER_TYPE type; UINT flags; };
    const Attempt attempts[] = {
        { D3D_DRIVER_TYPE_HARDWARE, D3D11_CREATE_DEVICE_DEBUG },
        { D3D_DRIVER_TYPE_HARDWARE, 0 },
        { D3D_DRIVER_TYPE_WARP,     D3D11_CREATE_DEVICE_DEBUG },
        { D3D_DRIVER_TYPE_WARP,     0 },
    };

    HRESULT hr = S_OK;
    for (const Attempt& a : attempts) {
        hr = D3D11CreateDeviceAndSwapChain(
            nullptr, a.type, nullptr, a.flags, nullptr, 0, D3D11_SDK_VERSION,
            &sc,
            swapChain_.ReleaseAndGetAddressOf(),
            device_.ReleaseAndGetAddressOf(),
            &featureLevel,
            context_.ReleaseAndGetAddressOf());
        if (SUCCEEDED(hr)) {
            Log::Info("D3D11 device created (driver=%d, debug=%d).",
                static_cast<s32>(a.type),
                (a.flags & D3D11_CREATE_DEVICE_DEBUG) ? 1 : 0);
            return true;
        }
    }

    Log::Error("D3D11CreateDeviceAndSwapChain failed (hr=0x%08X).", static_cast<u32>(hr));
    return false;
}

bool GraphicsDevice::CreateRenderTargetViews() {
    ComPtr<ID3D11Texture2D> backBuffer;
    HRESULT hr = swapChain_->GetBuffer(0, IID_PPV_ARGS(&backBuffer));
    if (FAILED(hr)) {
        Log::Error("swapChain_->GetBuffer failed (hr=0x%08X).", static_cast<u32>(hr));
        return false;
    }

    hr = device_->CreateRenderTargetView(backBuffer.Get(), nullptr, renderTargetView_.ReleaseAndGetAddressOf());
    if (FAILED(hr)) {
        Log::Error("CreateRenderTargetView failed (hr=0x%08X).", static_cast<u32>(hr));
        return false;
    }

    D3D11_TEXTURE2D_DESC ds{};
    ds.Width = width_;
    ds.Height = height_;
    ds.MipLevels = 1;
    ds.ArraySize = 1;
    ds.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
    ds.SampleDesc.Count = Config::kMSAASampleCount;
    ds.SampleDesc.Quality = 0;
    ds.Usage = D3D11_USAGE_DEFAULT;
    ds.BindFlags = D3D11_BIND_DEPTH_STENCIL;
    ds.CPUAccessFlags = 0;
    ds.MiscFlags = 0;

    hr = device_->CreateTexture2D(&ds, nullptr, depthStencilBuffer_.ReleaseAndGetAddressOf());
    if (FAILED(hr)) {
        Log::Error("CreateTexture2D(depth) failed (hr=0x%08X).", static_cast<u32>(hr));
        return false;
    }

    hr = device_->CreateDepthStencilView(depthStencilBuffer_.Get(), nullptr, depthStencilView_.ReleaseAndGetAddressOf());
    if (FAILED(hr)) {
        Log::Error("CreateDepthStencilView failed (hr=0x%08X).", static_cast<u32>(hr));
        return false;
    }

    ApplyViewport();
    return true;
}

void GraphicsDevice::ApplyViewport() {
    D3D11_VIEWPORT vp{};
    vp.TopLeftX = 0.0f;
    vp.TopLeftY = 0.0f;
    vp.Width = static_cast<f32>(width_);
    vp.Height = static_cast<f32>(height_);
    vp.MinDepth = 0.0f;
    vp.MaxDepth = 1.0f;
    context_->RSSetViewports(1, &vp);
}

void GraphicsDevice::Resize(u32 width, u32 height) {
    if (width == 0 || height == 0) return;
    if (!swapChain_) return;

    renderTargetView_.Reset();
    depthStencilView_.Reset();
    depthStencilBuffer_.Reset();

    const HRESULT hr = swapChain_->ResizeBuffers(0, width, height, DXGI_FORMAT_UNKNOWN, 0);
    if (FAILED(hr)) {
        Log::Error("swapChain_->ResizeBuffers failed (hr=0x%08X).", static_cast<u32>(hr));
        return;
    }

    width_  = width;
    height_ = height;
    CreateRenderTargetViews();
}

void GraphicsDevice::Clear(f32 r, f32 g, f32 b, f32 a, f32 depth) {
    if (!renderTargetView_) return;
    const f32 color[4] = { r, g, b, a };
    context_->OMSetRenderTargets(1, renderTargetView_.GetAddressOf(), depthStencilView_.Get());
    context_->ClearRenderTargetView(renderTargetView_.Get(), color);
    context_->ClearDepthStencilView(depthStencilView_.Get(),
        D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, depth, 0);
}

void GraphicsDevice::Present(bool vsync) {
    if (swapChain_) {
        swapChain_->Present(vsync ? 1 : 0, 0);
    }
}

void GraphicsDevice::Shutdown() {
    if (context_) context_->Flush();
    renderTargetView_.Reset();
    depthStencilView_.Reset();
    depthStencilBuffer_.Reset();
    context_.Reset();
    swapChain_.Reset();
    device_.Reset();
    width_ = 0;
    height_ = 0;
}
