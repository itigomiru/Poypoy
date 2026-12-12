// Camera.cpp : カメラ行列生成の実装
#include "Graphics/Camera.h"

#include "Core/Config.h"

namespace {
    constexpr f32 kPi = 3.14159265358979323846f;
    inline f32 ToRadians(f32 deg) { return deg * (kPi / 180.0f); }
}

Camera::Camera() {
    SetPerspective(ToRadians(Config::kDefaultFovYDeg), Config::kDefaultNear, Config::kDefaultFar);
}

void Camera::UpdateAspect(u32 width, u32 height) {
    if (height > 0) aspect_ = static_cast<f32>(width) / static_cast<f32>(height);
}

void Camera::SetPerspective(f32 fovYRadians, f32 nearZ, f32 farZ) {
    mode_   = ProjectionMode::Perspective;
    fovYRadians_  = fovYRadians;
    nearZ_        = nearZ;
    farZ_         = farZ;
}

void Camera::SetOrthographic(f32 halfWidth, f32 halfHeight, f32 nearZ, f32 farZ) {
    mode_       = ProjectionMode::Orthographic;
    orthoHalfWidth_   = halfWidth;
    orthoHalfHeight_  = halfHeight;
    nearZ_            = nearZ;
    farZ_             = farZ;
}

Math::Float4x4 Camera::View() const {
    return Math::Float4x4::LookAtLH(position_, target_, up_);
}

Math::Float4x4 Camera::Projection() const {
    if (mode_ == ProjectionMode::Orthographic) {
        return Math::Float4x4::OrthographicLH(
            -orthoHalfWidth_, orthoHalfWidth_, -orthoHalfHeight_, orthoHalfHeight_, nearZ_, farZ_);
    }
    return Math::Float4x4::PerspectiveLH(fovYRadians_, aspect_, nearZ_, farZ_);
}

Math::Float4x4 Camera::ViewProjection() const {
    return Math::Float4x4::Multiply(View(), Projection());
}
