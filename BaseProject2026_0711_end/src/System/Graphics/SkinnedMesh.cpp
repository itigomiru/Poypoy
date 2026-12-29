//---------------------------------------------------------------------------
//! @file   SkinnedMesh.cpp
//! @brief  Skinned mesh asset (see SkinnedMesh.h). ASCII comments only.
//---------------------------------------------------------------------------
#include "System/Graphics/SkinnedMesh.h"

#include "System/Graphics/FbxSceneFile.h"
#include <assimp/Importer.hpp>
#include <assimp/scene.h>
#include <assimp/postprocess.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <unordered_map>

using namespace DirectX;

static std::string g_skinnedLastError;

const std::string& SkinnedMesh::LastError()
{
    return g_skinnedLastError;
}

namespace {

XMMATRIX FromAssimp(const aiMatrix4x4& a)
{
    // aiMatrix4x4 stores the COLUMN-convention matrix. For DirectXMath row-vector
    // mul(v,M) we need its TRANSPOSE, so load column-major into a row-major float4x4.
    // (Same convention as the validated --dx11-skin-probe helper.)
    float arr[16] = {
        a.a1, a.b1, a.c1, a.d1,
        a.a2, a.b2, a.c2, a.d2,
        a.a3, a.b3, a.c3, a.d3,
        a.a4, a.b4, a.c4, a.d4
    };
    XMFLOAT4X4 f;
    std::memcpy(&f, arr, sizeof(f));
    return XMLoadFloat4x4(&f);
}

void FlattenNodesImpl(const aiNode* node, int parent,
                      std::vector<XMMATRIX>& localStatic,
                      std::vector<int>& parentOf,
                      std::unordered_map<std::string, int>& nameToIndex)
{
    if (node == nullptr) return;
    int idx = (int)localStatic.size();
    localStatic.push_back(FromAssimp(node->mTransformation));
    parentOf.push_back(parent);
    nameToIndex[std::string(node->mName.C_Str())] = idx;
    for (unsigned i = 0; i < node->mNumChildren; ++i)
        FlattenNodesImpl(node->mChildren[i], idx, localStatic, parentOf, nameToIndex);
}

//------------------------------------------------------------------------
// E4-C-D helpers: TRS-space sampling/composition for clip cross-fade.
// Blending happens per joint in TRS space (lerp pos/scale, shortest-path
// slerp rot) BEFORE hierarchy accumulation, so one blended pose drives one
// palette build (never two overlay draws).
//------------------------------------------------------------------------
using Pose = SkmTrs::Pose;    // declared in SkinnedMesh.h (E4-C-D)

XMMATRIX ComposeTrs(const Pose& p)
{
    return XMMatrixScaling(p.scale.x, p.scale.y, p.scale.z) *
           XMMatrixRotationQuaternion(XMLoadFloat4(&p.rot)) *
           XMMatrixTranslation(p.pos.x, p.pos.y, p.pos.z);
}

void DecomposeTrs(const XMMATRIX& m, Pose& out)
{
    XMVECTOR s, q, t;
    XMMatrixDecompose(&s, &q, &t, m);
    out.pos  = XMFLOAT3(XMVectorGetX(t), XMVectorGetY(t), XMVectorGetZ(t));
    out.rot  = XMFLOAT4(XMVectorGetX(q), XMVectorGetY(q), XMVectorGetZ(q), XMVectorGetW(q));
    out.scale = XMFLOAT3(XMVectorGetX(s), XMVectorGetY(s), XMVectorGetZ(s));
}

Pose LerpTrs(const Pose& a, const Pose& b, float w)
{
    Pose o;
    XMVECTOR pa = XMLoadFloat3(&a.pos), pb = XMLoadFloat3(&b.pos);
    XMVECTOR sa = XMLoadFloat3(&a.scale), sb = XMLoadFloat3(&b.scale);
    XMVECTOR qa = XMLoadFloat4(&a.rot), qb = XMLoadFloat4(&b.rot);
    if (XMVector3Dot(qa, qb).m128_f32[0] < 0.0f)
        qb = XMVectorNegate(qb);    // shortest arc
    XMStoreFloat3(&o.pos,   XMVectorLerp(pa, pb, w));
    XMStoreFloat3(&o.scale, XMVectorLerp(sa, sb, w));
    XMStoreFloat4(&o.rot, XMQuaternionSlerp(qa, qb, w));
    return o;
}

} // namespace

