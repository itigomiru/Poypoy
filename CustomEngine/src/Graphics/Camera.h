// Camera.h : 透視・正射影カメラ (ビュー/プロジェクション行列の生成)
#pragma once

#include "Core/Types.h"
#include "Core/Math.h"

class Camera {
public:
    enum class ProjectionMode { Perspective, Orthographic };

    Camera();

    void UpdateAspect(u32 width, u32 height);
    void SetPerspective(f32 fovYRadians, f32 nearZ, f32 farZ);
    void SetOrthographic(f32 halfWidth, f32 halfHeight, f32 nearZ, f32 farZ);

    void SetPosition(const Math::Float3& pos) { position_ = pos; }
    void SetTarget(const Math::Float3& target) { target_ = target; }
    void SetUp(const Math::Float3& up) { up_ = up; }

    const Math::Float3& Position() const { return position_; }

    Math::Float4x4 View() const;
    Math::Float4x4 Projection() const;
    Math::Float4x4 ViewProjection() const;

private:
    Math::Float3 position_ = { 0.0f, 0.0f, -3.0f };
    Math::Float3 target_   = { 0.0f, 0.0f,  0.0f };
    Math::Float3 up_       = { 0.0f, 1.0f,  0.0f };

    ProjectionMode mode_ = ProjectionMode::Perspective;
    f32 fovYRadians_ = 0.0f;
    f32 aspect_      = 1.0f;
    f32 nearZ_       = 0.1f;
    f32 farZ_        = 1000.0f;
    f32 orthoHalfWidth_  = 1.0f;
    f32 orthoHalfHeight_ = 1.0f;
};
