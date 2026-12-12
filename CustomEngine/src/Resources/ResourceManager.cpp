// ResourceManager.cpp : モデル/テクスチャキャッシュ実装
#include "Resources/ResourceManager.h"

#include <cctype>
#include <algorithm>

#include "Core/Log.h"
#include "Graphics/Model.h"
#include "Resources/AssimpModelLoader.h"

std::string ResourceManager::NormalizeKey(const std::string& path) {
    std::string key = path;
    std::transform(key.begin(), key.end(), key.begin(),
        [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    std::replace(key.begin(), key.end(), '\\', '/');
    return key;
}

bool ResourceManager::Initialize(ID3D11Device* device) {
    if (!device) {
        Log::Error("ResourceManager::Initialize : device is null.");
        return false;
    }
    device_ = device;
    if (!textures_.Initialize(device)) return false;
    Log::Info("ResourceManager initialized.");
    return true;
}

Model* ResourceManager::LoadModel(const std::string& path) {
    const std::string key = NormalizeKey(path);
    auto it = models_.find(key);
    if (it != models_.end()) return it->second.get();

    auto model = std::make_unique<Model>();
    AssimpModelLoader loader;
    if (!loader.Load(device_, &textures_, path, *model)) {
        Log::Warn("ResourceManager::LoadModel : '%s' load failed.", path.c_str());
        return nullptr;
    }
    models_[key] = std::move(model);
    return models_[key].get();
}

void ResourceManager::Shutdown() {
    models_.clear();
    device_ = nullptr;
}