bool SkinnedMesh::Load(const char* path)
{
    g_skinnedLastError.clear();
    const auto     importer = FbxSceneFile::Read(path, FbxSceneFile::Purpose::Skinned);
    const aiScene* scene    = importer->GetScene();
    if (scene == nullptr || scene->mNumMeshes == 0) {
        g_skinnedLastError = std::string("ReadFile: ") + (scene ? "no meshes" : importer->GetErrorString());
        return false;
    }

    const aiMesh* mesh = nullptr;
    for (unsigned m = 0; m < scene->mNumMeshes; ++m) {
        if (scene->mMeshes[m]->mNumBones > 0) { mesh = scene->mMeshes[m]; break; }
    }
    if (mesh == nullptr) { g_skinnedLastError = "no skinned mesh"; return false; }

    const unsigned nv = mesh->mNumVertices;
    const unsigned nb = mesh->mNumBones;
    if (nb == 0 || nb > (unsigned)MAX_BONES) {
        g_skinnedLastError = "bone count out of range: " + std::to_string(nb);
        return false;
    }

    // joints: flatten the node tree (clip-independent)
    std::vector<XMMATRIX> localStatic;
    std::vector<int> parentOf;
    std::unordered_map<std::string, int> nameToIndex;
    FlattenNodesImpl(scene->mRootNode, -1, localStatic, parentOf, nameToIndex);
    joints_.clear();
    for (size_t j = 0; j < localStatic.size(); ++j) {
        Joint jt; jt.parent = parentOf[j]; jt.localStatic = localStatic[j];
        joints_.push_back(jt);
    }
    jointNameToIndex_ = nameToIndex;    // E4-B: needed by LoadAnimation

    // clips: copy every animation's channels into plain keys.
    clips_.clear();
    for (unsigned a = 0; a < scene->mNumAnimations; ++a) {
        Clip clip;
        if(!ExtractClip(scene->mAnimations[a], clip)) continue;
        clips_.push_back(std::move(clip));
    }

    // bones: offset matrices + node mapping
    boneOffset_.resize(nb);
    boneNode_.assign(nb, -1);
    boneNodeMissing_ = 0;
    for (unsigned b = 0; b < nb; ++b) {
        boneOffset_[b] = FromAssimp(mesh->mBones[b]->mOffsetMatrix);
        auto it = nameToIndex.find(std::string(mesh->mBones[b]->mName.C_Str()));
        if (it != nameToIndex.end()) boneNode_[b] = it->second;
        else ++boneNodeMissing_;
    }

    // per-vertex top-4 influence (normalized weights)
    std::vector<std::vector<std::pair<unsigned, float>>> vertBones(nv);
    for (unsigned b = 0; b < nb; ++b) {
        const aiBone* bo = mesh->mBones[b];
        for (unsigned w = 0; w < bo->mNumWeights; ++w) {
            unsigned vid = bo->mWeights[w].mVertexId;
            float pw = bo->mWeights[w].mWeight;
            if (vid < nv && pw > 0.001f) vertBones[vid].push_back(std::make_pair(b, pw));
        }
    }
    bool hasN = mesh->HasNormals();
    bool hasUV = (mesh->mTextureCoords[0] != nullptr);    // E4-C
    float mn[3] = {1e9f, 1e9f, 1e9f}, mx[3] = {-1e9f, -1e9f, -1e9f};
    verts_.clear(); verts_.resize(nv);
    for (unsigned v = 0; v < nv; ++v) {
        Vertex& sv = verts_[v];
        sv.px = mesh->mVertices[v].x; sv.py = mesh->mVertices[v].y; sv.pz = mesh->mVertices[v].z;
        if (hasN) { sv.nx = mesh->mNormals[v].x; sv.ny = mesh->mNormals[v].y; sv.nz = mesh->mNormals[v].z; }
        else      { sv.ny = 1.0f; }
        if (hasUV) { sv.u = mesh->mTextureCoords[0][v].x; sv.v = 1.0f - mesh->mTextureCoords[0][v].y; }    // FBX V is bottom-up
        mn[0] = std::min(mn[0], sv.px); mx[0] = std::max(mx[0], sv.px);
        mn[1] = std::min(mn[1], sv.py); mx[1] = std::max(mx[1], sv.py);
        mn[2] = std::min(mn[2], sv.pz); mx[2] = std::max(mx[2], sv.pz);

        std::vector<std::pair<unsigned, float>>& list = vertBones[v];
        std::sort(list.begin(), list.end(),
                  [](const std::pair<unsigned, float>& a, const std::pair<unsigned, float>& b) { return a.second > b.second; });
        float sum = 0.0f;
        for (unsigned k = 0; k < list.size() && k < 4; ++k) sum += list[k].second;
        if (sum <= 0.0f) {
            sv.boneIdx[0] = 0;  sv.boneWeight[0] = 1.0f;
            for (int k = 1; k < 4; ++k) { sv.boneIdx[k] = 0; sv.boneWeight[k] = 0.0f; }
        } else {
            for (int k = 0; k < 4; ++k) {
                if ((unsigned)k < list.size()) { sv.boneIdx[k] = (unsigned char)list[k].first; sv.boneWeight[k] = list[k].second / sum; }
                else                            { sv.boneIdx[k] = 0; sv.boneWeight[k] = 0.0f; }
            }
        }
    }
    inds_.clear();
    for (unsigned f = 0; f < mesh->mNumFaces; ++f) {
        const aiFace& fc = mesh->mFaces[f];
        for (unsigned k = 0; k < fc.mNumIndices; ++k) inds_.push_back(fc.mIndices[k]);
    }
    if (verts_.empty() || inds_.empty()) { g_skinnedLastError = "empty mesh"; return false; }

    // fit: center + uniform scale to ~2 units (same rule as the validated probe)
    float cx = (mn[0] + mx[0]) * 0.5f, cy = (mn[1] + mx[1]) * 0.5f, cz = (mn[2] + mx[2]) * 0.5f;
    float ext = mx[0] - mn[0]; if (mx[1] - mn[1] > ext) ext = mx[1] - mn[1]; if (mx[2] - mn[2] > ext) ext = mx[2] - mn[2];
    float sc = (ext > 1e-5f) ? (2.0f / ext) : 1.0f;
    fit_ = XMMatrixMultiply(XMMatrixTranslation(-cx, -cy, -cz), XMMatrixScaling(sc, sc, sc));

    // bind correction from clip0 t=0 (same derivation as the probe)
    hasSkeleton_ = true;
    if (!joints_.empty() && boneNode_[0] >= 0) {
        std::vector<XMMATRIX> g0;
        ComputeGlobals(0u, 0.0, g0);
        XMMATRIX pbind = boneOffset_[0] * g0[boneNode_[0]];
        correction_ = XMMatrixInverse(nullptr, pbind);
    }
    return true;
}

