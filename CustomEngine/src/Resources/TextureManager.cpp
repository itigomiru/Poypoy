// TextureManager.cpp : テクスチャキャッシュの実装
#include "Resources/TextureManager.h"

#include <algorithm>
#include <cctype>

#include "Core/Log.h"

std::string TextureManager::NormalizeKey(const std::string& path) {
    std::string key = path;
    std::transform(key.begin(), key.end(), key.begin(),
        [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    for (char& c : key) {
        if (c == '\\') c = '/';
    }
    return key;
}

bool TextureManager::Initialize(ID3D11Device* device) {
    if (!defaultTexture_.CreateWhite(device)) {
        Log::Error("TextureManager::Initialize : default white texture failed.");
        return false;
    }
    return true;
}

Texture* TextureManager::GetOrCreate(ID3D11Device* device, const std::string& path) {
    if (path.empty()) return &defaultTexture_;

    const std::string key = NormalizeKey(path);
    auto it = cache_.find(key);
    if (it != cache_.end()) return it->second.get();

    auto tex = std::make_unique<Texture>();
    if (!tex->LoadFromFile(device, path)) {
        Log::Warn("Texture load failed, using default: '%s'.", path.c_str());
        return &defaultTexture_;
    }

    Texture* raw = tex.get();
    cache_.emplace(key, std::move(tex));
    return raw;
}
