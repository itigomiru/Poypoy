// Texture.cpp : WIC デコード -> D3D11 SRV 変換
#include "Resources/Texture.h"

#include <vector>
#include <wincodec.h>

#include "Core/Log.h"
#include "Core/String.h"

using Microsoft::WRL::ComPtr;

bool Texture::CreateWhite(ID3D11Device* device) {
    if (!device) return false;

    const u8 white[4] = { 255, 255, 255, 255 };  // B,G,R,A

    D3D11_TEXTURE2D_DESC td{};
    td.Width = 1;
    td.Height = 1;
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.SampleDesc.Quality = 0;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;

    D3D11_SUBRESOURCE_DATA sd{};
    sd.pSysMem = white;
    sd.SysMemPitch = 4;

    if (FAILED(device->CreateTexture2D(&td, &sd, texture_.ReleaseAndGetAddressOf()))) {
        Log::Error("Texture::CreateWhite : CreateTexture2D failed.");
        return false;
    }
    if (FAILED(device->CreateShaderResourceView(texture_.Get(), nullptr, srv_.ReleaseAndGetAddressOf()))) {
        Log::Error("Texture::CreateWhite : CreateSRV failed.");
        return false;
    }
    width_ = 1;
    height_ = 1;
    return true;
}

bool Texture::LoadFromFile(ID3D11Device* device, const std::string& path) {
    if (!device) {
        Log::Error("Texture::LoadFromFile : device is null.");
        return false;
    }

    const std::wstring widePath = Str::Utf8ToWide(path);

    ComPtr<IWICImagingFactory> factory;
    HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
        IID_PPV_ARGS(&factory));
    if (FAILED(hr)) {
        Log::Error("WIC factory create failed (hr=0x%08X).", static_cast<u32>(hr));
        return false;
    }

    ComPtr<IWICBitmapDecoder> decoder;
    hr = factory->CreateDecoderFromFilename(widePath.c_str(), nullptr, GENERIC_READ,
        WICDecodeMetadataCacheOnDemand, &decoder);
    if (FAILED(hr)) {
        Log::Error("WIC cannot decode '%s' (hr=0x%08X).", path.c_str(), static_cast<u32>(hr));
        return false;
    }

    ComPtr<IWICBitmapFrameDecode> frame;
    if (FAILED(decoder->GetFrame(0, &frame))) {
        Log::Error("WIC GetFrame failed for '%s'.", path.c_str());
        return false;
    }

    ComPtr<IWICFormatConverter> converter;
    if (FAILED(factory->CreateFormatConverter(&converter))) return false;
    hr = converter->Initialize(frame.Get(), GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone,
        nullptr, 0.0f, WICBitmapPaletteTypeCustom);
    if (FAILED(hr)) {
        Log::Error("WIC format convert failed for '%s'.", path.c_str());
        return false;
    }

    UINT w = 0, h = 0;
    converter->GetSize(&w, &h);
    if (w == 0 || h == 0) return false;

    // IWICBitmapSource::CopyPixels で BGRA へ変換して CPU に取得
    const UINT stride = w * 4;
    const UINT bufSize = stride * h;
    std::vector<u8> buffer(bufSize);
    WICRect rect{};
    rect.X = 0; rect.Y = 0; rect.Width = static_cast<INT>(w); rect.Height = static_cast<INT>(h);

    hr = converter->CopyPixels(&rect, stride, bufSize, reinterpret_cast<BYTE*>(buffer.data()));
    if (FAILED(hr)) {
        Log::Error("WIC CopyPixels failed for '%s' (hr=0x%08X).", path.c_str(), static_cast<u32>(hr));
        return false;
    }

    D3D11_TEXTURE2D_DESC td{};
    td.Width = w;
    td.Height = h;
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.SampleDesc.Quality = 0;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;

    D3D11_SUBRESOURCE_DATA sd{};
    sd.pSysMem = buffer.data();
    sd.SysMemPitch = stride;

    hr = device->CreateTexture2D(&td, &sd, texture_.ReleaseAndGetAddressOf());

    if (FAILED(hr)) {
        Log::Error("CreateTexture2D(tex) failed for '%s' (hr=0x%08X).", path.c_str(), static_cast<u32>(hr));
        return false;
    }
    if (FAILED(device->CreateShaderResourceView(texture_.Get(), nullptr, srv_.ReleaseAndGetAddressOf()))) {
        Log::Error("CreateSRV(tex) failed for '%s'.", path.c_str());
        return false;
    }

    width_  = w;
    height_ = h;
    Log::Info("Texture loaded: '%s' (%ux%u).", path.c_str(), w, h);
    return true;
}