bool SkinnedMesh::ExtractClip(const aiAnimation* an, Clip& outClip)
{
    if (an == nullptr) return false;
    // Ticks normalize to seconds so playback dt maps directly to time.
    double tps = (an->mTicksPerSecond > 0.0) ? (double)an->mTicksPerSecond : 1.0;
    outClip.name = std::string(an->mName.C_Str());
    outClip.duration = (double)an->mDuration / tps;
    auto tk = [&](double raw) { return raw / tps; };
    outClip.nodeToTrack.assign(joints_.size(), -1);
    unsigned unmapped = 0;
    lastUnmappedNames_.clear();
    for (unsigned c = 0; c < an->mNumChannels; ++c) {
        const aiNodeAnim* na = an->mChannels[c];
        auto it = jointNameToIndex_.find(std::string(na->mNodeName.C_Str()));
        if (it == jointNameToIndex_.end()) {
            ++unmapped;
            if (unmapped <= 8)
                lastUnmappedNames_ += std::string(na->mNodeName.C_Str()) + " ";
            continue;
        }
        int ti = (int)outClip.tracks.size();
        outClip.tracks.push_back(NodeTrack());
        NodeTrack& tr = outClip.tracks.back();
        tr.pos.reserve(na->mNumPositionKeys);
        for (unsigned k = 0; k < na->mNumPositionKeys; ++k)
            tr.pos.push_back(VecKey{tk(na->mPositionKeys[k].mTime),
                XMFLOAT3(na->mPositionKeys[k].mValue.x, na->mPositionKeys[k].mValue.y, na->mPositionKeys[k].mValue.z)});
        tr.scale.reserve(na->mNumScalingKeys);
        for (unsigned k = 0; k < na->mNumScalingKeys; ++k)
            tr.scale.push_back(VecKey{tk(na->mScalingKeys[k].mTime),
                XMFLOAT3(na->mScalingKeys[k].mValue.x, na->mScalingKeys[k].mValue.y, na->mScalingKeys[k].mValue.z)});
        tr.rot.reserve(na->mNumRotationKeys);
        for (unsigned k = 0; k < na->mNumRotationKeys; ++k)
            tr.rot.push_back(QuatKey{tk(na->mRotationKeys[k].mTime),
                XMFLOAT4(na->mRotationKeys[k].mValue.x, na->mRotationKeys[k].mValue.y,
                         na->mRotationKeys[k].mValue.z, na->mRotationKeys[k].mValue.w)});
        outClip.nodeToTrack[it->second] = ti;
    }
    lastUnmappedChannels_ = unmapped;    // per-file diagnostic
    return !outClip.tracks.empty();
}

