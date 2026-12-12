// IModelLoader.h : モデル読み込みインタフェース (実装の差し替え可能化)
#pragma once

#include <string>

#include <d3d11.h>

class Model;
class TextureManager;

class IModelLoader {
public:
    virtual ~IModelLoader() = default;
    virtual bool Load(ID3D11Device* device, TextureManager* textures,
                      const std::string& path, Model& out) = 0;
};
