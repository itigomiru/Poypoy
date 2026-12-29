#pragma once
//---------------------------------------------------------------------------
//! @file   SkinnedMesh.h
//! @brief  Skinned mesh + skeleton asset for the Stage4 DX11 path (extracted
//!         from --dx11-skin-probe, generalized for reuse).
//!
//! Owns CPU-side skinning source data ONLY (vertices with top-4 bone influences,
//! flattened joint hierarchy, copied animation keys, bone offsets, fit matrix).
//! All Assimp data is copied into plain structs on load, so no assimp pointer
//! escapes this class and playback never touches the importer.
//!
//! Palette convention (unchanged from the validated skin probe):
//!   palette[b] = boneOffset[b] * globalJointWorld[b] * correction
//! where correction = inverse(boneOffset[0] * globalJointWorld(clip0, t=0)) so
//! the bind pose normalizes to identity in raw vertex space. CPU applies
//! v * palette * fit * model * view * proj (row-vector; fit applies AFTER the
//! palette - order must not change).
//---------------------------------------------------------------------------
#include <DirectXMath.h>
#include <vector>
#include <string>
#include <cstdint>
#include <unordered_map>

//! E4-C-D: TRS pose (translation/rotation/scale) used for cross-fade
//! sampling; shared between the private sampler and the cpp helpers.
namespace SkmTrs {
    struct Pose {
        DirectX::XMFLOAT3 pos;
        DirectX::XMFLOAT4 rot;
        DirectX::XMFLOAT3 scale;
    };
}

//! A fixed pose of one clip laid over some joints (e.g. arms) of the playing pose.
struct PoseLayer {
    unsigned clip   = 0;
    double   time   = 0.0;
    float    weight = 0.0f;                // 0 = playing pose, 1 = layer pose
    std::vector<unsigned char> mask;       // per joint, nonzero = affected
};

class SkinnedMesh {
public:
    static const int MAX_BONES = 72;

    struct Vertex {
        float px, py, pz;
        float nx, ny, nz;
        unsigned char boneIdx[4];
        float boneWeight[4];
        float u, v;    // E4-C: UV channel 0 (0,0 when the mesh has none)
    };

    SkinnedMesh() = default;

    //! Load an FBX; uses the first mesh with bones. Returns false + LastError.
    bool Load(const char* path);

    unsigned VertexCount() const { return (unsigned)verts_.size(); }
    unsigned IndexCount()  const { return (unsigned)inds_.size(); }
    unsigned BoneCount()   const { return (unsigned)boneOffset_.size(); }
    unsigned NumClips()    const { return (unsigned)clips_.size(); }
    double   ClipDuration(unsigned i) const { return (i < clips_.size()) ? clips_[i].duration : 0.0; }
    const std::vector<Vertex>& Vertices() const { return verts_; }
    const std::vector<uint32_t>& Indices() const { return inds_; }
    //! Center+uniform-scale normalization (raw AABB -> ~2 units), row-vector.
    const DirectX::XMMATRIX& Fit() const { return fit_; }

    //------------------------------------------------------------------------
    // E4-B additions (additive only; default Load behavior unchanged):
    // external animation clips are loaded from SEPARATE .fbx files (the same
    // anim assets the MV1 game path uses) and matched to this mesh's joints
    // BY NODE NAME. No index-order guessing.

    //! Animation clip name as stored by assimp ("" when out of range).
    const std::string& ClipName(unsigned i) const;

    //! Append one FBX file's animations as clips, mapping each animation
    //! channel to a joint in the already-loaded joint tree by NAME.
    //! Channels that match no joint are counted (LastUnmappedChannels) and
    //! reported; nothing is guessed. Meshes in the file are ignored.
    bool LoadAnimation(const char* path);

    //! Re-derive the bind correction from the STATIC rest pose (joints_ only,
    //! no animation) instead of clip0@t0. Used by the game path so palettes
    //! are MV1-equivalent (bind space = raw vertex space). Not called by the
    //! legacy probe flow, which keeps the validated clip0-based correction.
    void UseRestCorrection();

