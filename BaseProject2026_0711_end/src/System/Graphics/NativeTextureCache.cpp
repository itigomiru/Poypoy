//---------------------------------------------------------------------------
//! @file   NativeTextureCache.cpp
//! @brief  Stage4 E4-C implementation. See NativeTextureCache.h. ASCII only.
//!         Decode via TextureLoader (GDI+), upload to the SHARED DxLib device.
//!         One device, one image per path, process-lifetime SRVs.
//---------------------------------------------------------------------------
#include "System/Graphics/NativeTextureCache.h"

#include "System/Graphics/TextureLoader.h"
#include "System/Graphics/Render.h"

#include "System/Graphics/FbxSceneFile.h"
#include <assimp/Importer.hpp>
#include <assimp/scene.h>
#include <assimp/postprocess.h>

#include <unordered_map>
#include <vector>
#include <string>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <algorithm>
#include <chrono>
#include <future>

using Microsoft::WRL::ComPtr;

namespace NativeTextureCache {

namespace {

//! @brief Log-gated verification/diagnostics log (append, ASCII). Enable with
//!        --dx11-logs so normal game runs create no files in the project root.
void texLog(const char* fmt, ...)
{
    static FILE* f = nullptr;
    static const bool g_log = [] {
        const wchar_t* cl = GetCommandLineW();
        return cl != nullptr && wcsstr(cl, L"--dx11-logs") != nullptr;
    }();
    if(!g_log)
        return;
    if(f == nullptr) {
        if(fopen_s(&f, "e4_textures.log", "at") != 0)
            return;
    }
    va_list ap;
    va_start(ap, fmt);
    vfprintf(f, fmt, ap);
    va_end(ap);
    fflush(f);
}

std::string g_lastError;

ID3D11Device*          g_dev = nullptr;
ID3D11DeviceContext*   g_ctx = nullptr;
ComPtr<ID3D11SamplerState> g_sampler;
bool                   g_dev_tried = false;

bool ensureDevice()
{
    if(g_dev_tried)
        return g_dev != nullptr;
    g_dev_tried = true;
    g_dev = GetD3DDevice();
    g_ctx = GetD3DDeviceContext();
    if(g_dev != nullptr)
        texLog("texture cache bound to shared DxLib device=%p\n", (void*)g_dev);
    return g_dev != nullptr;
}

//! @brief Normalize a path into a case-insensitive cache key.
std::string cacheKey(const std::string& path)
{
    std::string k = path;
    for(char& c : k) {
        if(c == '\\')
            c = '/';
        else if(c >= 'A' && c <= 'Z')
            c = (char)(c - 'A' + 'a');
    }
    return k;
}

std::unordered_map<std::string, ComPtr<ID3D11ShaderResourceView>> g_cache;
std::unordered_map<std::string, ComPtr<ID3D11ShaderResourceView>> g_byContent;

//! @brief ASCII/ACP path -> wide for GDI+.
std::wstring toWide(const std::string& s)
{
    if(s.empty())
        return std::wstring();
    int n = MultiByteToWideChar(CP_ACP, 0, s.c_str(), (int)s.size(), nullptr, 0);
    std::wstring w((size_t)n, L'\0');
    if(n > 0)
        MultiByteToWideChar(CP_ACP, 0, s.c_str(), (int)s.size(), w.data(), n);
    return w;
}

std::string fileBase(const std::string& path)
{
    size_t slash = path.find_last_of("/\\");
    std::string base = (slash == std::string::npos) ? path : path.substr(slash + 1);
    size_t dot = base.find_last_of('.');
    if(dot != std::string::npos)
        base = base.substr(0, dot);
    return base;
}

std::string fileDir(const std::string& path)
{
    size_t slash = path.find_last_of("/\\");
    return (slash == std::string::npos) ? std::string() : path.substr(0, slash + 1);
}

bool fileExists(const std::string& path)
{
    DWORD a = GetFileAttributesA(path.c_str());
    return (a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY));
}

struct DecodedImage {
    std::vector<unsigned char> rgba;
    unsigned           width  = 0;
    unsigned           height = 0;
    unsigned long long hash   = 0;    // identical images share one GPU texture
    bool               ok     = false;
};

//! @brief Decode an image file. Touches no shared state: safe on worker threads.
DecodedImage decode(const std::string& path)
{
    DecodedImage image;
    image.ok = LoadTextureRGBA(toWide(path).c_str(), image.rgba, image.width, image.height);

    // Identical images are shipped next to several models (.fbm folders): share
    // one GPU texture per distinct content.
    image.hash = 1469598103934665603ull;
    for(size_t i = 0; i + 8 <= image.rgba.size(); i += 8) {
        unsigned long long q;
        memcpy(&q, image.rgba.data() + i, 8);
        image.hash = (image.hash ^ q) * 1099511628211ull;
        image.hash ^= image.hash >> 32;
    }
    return image;
}

std::unordered_map<std::string, std::future<DecodedImage>> g_prefetch;    // by cacheKey(path)

}    // namespace