const std::string& SkinnedMesh::ClipName(unsigned i) const
{
    static const std::string s_empty;
    if (i >= clips_.size()) return s_empty;
    return clips_[i].name;
}

bool SkinnedMesh::LoadAnimation(const char* path)
{
    lastUnmappedChannels_ = 0;
    if (!hasSkeleton_) { g_skinnedLastError = "LoadAnimation before Load"; return false; }
    const auto     importer = FbxSceneFile::Read(path, FbxSceneFile::Purpose::Skinned);
    const aiScene* scene    = importer->GetScene();
    if (scene == nullptr) {
        g_skinnedLastError = "LoadAnimation ReadFile: " + std::string(importer->GetErrorString());
        return false;
    }
    if (scene->mNumAnimations == 0) { g_skinnedLastError = "LoadAnimation: no animations"; return false; }
    unsigned added = 0;
    for (unsigned a = 0; a < scene->mNumAnimations; ++a) {
        Clip clip;
        if (!ExtractClip(scene->mAnimations[a], clip)) continue;
        clips_.push_back(std::move(clip));
        ++added;
    }
    if (added == 0) { g_skinnedLastError = "LoadAnimation: no channels mapped to joints"; return false; }
    return true;
}

void SkinnedMesh::UseRestCorrection()
{
    if (joints_.empty() || boneOffset_.empty() || boneNode_[0] < 0) return;
    std::vector<XMMATRIX> gRest;
    ComputeGlobalsRest(gRest);
    XMMATRIX pbind = boneOffset_[0] * gRest[boneNode_[0]];
    correction_ = XMMatrixInverse(nullptr, pbind);
}

void SkinnedMesh::ComputeGlobalsRest(std::vector<XMMATRIX>& g) const
{
    g.assign(joints_.size(), XMMatrixIdentity());
    for (size_t j = 0; j < joints_.size(); ++j) {
        const XMMATRIX& local = joints_[j].localStatic;
        g[j] = (joints_[j].parent < 0) ? local : local * g[joints_[j].parent];
    }
}

void SkinnedMesh::GetRawBounds(float* out) const
{
    float mn[3] = {1e9f, 1e9f, 1e9f}, mx[3] = {-1e9f, -1e9f, -1e9f};
    for (const Vertex& v : verts_) {
        if (v.px < mn[0]) mn[0] = v.px; if (v.px > mx[0]) mx[0] = v.px;
        if (v.py < mn[1]) mn[1] = v.py; if (v.py > mx[1]) mx[1] = v.py;
        if (v.pz < mn[2]) mn[2] = v.pz; if (v.pz > mx[2]) mx[2] = v.pz;
    }
    out[0] = mn[0]; out[1] = mn[1]; out[2] = mn[2];
    out[3] = mx[0]; out[4] = mx[1]; out[5] = mx[2];
}

