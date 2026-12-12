// ResourceManager.h : モデル/テクスチャのキャッシュ管理 (二重読み込み防止)
#pragma once

#include <map>
#include <memory>
#include <string>

#include <d3d11.h>

#include "Resources/TextureManager.h"

class Model;

class ResourceManager {
public:
    bool Initialize(ID3D11Device* device);

    TextureManager* Textures() { return &textures_; }
    Texture* DefaultTexture() { return textures_.Default(); }

    // 成功時は Model* (キャッシュ済み, 2度目以降は同じポインタ), 失敗時は nullptr
    Model* LoadModel(const std::string& path);

    void Shutdown();

private:
    static std::string NormalizeKey(const std::string& path);

    ID3D11Device* device_ = nullptr;
    TextureManager textures_;
    std::map<std::string, std::unique_ptr<Model>> models_;
};