void Prefetch(const std::string& pathUtf8)
{
    const std::string key = cacheKey(pathUtf8);
    if(g_prefetch.count(key) != 0 || g_cache.count(key + "|srgb") != 0 || g_cache.count(key + "|lin") != 0)
        return;
    g_prefetch[key] = std::async(std::launch::async, decode, pathUtf8);
}

unsigned PendingPrefetches()
{
    unsigned count = 0;
    for(const auto& image : g_prefetch) {
        if(image.second.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
            ++count;
    }
    return count;
}

void DiscardPrefetches()
{
    g_prefetch.clear();    // a std::async future waits for its thread here
}

ID3D11ShaderResourceView* Load(const std::string& pathUtf8, bool srgb)
{
    // The old blit neither tonemaps nor gamma-encodes: keep raw values for it.
    static const bool s_raw = wcsstr(GetCommandLineW(), L"--no-native-tonemap") != nullptr;
    srgb = srgb && !s_raw;
    g_lastError.clear();
    if(pathUtf8.empty()) {
        g_lastError = "empty path";
        return nullptr;
    }
    if(!ensureDevice()) {
        g_lastError = "no shared D3D device";
        return nullptr;
    }

    std::string key = cacheKey(pathUtf8) + (srgb ? "|srgb" : "|lin");
    auto it = g_cache.find(key);
    if(it != g_cache.end())
        return it->second.Get();

    // Use the worker's result when the image was prefetched.
    DecodedImage image;
    auto ahead = g_prefetch.find(cacheKey(pathUtf8));
    if(ahead != g_prefetch.end()) {
        image = ahead->second.get();
        g_prefetch.erase(ahead);
    }
    else {
        image = decode(pathUtf8);
    }
    const std::vector<unsigned char>& rgba = image.rgba;
    const unsigned w = image.width, h = image.height;
    if(!image.ok) {
        g_lastError = "decode failed (missing file or unsupported format): " + pathUtf8;
        texLog("load FAIL %s err=%s\n", pathUtf8.c_str(), g_lastError.c_str());
        g_cache[key] = nullptr;    // negative cache: do not retry every frame
        return nullptr;
    }

    const std::string content = std::to_string(image.hash) + "_" + std::to_string(w) + "x" + std::to_string(h) + (srgb ? "s" : "l");
    auto same = g_byContent.find(content);
    if(same != g_byContent.end()) {
        texLog("load SHARED %s\n", pathUtf8.c_str());
        g_cache[key] = same->second;
        return same->second.Get();
    }

    // Color maps are sRGB (the sampler returns linear), data maps are linear.
    // Full mip chain, generated on the GPU.
    D3D11_TEXTURE2D_DESC td{};
    td.Width          = w;
    td.Height         = h;
    td.MipLevels      = 0;
    td.ArraySize      = 1;
    td.Format         = srgb ? DXGI_FORMAT_R8G8B8A8_UNORM_SRGB : DXGI_FORMAT_R8G8B8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage          = D3D11_USAGE_DEFAULT;
    td.BindFlags      = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
    td.MiscFlags      = D3D11_RESOURCE_MISC_GENERATE_MIPS;
    ComPtr<ID3D11Texture2D> tex;
    if(g_ctx == nullptr || FAILED(g_dev->CreateTexture2D(&td, nullptr, &tex))) {
        g_lastError = "CreateTexture2D failed: " + pathUtf8;
        texLog("load FAIL %s err=%s\n", pathUtf8.c_str(), g_lastError.c_str());
        g_cache[key] = nullptr;
        return nullptr;
    }
    ComPtr<ID3D11ShaderResourceView> srv;
    if(FAILED(g_dev->CreateShaderResourceView(tex.Get(), nullptr, &srv))) {
        g_lastError = "CreateShaderResourceView failed: " + pathUtf8;
        texLog("load FAIL %s err=%s\n", pathUtf8.c_str(), g_lastError.c_str());
        g_cache[key] = nullptr;
        return nullptr;
    }
    g_ctx->UpdateSubresource(tex.Get(), 0, nullptr, rgba.data(), w * 4, 0);
    g_ctx->GenerateMips(srv.Get());
    g_byContent[content] = srv;

    texLog("load OK %s (%ux%u RGBA8 straight-alpha)\n", pathUtf8.c_str(), w, h);
    g_cache[key] = srv;
    return srv.Get();
}

ID3D11SamplerState* LinearWrap()
{
    if(g_sampler != nullptr)
        return g_sampler.Get();
    if(!ensureDevice())
        return nullptr;
    D3D11_SAMPLER_DESC sd{};
    sd.Filter         = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sd.AddressU       = D3D11_TEXTURE_ADDRESS_WRAP;
    sd.AddressV       = D3D11_TEXTURE_ADDRESS_WRAP;
    sd.AddressW       = D3D11_TEXTURE_ADDRESS_WRAP;
    sd.MaxLOD         = D3D11_FLOAT32_MAX;
    if(FAILED(g_dev->CreateSamplerState(&sd, &g_sampler))) {
        g_lastError = "CreateSamplerState failed";
        texLog("sampler FAIL %s\n", g_lastError.c_str());
        return nullptr;
    }
    return g_sampler.Get();
}

MaterialTextures LoadFromMaterial(const std::string& fbxPath, unsigned materialIndex)
{
    MaterialTextures mt;
    const auto     im = FbxSceneFile::Read(fbxPath, FbxSceneFile::Purpose::Material);
    const aiScene* s  = im->GetScene();
    if(s == nullptr || materialIndex >= s->mNumMaterials) {
        texLog("material textures %s: no material (err=%s)\n",
               fbxPath.c_str(), s ? "no mats" : im->GetErrorString());
        return mt;
    }

    aiString p;
    if(s->mMaterials[materialIndex]->Get(AI_MATKEY_TEXTURE(aiTextureType_DIFFUSE, 0), p) == AI_SUCCESS)
        mt.diffuseKey = std::string(p.C_Str());
    if(s->mMaterials[materialIndex]->Get(AI_MATKEY_TEXTURE(aiTextureType_EMISSIVE, 0), p) == AI_SUCCESS)
        mt.emissiveKey = std::string(p.C_Str());
    // E4 Phase2 (PBR): roughness/metalness maps + scalar factors. This assimp
    // exposes roughness as aiTextureType_DIFFUSE_ROUGHNESS and metalness as
    // aiTextureType_METALNESS (PBR-standard slots). Absent keys/factors are left
    // unset so callers apply their own defaults (never assimp's implicit values).
    if(s->mMaterials[materialIndex]->Get(AI_MATKEY_TEXTURE(aiTextureType_DIFFUSE_ROUGHNESS, 0), p) == AI_SUCCESS)
        mt.roughnessKey = std::string(p.C_Str());
    if(s->mMaterials[materialIndex]->Get(AI_MATKEY_TEXTURE(aiTextureType_METALNESS, 0), p) == AI_SUCCESS)
        mt.metallicKey = std::string(p.C_Str());
    // E4 night26: tangent-space normal map. The FBX "NormalMap" layer lands on
    // aiTextureType_NORMALS; a "Height"/"Bump" layer lands on aiTextureType_HEIGHT.
    // Prefer NORMALS and fall back to HEIGHT so the same asset is found either way.
    if(s->mMaterials[materialIndex]->Get(AI_MATKEY_TEXTURE(aiTextureType_NORMALS, 0), p) == AI_SUCCESS) {
        mt.normalKey = std::string(p.C_Str());
    } else if(s->mMaterials[materialIndex]->Get(AI_MATKEY_TEXTURE(aiTextureType_HEIGHT, 0), p) == AI_SUCCESS) {
        mt.normalKey = std::string(p.C_Str());
    }
    float f = 0.0f;
    if(s->mMaterials[materialIndex]->Get(AI_MATKEY_METALLIC_FACTOR, f) == AI_SUCCESS) {
        mt.hasMetallicFactor = true;
        mt.metallicFactor    = (std::min)(1.0f, (std::max)(0.0f, f));
    }
    if(s->mMaterials[materialIndex]->Get(AI_MATKEY_ROUGHNESS_FACTOR, f) == AI_SUCCESS) {
        mt.hasRoughnessFactor = true;
        mt.roughnessFactor    = (std::min)(1.0f, (std::max)(0.0f, f));
    }
    // E4 night28 (transparent queue): material #0 opacity scalar. The skinned
    // path consumes this directly; the static path keeps its own verified read
    // (same key, same material #0) to preserve the existing mat-log order.
    if(s->mMaterials[materialIndex]->Get(AI_MATKEY_OPACITY, f) == AI_SUCCESS) {
        mt.hasOpacityFactor = true;
        mt.opacity          = (std::min)(1.0f, (std::max)(0.0f, f));
    }
    texLog("material textures %s mats=%u diffuseKey='%s' emissiveKey='%s' roughKey='%s' metalKey='%s' normalKey='%s' metalFactor=%d(%.3f) roughFactor=%d(%.3f) opacity=%d(%.3f) embedded=%u\n",
           fbxPath.c_str(), s->mNumMaterials, mt.diffuseKey.c_str(),
           mt.emissiveKey.c_str(), mt.roughnessKey.c_str(), mt.metallicKey.c_str(), mt.normalKey.c_str(),
           (int)mt.hasMetallicFactor, mt.metallicFactor,
           (int)mt.hasRoughnessFactor, mt.roughnessFactor,
           (int)mt.hasOpacityFactor, mt.opacity, s->mNumTextures);

    const std::string dir  = fileDir(fbxPath);
    const std::string base = fileBase(fbxPath);

    auto resolve = [&](const std::string& key, bool srgb) -> ID3D11ShaderResourceView* {
        if(key.empty() || key[0] == '*') {
            if(!key.empty())
                texLog("texture %s key '%s' is EMBEDDED -> not supported, no substitution\n",
                       fbxPath.c_str(), key.c_str());
            return nullptr;
        }
        std::string cand = key;                              // absolute or cwd-relative
        if(!fileExists(cand)) {
            cand = dir + key;                                // FBX-relative
            if(!fileExists(cand)) {
                size_t slash = key.find_last_of("/\\");
                std::string fname = (slash == std::string::npos) ? key : key.substr(slash + 1);
                cand = dir + base + ".fbm/" + fname;         // exporter .fbm sidecar
                if(!fileExists(cand)) {
                    texLog("texture %s key '%s' -> NONE (tried raw/dir/.fbm)\n",
                           fbxPath.c_str(), key.c_str());
                    return nullptr;
                }
            }
        }
        return Load(cand, srgb);
    };

    mt.diffuseSrv   = resolve(mt.diffuseKey, true);
    mt.emissiveSrv  = resolve(mt.emissiveKey, true);
    mt.roughnessSrv = resolve(mt.roughnessKey, false);
    mt.metallicSrv  = resolve(mt.metallicKey, false);
    mt.normalSrv    = resolve(mt.normalKey, false);   // E4 night26: tangent-space normal map
    return mt;
}

const std::string& LastLoadError()
{
    return g_lastError;
}

}    // namespace NativeTextureCache
