// AssimpModelLoader.cpp : Assimp -> GPU リソース変換の実装
#include "Resources/AssimpModelLoader.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <vector>

#include <assimp/Importer.hpp>
#include <assimp/scene.h>
#include <assimp/postprocess.h>
#include <assimp/material.h>

#include "Core/Log.h"
#include "Graphics/Model.h"
#include "Resources/TextureManager.h"

namespace {

    using ModelData::BlendMode;
    using ModelData::Material;
    using ModelData::LitVertex;

    struct Bounds {
        Math::Float3 min = { FLT_MAX, FLT_MAX, FLT_MAX };
        Math::Float3 max = { -FLT_MAX, -FLT_MAX, -FLT_MAX };

        void Add(const Math::Float3& p) {
            min.x = std::min(min.x, p.x);
            min.y = std::min(min.y, p.y);
            min.z = std::min(min.z, p.z);
            max.x = std::max(max.x, p.x);
            max.y = std::max(max.y, p.y);
            max.z = std::max(max.z, p.z);
        }
    };

    // テクスチャ相対パスをモデル基準ディレクトリから解決するための補助
    std::string DirName(const std::string& path) {
        size_t slash = path.find_last_of("/\\");
        return (slash == std::string::npos) ? std::string() : path.substr(0, slash);
    }
    std::string JoinPath(const std::string& dir, const std::string& file) {
        if (dir.empty()) return file;
        const char sep = dir.back();
        if (sep == '/' || sep == '\\') return dir + "/" + file;
        return dir + "/" + file;
    }

    Material ExtractMaterial(const aiMaterial* mat, ID3D11Device* device,
                             TextureManager* textures, const std::string& modelDir) {
        Material m;
        aiColor3D diffuse(1.0f, 1.0f, 1.0f);
        if (mat && mat->Get(AI_MATKEY_COLOR_DIFFUSE, diffuse) == AI_SUCCESS) {
            m.baseColor = { diffuse.r, diffuse.g, diffuse.b };
        }
        float opacity = 1.0f;
        if (mat && mat->Get(AI_MATKEY_OPACITY, opacity) == AI_SUCCESS) {
            m.opacity = opacity;
        }
        int twoSided = 0;
        if (mat && mat->Get(AI_MATKEY_TWOSIDED, twoSided) == AI_SUCCESS) {
            m.twoSided = (twoSided != 0);
        }
        // opacity が 1 未満ならアルファブレンド扱い (Additive/Multiply はマテリアル上書きで対応)
        if (m.opacity < 0.999f) {
            m.blend = BlendMode::AlphaBlend;
        }
        if (mat && textures) {
            aiString texPath;
            if (mat->Get(AI_MATKEY_TEXTURE_DIFFUSE(0), texPath) == AI_SUCCESS) {
                const std::string full = JoinPath(modelDir, std::string(texPath.C_Str()));
                m.albedo = textures->GetOrCreate(device, full);
            }
        }
        return m;
    }

    // aiMatrix4x4 (平行移動を第4列 a4,b4,c4 に保持する列ベクトル方式)
    // -> Math::Float4x4 (平行移動を第4行に置く行ベクトル方式) へ転置して変換
    Math::Float4x4 ToFloat4x4(const aiMatrix4x4& a) {
        Math::Float4x4 r;
        r.m[0][0] = a.a1; r.m[0][1] = a.b1; r.m[0][2] = a.c1; r.m[0][3] = a.d1;
        r.m[1][0] = a.a2; r.m[1][1] = a.b2; r.m[1][2] = a.c2; r.m[1][3] = a.d2;
        r.m[2][0] = a.a3; r.m[2][1] = a.b3; r.m[2][2] = a.c3; r.m[2][3] = a.d3;
        r.m[3][0] = a.a4; r.m[3][1] = a.b4; r.m[3][2] = a.c4; r.m[3][3] = a.d4;
        return r;
    }

