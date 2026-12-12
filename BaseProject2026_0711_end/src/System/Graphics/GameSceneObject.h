#pragma once
//---------------------------------------------------------------------------
//! @file   GameSceneObject.h
//! @brief  Per-object scene state for the Stage4 render seam (Stage 4 step 2).
//!         One entry per rendered object: model reference (GameRender mesh
//!         handle), color and an independent Position/Rotation/Scale transform.
//!         Row-vector convention is kept (same as DirectXMath and the engine
//!         matrix type: basis vectors on rows 1-3, translate on row 4,
//!         mul(v, M)); the engine ComponentTransform matrix layout is
//!         byte-identical to XMFLOAT4X4, so a GetWorldMatrix() result from a
//!         game object can drive this layer directly once game objects own
//!         their scene entries. Matrix packing (cbuffer transpose, view/proj
//!         combination) stays inside GameRender and is never duplicated here.
//---------------------------------------------------------------------------
#include <DirectXMath.h>
#include <cstdint>

class AnimationController;   // skinned playback (see AnimationController.h)

//! Transform components in the engine row-vector convention.
//! Rotation is Euler X->Y->Z in DEGREES (engine DecomposeMatrixToComponents
//! style); matrix order is Scale * Rotation * Translation (scale first).
struct SceneTransform {
    DirectX::XMFLOAT3 position{0.0f, 0.0f, 0.0f};
    DirectX::XMFLOAT3 rotation{0.0f, 0.0f, 0.0f};    // degrees
    DirectX::XMFLOAT3 scale{1.0f, 1.0f, 1.0f};

    //! @brief Build the local-to-world matrix (row-vector S*R*T).
    //! @return model transform matrix (fit not applied yet)
    DirectX::XMMATRIX BuildMatrix() const
    {
        using namespace DirectX;
        XMMATRIX m = XMMatrixScaling(scale.x, scale.y, scale.z);
        m = XMMatrixMultiply(m, XMMatrixRotationX(XMConvertToRadians(rotation.x)));
        m = XMMatrixMultiply(m, XMMatrixRotationY(XMConvertToRadians(rotation.y)));
        m = XMMatrixMultiply(m, XMMatrixRotationZ(XMConvertToRadians(rotation.z)));
        m = XMMatrixMultiply(m, XMMatrixTranslation(position.x, position.y, position.z));
        return m;
    }
};

//! What kind of drawable the entry is (Stage4 step 3).
enum class EObjectKind : unsigned char {
    Static  = 0,   // rigid mesh via GameRender (fit*S*R*T)
    Skinned = 1,   // CPU-skinned mesh via SkinnedRenderer (palette + anim)
};

//! One drawable object: which mesh, how it is colored, and where it is.
struct GameSceneObject {
    EObjectKind  kind       = EObjectKind::Static;
    unsigned       meshHandle = 0;                 // GameRender handle (>=1); 0 skips
    unsigned       skinHandle = 0;                 // SkinnedRenderer handle (>=1, kind==Skinned)
    const AnimationController* anim = nullptr;     // playback state for kind==Skinned
    bool           visible    = true;
    SceneTransform transform;
    DirectX::XMFLOAT4 color{1.0f, 1.0f, 1.0f, 1.0f};
    DirectX::XMMATRIX fit = DirectX::XMMatrixIdentity();    // model-space normalization, applied first

    //! @brief Final model matrix fed to GameRender::Draw.
    //! @return fit * (Scale * Rotation * Translation), row-vector
    DirectX::XMMATRIX WorldMatrix() const
    {
        return XMMatrixMultiply(fit, transform.BuildMatrix());
    }

    //! @brief Visual center position (fit centers the mesh on the origin, so
    //!        the transform position IS the visual center in world space).
    //! @return world position of the object center
    DirectX::XMFLOAT3 WorldPosition() const { return transform.position; }
};
