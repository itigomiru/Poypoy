//---------------------------------------------------------------------------
//! @file   AssimpProbe.cpp
//! @brief  FBX loader foundation probe (migration helper, run with --assimp-probe)
//!         Writes assimp_probe.txt + skin_probe.txt in the current directory.
//!         ASCII-only comments (project uses cp932/MBCS).
//---------------------------------------------------------------------------
#include <assimp/Importer.hpp>
#include <assimp/scene.h>
#include <assimp/postprocess.h>

#include <fstream>
#include <string>

namespace
{

//! Recursively dump node names + whether an anim channel targets them.
void DumpNodes(const aiNode* node, const aiAnimation* anim, std::ofstream& out, int depth)
{
    if(node == nullptr) { return; }

    bool hasChannel = (anim != nullptr);
    out << "node \"" << node->mName.C_Str() << "\" depth=" << depth;
    out << " local.a4,b4,c4=" << node->mTransformation.a4 << ","
        << node->mTransformation.b4 << "," << node->mTransformation.c4;
    out << " children=" << node->mNumChildren << "\n";

    for(unsigned int i = 0; i < node->mNumChildren; ++i) {
        DumpNodes(node->mChildren[i], anim, out, depth + 1);
    }
}

//! Read one FBX, report skeleton/animation stats to out.
void ProbeOne(const char* path, std::ofstream& out)
{
    Assimp::Importer importer;
    const aiScene* scene = importer.ReadFile(path,
        aiProcess_Triangulate | aiProcess_ValidateDataStructure);

    out << "----------------------------------------\n";
    out << "FILE: " << path << "\n";
    if(scene == nullptr) {
        out << "  LOAD FAIL: " << importer.GetErrorString() << "\n";
        return;
    }

    size_t totalVerts = 0, totalTris = 0, totalBones = 0, skinnedMeshes = 0;
    for(unsigned int mi = 0; mi < scene->mNumMeshes; ++mi) {
        const aiMesh* mesh = scene->mMeshes[mi];
        totalVerts += mesh->mNumVertices;
        if(mesh->HasFaces()) { totalTris += mesh->mNumFaces; }
        totalBones += mesh->mNumBones;
        if(mesh->HasBones()) { ++skinnedMeshes; }
        out << "  mesh[" << mi << "] \"" << mesh->mName.C_Str()
            << "\" verts=" << mesh->mNumVertices
            << " faces=" << (mesh->HasFaces() ? mesh->mNumFaces : 0)
            << " bones=" << mesh->mNumBones
            << "\n";
        // per-mesh AABB so giant hidden meshes are visible in the report
        if(mesh->mNumVertices > 0) {
            float mn[3] = {1e30f,1e30f,1e30f}, mx[3] = {-1e30f,-1e30f,-1e30f};
            for(unsigned int v = 0; v < mesh->mNumVertices; ++v) {
                const aiVector3D& p = mesh->mVertices[v];
                if(p.x < mn[0]) mn[0]=p.x; if(p.x > mx[0]) mx[0]=p.x;
                if(p.y < mn[1]) mn[1]=p.y; if(p.y > mx[1]) mx[1]=p.y;
                if(p.z < mn[2]) mn[2]=p.z; if(p.z > mx[2]) mx[2]=p.z;
            }
            out << "    aabb=(" << mn[0] << "," << mn[1] << "," << mn[2]
                << ")..(" << mx[0] << "," << mx[1] << "," << mx[2] << ")\n";
        }
    }

    size_t rootChildren = 0;
    if(scene->mRootNode != nullptr) { rootChildren = scene->mRootNode->mNumChildren; }

    size_t totalAnimChannels = 0;
    for(unsigned int an = 0; an < scene->mNumAnimations; ++an) {
        const aiAnimation* anim = scene->mAnimations[an];
        totalAnimChannels += anim->mNumChannels;
        out << "  anim[" << an << "] \"" << anim->mName.C_Str()
            << "\" duration=" << anim->mDuration
            << " fps=" << anim->mTicksPerSecond
            << " channels=" << anim->mNumChannels
            << "\n";
    }

    out << "  SUMMARY meshes=" << scene->mNumMeshes
        << " rootChildren=" << rootChildren
        << " verts=" << totalVerts
        << " tris=" << totalTris
        << " bones(mesh)=" << totalBones
        << " skinnedMeshes=" << skinnedMeshes
        << " anims=" << scene->mNumAnimations
        << " animChannels=" << totalAnimChannels
        << "\n";
}

//! Dump skinning/animation details for a rigged FBX (bone offsets, anim channels,
//! node hierarchy, and the first few weighted vertices for mapping verification).
void DumpSkin(const char* path, std::ofstream& out)
{
    Assimp::Importer importer;
    const aiScene* scene = importer.ReadFile(path,
        aiProcess_Triangulate | aiProcess_ValidateDataStructure);
    if(scene == nullptr) {
        out << "SKIN FILE: " << path << " LOAD FAIL\n";
        return;
    }

    out << "========================================\n";
    out << "SKIN FILE: " << path << "\n";
    out << "rootNodeName=\"" << scene->mRootNode->mName.C_Str() << "\"\n";

    // per-mesh bone offsets (inverse bind), keyed by mesh-local bone index
    for(unsigned int mi = 0; mi < scene->mNumMeshes; ++mi) {
        const aiMesh* mesh = scene->mMeshes[mi];
        if(mesh->mNumBones == 0) { continue; }
        out << "mesh[" << mi << "] bones=" << mesh->mNumBones << "\n";
        for(unsigned int bi = 0; bi < mesh->mNumBones; ++bi) {
            const aiBone* b = mesh->mBones[bi];
            const aiMatrix4x4& m = b->mOffsetMatrix;
            out << "  boneIdx[" << bi << "] name=\"" << b->mName.C_Str()
                << "\" weights=" << b->mNumWeights
                << " off_t=(" << m.a4 << "," << m.b4 << "," << m.c4 << ")\n";
        }
    }

    // animation channels (node name + key counts + rotation order)
    const aiAnimation* firstAnim = scene->mNumAnimations > 0 ? scene->mAnimations[0] : nullptr;
    for(unsigned int ai = 0; ai < scene->mNumAnimations; ++ai) {
        const aiAnimation* anim = scene->mAnimations[ai];
        out << "anim[" << ai << "] \"" << anim->mName.C_Str()
            << "\" ticks=" << anim->mDuration << " fps=" << anim->mTicksPerSecond
            << " channels=" << anim->mNumChannels << "\n";
        for(unsigned int ci = 0; ci < anim->mNumChannels; ++ci) {
            const aiNodeAnim* na = anim->mChannels[ci];
            out << "  chan[" << ci << "] node=\"" << na->mNodeName.C_Str()
                << "\" posKeys=" << na->mNumPositionKeys
                << " rotKeys=" << na->mNumRotationKeys
                << " scaleKeys=" << na->mNumScalingKeys << "\n";
            // first key samples so we can see rest values / whether pos/scale vary
            if(na->mNumPositionKeys > 0) {
                out << "    pos[0]=(" << na->mPositionKeys[0].mValue.x
                    << "," << na->mPositionKeys[0].mValue.y << "," << na->mPositionKeys[0].mValue.z << ")";
                if(na->mNumPositionKeys > 1) {
                    const aiVectorKey& last = na->mPositionKeys[na->mNumPositionKeys - 1];
                    out << " pos[N]=(" << last.mValue.x << "," << last.mValue.y << "," << last.mValue.z << ")";
                }
                out << "\n";
            }
        }
    }

    // node hierarchy names (to match bone names -> nodes)
    out << "NODES:\n";
    DumpNodes(scene->mRootNode, firstAnim, out, 0);

    // first weighted vertices of the first skinned mesh (mesh-local bone idx + weight)
    for(unsigned int mi = 0; mi < scene->mNumMeshes; ++mi) {
        const aiMesh* mesh = scene->mMeshes[mi];
        if(mesh->mNumBones == 0) { continue; }
        out << "WEIGHTS mesh[" << mi << "] (first 12 verts):\n";
        unsigned int printed = 0;
        for(unsigned int v = 0; v < mesh->mNumVertices && printed < 12; ++v) {
            out << "  v" << v << ": ";
            // scan bones that affect this vertex (O(bones*weights) - only small prefix)
            bool any = false;
            for(unsigned int bi = 0; bi < mesh->mNumBones; ++bi) {
                const aiBone* b = mesh->mBones[bi];
                for(unsigned int wi = 0; wi < b->mNumWeights; ++wi) {
                    if(b->mWeights[wi].mWeight > 0.001f && b->mWeights[wi].mVertexId == v) {
                        out << "[b" << bi << "=" << b->mWeights[wi].mWeight << "] ";
                        any = true;
                    }
                }
            }
            out << (any ? "" : "(no weights)") << "\n";
            ++printed;
        }
        break;
    }
}

}   // namespace

//! Assimp load self-check (writes assimp_probe.txt + skin_probe.txt in current dir).
void RunAssimpProbe()
{
    static const char* targets[] = {
        "data/Game/Models/Object/SmallCrystal.fbx",
        "data/Game/Models/Player/Player1.fbx",
        "data/Game/Models/Enemy/Enemy.fbx",
        "data/Game/Models/Object/Crystal.fbx",
    };

    std::ofstream out("assimp_probe.txt");
    out << "Assimp probe begin\n";
    for(const char* p : targets) { ProbeOne(p, out); }
    DumpSkin("data/Game/Models/Player/Player1.fbx", out);
    DumpSkin("data/Game/Models/Player/Anims/Idle.fbx", out);
    out << "Assimp probe end\n";
    out.flush();
}