void SkinnedMesh::SampleTrs(const NodeTrack& tr, double t, SkmTrs::Pose& out)
{
    // position
    out.pos = XMFLOAT3(0.0f, 0.0f, 0.0f);
    if (!tr.pos.empty()) {
        const VecKey& first = tr.pos[0];
        if (t <= first.t) out.pos = first.v;
        else {
            bool done = false;
            for (size_t i = 0; i + 1 < tr.pos.size() && !done; ++i) {
                if (t <= tr.pos[i + 1].t) {
                    double span = tr.pos[i + 1].t - tr.pos[i].t;
                    float u = (span > 1e-9) ? (float)((t - tr.pos[i].t) / span) : 0.0f;
                    if (u < 0.0f) u = 0.0f; if (u > 1.0f) u = 1.0f;
                    XMVECTOR a = XMVectorSet(tr.pos[i].v.x,   tr.pos[i].v.y,   tr.pos[i].v.z,   1.0f);
                    XMVECTOR b = XMVectorSet(tr.pos[i+1].v.x, tr.pos[i+1].v.y, tr.pos[i+1].v.z, 1.0f);
                    XMStoreFloat3(&out.pos, XMVectorLerp(a, b, u));
                    done = true;
                }
            }
            if (!done) out.pos = tr.pos.back().v;
        }
    }

    // scale
    out.scale = XMFLOAT3(1.0f, 1.0f, 1.0f);
    if (!tr.scale.empty()) {
        const VecKey& first = tr.scale[0];
        if (t <= first.t) out.scale = first.v;
        else {
            bool done = false;
            for (size_t i = 0; i + 1 < tr.scale.size() && !done; ++i) {
                if (t <= tr.scale[i + 1].t) {
                    double span = tr.scale[i + 1].t - tr.scale[i].t;
                    float u = (span > 1e-9) ? (float)((t - tr.scale[i].t) / span) : 0.0f;
                    if (u < 0.0f) u = 0.0f; if (u > 1.0f) u = 1.0f;
                    XMVECTOR a = XMVectorSet(tr.scale[i].v.x,   tr.scale[i].v.y,   tr.scale[i].v.z,   1.0f);
                    XMVECTOR b = XMVectorSet(tr.scale[i+1].v.x, tr.scale[i+1].v.y, tr.scale[i+1].v.z, 1.0f);
                    XMStoreFloat3(&out.scale, XMVectorLerp(a, b, u));
                    done = true;
                }
            }
            if (!done) out.scale = tr.scale.back().v;
        }
    }
    // FBX pivot/split nodes carry unused scale channels left at (0,0,0); treat
    // near-zero components as identity so the subtree does not collapse.
    if (std::fabs(out.scale.x) < 1e-4f) out.scale.x = 1.0f;
    if (std::fabs(out.scale.y) < 1e-4f) out.scale.y = 1.0f;
    if (std::fabs(out.scale.z) < 1e-4f) out.scale.z = 1.0f;

    // rotation
    out.rot = XMFLOAT4(0.0f, 0.0f, 0.0f, 1.0f);
    if (!tr.rot.empty()) {
        XMFLOAT4 q = tr.rot[0].q;
        if (t > tr.rot[0].t) {
            bool done = false;
            for (size_t i = 0; i + 1 < tr.rot.size() && !done; ++i) {
                if (t <= tr.rot[i + 1].t) {
                    double span = tr.rot[i + 1].t - tr.rot[i].t;
                    float u = (span > 1e-9) ? (float)((t - tr.rot[i].t) / span) : 0.0f;
                    if (u < 0.0f) u = 0.0f; if (u > 1.0f) u = 1.0f;
                    XMFLOAT4 aq = tr.rot[i].q, bq = tr.rot[i + 1].q;
                    XMVECTOR qa = XMLoadFloat4(&aq), qb = XMLoadFloat4(&bq);
                    XMVectorSetW(qa, 0.0f); XMVectorSetW(qb, 0.0f);
                    XMStoreFloat4(&q, XMQuaternionSlerp(qa, qb, u));
                    done = true;
                }
            }
            if (!done) q = tr.rot.back().q;
        }
        out.rot = q;
    }
}

XMMATRIX SkinnedMesh::SampleTrack(const NodeTrack& tr, double t)
{
    SkmTrs::Pose p;
    SampleTrs(tr, t, p);
    return XMMatrixScaling(p.scale.x, p.scale.y, p.scale.z) *
           XMMatrixRotationQuaternion(XMLoadFloat4(&p.rot)) *
           XMMatrixTranslation(p.pos.x, p.pos.y, p.pos.z);
}

void SkinnedMesh::ComputeGlobals(unsigned clipIdx, double t, std::vector<XMMATRIX>& g) const
{
    g.assign(joints_.size(), XMMatrixIdentity());
    if (joints_.empty() || clips_.empty()) return;
    if (clipIdx >= clips_.size()) clipIdx = 0;
    const Clip& clip = clips_[clipIdx];
    for (size_t j = 0; j < joints_.size(); ++j) {
        int ti = clip.nodeToTrack[j];
        XMMATRIX local = joints_[j].localStatic;
        if (ti >= 0) local = SampleTrack(clip.tracks[ti], t);
        g[j] = (joints_[j].parent < 0) ? local : local * g[joints_[j].parent];
    }
}

