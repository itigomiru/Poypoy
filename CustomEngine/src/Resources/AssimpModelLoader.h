// AssimpModelLoader.h : Assimp を使ったモデル読み込み (Assimp 依存をこの内部に閉じ込める)
#pragma once

#include "Resources/IModelLoader.h"

class AssimpModelLoader : public IModelLoader {
public:
    bool Load(ID3D11Device* device, TextureManager* textures,
              const std::string& path, Model& out) override;
};