    // ノード階層を再帰し、累積変換を頂点にベイクする(行ベクトル: v * M)
    void ProcessNode(const aiScene* scene, ID3D11Device* device,
                     Model& model, const aiNode* node, Bounds& bounds,
                     const Math::Float4x4& parentWorld) {
        const Math::Float4x4 local = ToFloat4x4(node->mTransformation);
        const Math::Float4x4 world = Math::Float4x4::Multiply(local, parentWorld);
        const Math::Float4x4 normalMat = Math::Float4x4::InverseTranspose3x3(world);

        for (u32 m = 0; m < node->mNumMeshes; ++m) {
            const u32 meshIndex = node->mMeshes[m];
            const aiMesh* am = scene->mMeshes[meshIndex];
            if (!am || am->mPrimitiveTypes == 0) continue;

            std::vector<LitVertex> vertices;
            vertices.reserve(am->mNumVertices);
            f32 cx = 0.0f, cy = 0.0f, cz = 0.0f;
            const aiVector3D* uvs = am->mTextureCoords[0];
            Math::Float2 uvMin = { FLT_MAX, FLT_MAX };
            Math::Float2 uvMax = { -FLT_MAX, -FLT_MAX };
            for (u32 v = 0; v < am->mNumVertices; ++v) {
                LitVertex lv;
                const Math::Float3 rawPos = { am->mVertices[v].x, am->mVertices[v].y, am->mVertices[v].z };
                lv.position = Math::TransformPoint(world, rawPos);
                const Math::Float3 rawN = am->mNormals
                    ? Math::Float3{ am->mNormals[v].x, am->mNormals[v].y, am->mNormals[v].z }
                    : Math::Float3{ 0.0f, 1.0f, 0.0f };
                lv.normal = Math::Float3::Normalize(Math::TransformVector(normalMat, rawN));
                if (uvs) {
                    lv.texCoord = { uvs[v].x, uvs[v].y };
                    uvMin.x = std::min(uvMin.x, uvs[v].x);
                    uvMin.y = std::min(uvMin.y, uvs[v].y);
                    uvMax.x = std::max(uvMax.x, uvs[v].x);
                    uvMax.y = std::max(uvMax.y, uvs[v].y);
                }
                vertices.push_back(lv);
                cx += lv.position.x;
                cy += lv.position.y;
                cz += lv.position.z;
                bounds.Add(lv.position);
            }
            if (!uvs) { uvMin = { 0.0f, 0.0f }; uvMax = { 0.0f, 0.0f }; }
            const u32 vertCount = static_cast<u32>(vertices.size());
            Math::Float3 centroid = { 0.0f, 0.0f, 0.0f };
            if (vertCount > 0) {
                const f32 inv = 1.0f / static_cast<f32>(vertCount);
                centroid = { cx * inv, cy * inv, cz * inv };
            }

            std::vector<u32> indices;
            for (u32 f = 0; f < am->mNumFaces; ++f) {
                const aiFace& face = am->mFaces[f];
                for (u32 i = 0; i < face.mNumIndices; ++i)
                    indices.push_back(face.mIndices[i]);
            }

            auto mesh = std::make_unique<Mesh>();
            if (!mesh->Initialize(device, vertices.data(), static_cast<u32>(vertices.size()),
                    sizeof(LitVertex), indices.data(), static_cast<u32>(indices.size()),
                    DXGI_FORMAT_R32_UINT)) {
                Log::Error("AssimpModelLoader: failed to create buffers for mesh '%s'.",
                    am->mName.C_Str());
                continue;
            }
            model.AddVertexCount(static_cast<u32>(vertices.size()));
            model.AddSubMesh(std::move(mesh), am->mMaterialIndex, centroid, uvMin, uvMax);
        }

        for (u32 c = 0; c < node->mNumChildren; ++c)
            ProcessNode(scene, device, model, node->mChildren[c], bounds, world);
    }

} // namespace

