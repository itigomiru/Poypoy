// TextureManager.h : テクスチャのキャッシュ(二重読み込み防止)と既定(白)テクスチャ
#pragma once

#include <map>
#include <memory>
#include <string>

#include <d3d11.h>

#include "Resources/Texture.h"

class TextureManager {
public:
    bool Initialize(ID3D11Device* device);

    // 成功時は Texture*, 失敗時は既定の白テクスチャを返す(常に非 nullptr 保証)
    Texture* GetOrCreate(ID3D11Device* device, const std::string& path);

    Texture* Default() { return &defaultTexture_; }

private:
    static std::string NormalizeKey(const std::string& path);

    std::map<std::string, std::unique_ptr<Texture>> cache_;
    Texture defaultTexture_;
};
