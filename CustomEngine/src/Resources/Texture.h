// Texture.h : WIC で読み込んだテクスチャ(GPU: SRV)
#pragma once

#include <wrl/client.h>
#include <d3d11.h>

#include <string>

#include "Core/Types.h"

class Texture {
public:
    Texture() = default;

    bool LoadFromFile(ID3D11Device* device, const std::string& path);
    bool CreateWhite(ID3D11Device* device);

    ID3D11ShaderResourceView* GetSRV() const { return srv_.Get(); }
    u32 Width()  const { return width_; }
    u32 Height() const { return height_; }
    bool IsValid() const { return srv_ != nullptr; }

private:
    Microsoft::WRL::ComPtr<ID3D11Texture2D>         texture_;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> srv_;

    u32 width_  = 0;
    u32 height_ = 0;
};