bool AssimpModelLoader::Load(ID3D11Device* device, TextureManager* textures,
                             const std::string& path, Model& out) {
    if (!device) {
        Log::Error("AssimpModelLoader::Load : device is null.");
        return false;
    }

    Assimp::Importer importer;
    const unsigned flags =
        aiProcess_Triangulate |
        aiProcess_GenNormals |
        aiProcess_ValidateDataStructure |
        aiProcess_FlipUVs;

    const aiScene* scene = importer.ReadFile(path.c_str(), flags);
    if (!scene || scene->mFlags & AI_SCENE_FLAGS_INCOMPLETE || !scene->mRootNode) {
        Log::Error("Assimp failed to load '%s': %s", path.c_str(), importer.GetErrorString());
        return false;
    }

    out.SetName(scene->mRootNode ? scene->mRootNode->mName.C_Str() : path);

    const std::string modelDir = DirName(path);

    // マテリアル(ノードの mMaterialIndex はシーン全体を参照するので先に全て構築)
    for (u32 i = 0; i < scene->mNumMaterials; ++i)
        out.AddMaterial(ExtractMaterial(scene->mMaterials[i], device, textures, modelDir));

    Bounds bounds;
    ProcessNode(scene, device, out, scene->mRootNode, bounds, Math::Float4x4::Identity());

    if (out.SubMeshes().empty()) {
        Log::Error("Assimp loaded no meshes from '%s'.", path.c_str());
        return false;
    }

    // 境界球
    const Math::Float3 center = {
        (bounds.min.x + bounds.max.x) * 0.5f,
        (bounds.min.y + bounds.max.y) * 0.5f,
        (bounds.min.z + bounds.max.z) * 0.5f,
    };
    f32 radius = 0.0f;
    const Math::Float3 h = {
        (bounds.max.x - bounds.min.x) * 0.5f,
        (bounds.max.y - bounds.min.y) * 0.5f,
        (bounds.max.z - bounds.min.z) * 0.5f,
    };
    radius = Math::Float3::Length(h);
    out.SetBounds(center, radius);

    // TRS/階層合成の自己検証(実データ不要・行ベクトル/左手系の実挙動を担保)
    {
        const f32 eps = 1e-4f;
        const Math::Float4x4 world = Math::Float4x4::Multiply(
            Math::Float4x4::Scale({ 5.0f, 1.0f, 1.0f }),
            Math::Float4x4::Translation({ 2.0f, 0.0f, 0.0f }));
        const Math::Float3 p = Math::TransformPoint(world, { 1.0f, 0.0f, 0.0f });
        const Math::Float3 n = Math::TransformVector(
            Math::Float4x4::InverseTranspose3x3(world), { 1.0f, 0.0f, 0.0f });
        const bool posOk = std::fabs(p.x - 7.0f) < eps && std::fabs(p.y) < eps && std::fabs(p.z) < eps;
        const bool nrmOk = std::fabs(n.x - 0.2f) < eps && std::fabs(n.y) < eps && std::fabs(n.z) < eps;
        Log::Info("TRS self-check: pos(%.3f,%.3f,%.3f)=%s nrm(%.3f)=%s",
            p.x, p.y, p.z, posOk ? "OK" : "FAIL", n.x, nrmOk ? "OK" : "FAIL");
        if (!posOk || !nrmOk) Log::Warn("TRS self-check FAILED - hierarchy transforms may be wrong.");
    }

    Log::Info("Assimp loaded '%s': %u submesh, %u material, %u vertex.",
        path.c_str(), static_cast<u32>(out.SubMeshes().size()),
        static_cast<u32>(out.Materials().size()), out.VertexCount());

    u32 opaqueMaterials = 0, transparentMaterials = 0;
    for (const auto& m : out.Materials()) {
        if (m.blend == ModelData::BlendMode::Opaque && m.opacity >= 0.999f) ++opaqueMaterials;
        else ++transparentMaterials;
    }
    Log::Info("  blend split: %u opaque / %u transparent material.", opaqueMaterials, transparentMaterials);
    return true;
}