    //! Bones whose assimp name matched no node (0 = fully mapped).
    unsigned BoneNodeMissing() const { return boneNodeMissing_; }
    //! Animation channels of the most recent LoadAnimation with no joint.
    unsigned LastUnmappedChannels() const { return lastUnmappedChannels_; }
    //! Up to 8 sample names for those channels (diagnostics; empty if none).
    const std::string& LastUnmappedNameSample() const { return lastUnmappedNames_; }

    //! Build the bone palette for clip/time (BoneCount() XMFLOAT4X4 entries).
    void BuildPalette(unsigned clipIdx, double time, std::vector<DirectX::XMFLOAT4X4>& out) const;

    //! E4-C-D: cross-fade palette. Joint TRS is blended between clipA@tA and
    //! clipB@tB (w=0 -> A, w=1 -> B; shortest-path rot slerp) BEFORE the
    //! hierarchy/palette is built, so one blended pose drives one palette.
    void BuildPaletteBlend(unsigned clipA, double tA, unsigned clipB, double tB,
                           float w, std::vector<DirectX::XMFLOAT4X4>& out,
                           const PoseLayer* layer = nullptr) const;

    //! Per-joint mask: 1 for the named joints and everything below them.
    //! False when a name matches no joint.
    bool BuildSubtreeMask(const std::vector<std::string>& roots, std::vector<unsigned char>& out) const;

    //! Raw (pre-skin) bounding box: [minx,miny,minz,maxx,maxy,maxz].
    void GetRawBounds(float* out) const;

    static const std::string& LastError();

private:
    struct VecKey  { double t; DirectX::XMFLOAT3 v; };
    struct QuatKey { double t; DirectX::XMFLOAT4 q; };
    struct NodeTrack { std::vector<VecKey> pos, scale; std::vector<QuatKey> rot; };
    struct Clip {
        std::string name;              // assimp animation name (diagnostics only)
        double duration = 0.0;
        std::vector<NodeTrack> tracks;
        std::vector<int> nodeToTrack;   // joint index -> track index, -1 = use static local
    };
    struct Joint { int parent; DirectX::XMMATRIX localStatic; };

    void ComputeGlobals(unsigned clipIdx, double t, std::vector<DirectX::XMMATRIX>& g) const;
    static DirectX::XMMATRIX SampleTrack(const NodeTrack& tr, double t);
    //! E4-C-D: sample one track as TRS (basis of both matrix and blend paths).
    static void SampleTrs(const NodeTrack& tr, double t, SkmTrs::Pose& out);
    //! E4-C-D: hierarchy globals from a TRS-blended local pose per joint.
    void ComputeGlobalsBlend(unsigned clipA, double tA, unsigned clipB, double tB,
                             float w, std::vector<DirectX::XMMATRIX>& g, const PoseLayer* layer) const;
    //! Copy one aiAnimation into a Clip against the current joint tree.
    bool ExtractClip(const struct aiAnimation* an, Clip& out);
    //! Rest-pose globals from static joint transforms only.
    void ComputeGlobalsRest(std::vector<DirectX::XMMATRIX>& g) const;

    std::vector<Vertex>    verts_;
    std::vector<uint32_t>  inds_;
    std::vector<Joint>     joints_;
    std::vector<Clip>      clips_;
    std::vector<DirectX::XMMATRIX> boneOffset_;
    std::vector<int>       boneNode_;     // bone -> joint index (-1 = none)
    std::unordered_map<std::string, int> jointNameToIndex_;    // E4-B
    unsigned               boneNodeMissing_     = 0;    // E4-B diagnostics
    unsigned               lastUnmappedChannels_ = 0;   // E4-B diagnostics
    std::string            lastUnmappedNames_;           // E4-B diagnostics
    DirectX::XMMATRIX      correction_ = DirectX::XMMatrixIdentity();
    DirectX::XMMATRIX      fit_ = DirectX::XMMatrixIdentity();
    bool                   hasSkeleton_ = false;
};