void SkinnedMesh::BuildPalette(unsigned clipIdx, double time, std::vector<XMFLOAT4X4>& out) const
{
    if (!hasSkeleton_) { out.clear(); return; }
    if (clipIdx >= clips_.size()) clipIdx = 0;
    std::vector<XMMATRIX> g;
    ComputeGlobals(clipIdx, time, g);
    out.resize(boneOffset_.size());
    for (size_t b = 0; b < boneOffset_.size(); ++b) {
        XMMATRIX pal = (boneNode_[b] >= 0) ? boneOffset_[b] * g[boneNode_[b]] * correction_ : XMMatrixIdentity();
        XMStoreFloat4x4(&out[b], pal);
    }
}

void SkinnedMesh::ComputeGlobalsBlend(unsigned clipA, double tA, unsigned clipB, double tB,
                                      float w, std::vector<XMMATRIX>& g, const PoseLayer* layer) const
{
    g.assign(joints_.size(), XMMatrixIdentity());
    if (joints_.empty() || clips_.empty()) return;
    if (clipA >= clips_.size()) clipA = 0;
    if (clipB >= clips_.size()) clipB = 0;
    if (layer && (layer->weight <= 0.0f || layer->clip >= clips_.size() || layer->mask.size() != joints_.size())) layer = nullptr;
    if (!layer && w <= 0.0f) { ComputeGlobals(clipA, tA, g); return; }
    if (!layer && w >= 1.0f) { ComputeGlobals(clipB, tB, g); return; }
    const Clip& ca = clips_[clipA];
    const Clip& cb = clips_[clipB];
    for (size_t j = 0; j < joints_.size(); ++j) {
        int ta = (j < ca.nodeToTrack.size()) ? ca.nodeToTrack[j] : -1;
        int tb = (j < cb.nodeToTrack.size()) ? cb.nodeToTrack[j] : -1;
        SkmTrs::Pose pa, pb;
        if (ta >= 0)      SampleTrs(ca.tracks[ta], tA, pa);
        else              DecomposeTrs(joints_[j].localStatic, pa);
        if (tb >= 0)      SampleTrs(cb.tracks[tb], tB, pb);
        else              DecomposeTrs(joints_[j].localStatic, pb);
        Pose p = LerpTrs(pa, pb, w);
        if (layer && layer->mask[j]) {
            // Rotation only: bone lengths stay those of the playing clip.
            const Clip& cl = clips_[layer->clip];
            int tl = (j < cl.nodeToTrack.size()) ? cl.nodeToTrack[j] : -1;
            if (tl >= 0) {
                SkmTrs::Pose pl;
                SampleTrs(cl.tracks[tl], layer->time, pl);
                p.rot = LerpTrs(p, pl, layer->weight).rot;
            }
        }
        XMMATRIX local = ComposeTrs(p);
        g[j] = (joints_[j].parent < 0) ? local : local * g[joints_[j].parent];
    }
}

void SkinnedMesh::BuildPaletteBlend(unsigned clipA, double tA, unsigned clipB, double tB,
                                    float w, std::vector<XMFLOAT4X4>& out, const PoseLayer* layer) const
{
    if (!hasSkeleton_) { out.clear(); return; }
    std::vector<XMMATRIX> g;
    ComputeGlobalsBlend(clipA, tA, clipB, tB, w, g, layer);
    out.resize(boneOffset_.size());
    for (size_t b = 0; b < boneOffset_.size(); ++b) {
        XMMATRIX pal = (boneNode_[b] >= 0) ? boneOffset_[b] * g[boneNode_[b]] * correction_ : XMMatrixIdentity();
        XMStoreFloat4x4(&out[b], pal);
    }
}

bool SkinnedMesh::BuildSubtreeMask(const std::vector<std::string>& roots, std::vector<unsigned char>& out) const
{
    out.assign(joints_.size(), 0);
    for (const std::string& name : roots) {
        auto it = jointNameToIndex_.find(name);
        if (it == jointNameToIndex_.end()) return false;
        out[it->second] = 1;
    }
    // parents always come before their children
    for (size_t j = 0; j < joints_.size(); ++j)
        if (joints_[j].parent >= 0 && out[joints_[j].parent]) out[j] = 1;
    return true;
}
