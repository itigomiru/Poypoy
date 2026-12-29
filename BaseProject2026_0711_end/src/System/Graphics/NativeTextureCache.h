//---------------------------------------------------------------------------
//! @file   NativeTextureCache.h
//! @brief  Stage4 E4-C: shader-resource-view cache for the native DX11 path.
//!         ASCII only. Decodes images through the existing GDI+ TextureLoader
//!         (LoadTextureRGBA -> straight-alpha RGBA8) and uploads them to the
//!         SHARED DxLib device (GetD3DDevice; no new device/swapchain ever).
//!         Same path (case-insensitive) loads exactly once; SRVs live as long
//!         as the process. Failure reasons are logged to e4_textures.log.
//---------------------------------------------------------------------------
#pragma once

#include <d3d11.h>
#include <string>

namespace NativeTextureCache {

//! @brief Load (cached) an image and return its SRV, or nullptr on failure
//!        (see LastLoadError). Path resolution is done by the CALLER; this
//!        function only opens the given file path. Lazy-inits device handles.
ID3D11ShaderResourceView* Load(const std::string& pathUtf8, bool srgb = false);

//! @brief Start decoding an image on a worker thread so that a later Load() of the
//!        same path only has to upload it. No-op when it is already loaded.
void Prefetch(const std::string& pathUtf8);

//! @brief Number of prefetched images still being decoded.
unsigned PendingPrefetches();

//! @brief Drop prefetched images nobody loaded (waits for running decodes).
void DiscardPrefetches();

//! @brief Sampler state (linear/filter, wrap addressing), lazily created.
ID3D11SamplerState* LinearWrap();

//! @brief Material maps + scalar factors read from material #0 of an FBX file.
//!        E4-C: diffuse/emissive maps. E4 Phase2(PBR): roughness/metalness maps
//!        and the PBR metallicRoughness WORKFLOW SCALAR factors (used when the
//!        map is absent; assets without rough/metal maps keep scalar fallback).
struct MaterialTextures {
    std::string diffuseKey;     // raw assimp key string ("" = absent)
    std::string emissiveKey;    // raw assimp key string ("" = absent)
    std::string roughnessKey;   // raw assimp key string ("" = absent)
    std::string metallicKey;    // raw assimp key string ("" = absent)
    std::string normalKey;      // E4 night26: tangent-space normal map key ("" = absent)
    ID3D11ShaderResourceView* diffuseSrv  = nullptr;   // nullptr = unresolved
    ID3D11ShaderResourceView* emissiveSrv = nullptr;   // nullptr = unresolved
    ID3D11ShaderResourceView* roughnessSrv = nullptr;  // nullptr = absent/unresolved
    ID3D11ShaderResourceView* metallicSrv  = nullptr;  // nullptr = absent/unresolved
    ID3D11ShaderResourceView* normalSrv = nullptr;     // E4 night26 normal map (absent/unresolved -> nullptr)
    bool   hasMetallicFactor = false;    // FBX carried an explicit metal factor
    float  metallicFactor    = 0.0f;     // 0..1 (valid only when hasMetallicFactor)
    bool   hasRoughnessFactor = false;   // FBX carried an explicit rough factor
    float  roughnessFactor   = 0.0f;     // 0..1 (valid only when hasRoughnessFactor)
    // E4 night28 (transparent queue): material #0 opacity scalar
    // (AI_MATKEY_OPACITY). Absent = opaque (hasOpacityFactor=false, 1.0).
    bool   hasOpacityFactor  = false;    // FBX carried an explicit opacity
    float  opacity           = 1.0f;     // 0..1 (valid only when hasOpacityFactor)
};

//! @brief Read material #0 texture references (DIFFUSE + EMISSIVE + ROUGHNESS +
//!        METALNESS) from an FBX and resolve them against the FBX directory
//!        (raw key, fbx-dir relative, fbx-dir/<fbxbase>.fbm/ fallback; absolute
//!        kept). Also reads the metallic/roughness scalar factors. Loads through
//!        Load() when found. Absent/missing textures stay nullptr and are logged;
//!        nothing is substituted.
MaterialTextures LoadFromMaterial(const std::string& fbxPath, unsigned materialIndex = 0);

//! @brief Reason for the most recent Load() failure (empty when success).
const std::string& LastLoadError();

}    // namespace NativeTextureCache
