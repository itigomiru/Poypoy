// Math.h : DirectX 左手系・行ベクトル (v * M) 用の最小限の数学ライブラリ
// 座標系: +X 右, +Y 上, +Z 奥 (左手系) / 行列は行優先 / 変換は vector * matrix
#pragma once

#include <cmath>
#include "Core/Types.h"

namespace Math {

    struct Float3;
    struct Float2;
    struct Float4;
    struct Float4x4;

    // ------------------------------------------------------------------- Float2
    struct Float2 {
        f32 x = 0.0f;
        f32 y = 0.0f;
        Float2() = default;
        Float2(f32 x_, f32 y_) : x(x_), y(y_) {}
    };


    // ------------------------------------------------------------------- Float3
    struct Float3 {
        f32 x = 0.0f;
        f32 y = 0.0f;
        f32 z = 0.0f;

        Float3() = default;
        Float3(f32 x_, f32 y_, f32 z_) : x(x_), y(y_), z(z_) {}

        Float3 operator+(const Float3& r) const { return { x + r.x, y + r.y, z + r.z }; }
        Float3 operator-(const Float3& r) const { return { x - r.x, y - r.y, z - r.z }; }
        Float3 operator*(f32 s) const { return { x * s, y * s, z * s }; }
        Float3 operator-() const { return { -x, -y, -z }; }

        static f32 Dot(const Float3& a, const Float3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
        static Float3 Cross(const Float3& a, const Float3& b) {
            return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x };
        }
        static f32 Length(const Float3& v) { return std::sqrt(Dot(v, v)); }
        static Float3 Normalize(const Float3& v) {
            const f32 len = Length(v);
            return (len > 0.0f) ? Float3{ v.x / len, v.y / len, v.z / len } : Float3{ 0, 0, 0 };
        }
    };

    inline Float3 operator*(f32 s, const Float3& v) { return v * s; }

    // ------------------------------------------------------------------- Float4
    struct Float4 {
        f32 x = 0.0f;
        f32 y = 0.0f;
        f32 z = 0.0f;
        f32 w = 0.0f;

        Float4() = default;
        Float4(f32 x_, f32 y_, f32 z_, f32 w_) : x(x_), y(y_), z(z_), w(w_) {}
    };

    // ------------------------------------------------------------------ Float4x4
    struct Float4x4 {
        // m[row][col]
        f32 m[4][4] = {
            { 1, 0, 0, 0 },
            { 0, 1, 0, 0 },
            { 0, 0, 1, 0 },
            { 0, 0, 0, 1 },
        };

        static Float4x4 Identity() { return {}; }

        // 行優先・行ベクトル前提の行列積 C = A * B
        static Float4x4 Multiply(const Float4x4& a, const Float4x4& b) {
            Float4x4 c{};
            for (s32 i = 0; i < 4; ++i) {
                for (s32 j = 0; j < 4; ++j) {
                    f32 sum = 0.0f;
                    for (s32 k = 0; k < 4; ++k) sum += a.m[i][k] * b.m[k][j];
                    c.m[i][j] = sum;
                }
            }
            return c;
        }

        static Float4x4 Translation(const Float3& t) {
            Float4x4 r{};
            r.m[3][0] = t.x; r.m[3][1] = t.y; r.m[3][2] = t.z;
            return r;
        }

        // Y 軸まわりの回転 (ラジアン)
        static Float4x4 RotationY(f32 angle) {
            const f32 c = std::cos(angle);
            const f32 s = std::sin(angle);
            Float4x4 r{};
            r.m[0][0] =  c;   r.m[0][2] = -s;
            r.m[2][0] =  s;   r.m[2][2] =  c;
            return r;
        }

        // 左手系 look-at (eye から target を見る)
        static Float4x4 LookAtLH(const Float3& eye, const Float3& target, const Float3& up) {
            const Float3 f = Float3::Normalize(target - eye);
            const Float3 r = Float3::Normalize(Float3::Cross(up, f));
            const Float3 u = Float3::Cross(f, r);

            Float4x4 v{};
            v.m[0][0] = r.x; v.m[0][1] = u.x; v.m[0][2] = f.x; v.m[0][3] = 0.0f;
            v.m[1][0] = r.y; v.m[1][1] = u.y; v.m[1][2] = f.y; v.m[1][3] = 0.0f;
            v.m[2][0] = r.z; v.m[2][1] = u.z; v.m[2][2] = f.z; v.m[2][3] = 0.0f;
            v.m[3][0] = -Float3::Dot(r, eye);
            v.m[3][1] = -Float3::Dot(u, eye);
            v.m[3][2] = -Float3::Dot(f, eye);
            v.m[3][3] = 1.0f;
            return v;
        }

        // 左手系透視投影 (fovY はラジアン) / 深度は 0..1
        static Float4x4 PerspectiveLH(f32 fovY, f32 aspect, f32 nearZ, f32 farZ) {
            const f32 focal = 1.0f / std::tan(fovY * 0.5f);
            const f32 a = farZ / (farZ - nearZ);
            const f32 b = -(farZ * nearZ) / (farZ - nearZ);

            Float4x4 p{};
            p.m[0][0] = focal / aspect;
            p.m[1][1] = focal;
            p.m[2][2] = a;      p.m[2][3] = 1.0f;
            p.m[3][2] = b;      p.m[3][3] = 0.0f;
            return p;
        }

        // 左手系正射影投影 / 深度は 0..1
        static Float4x4 OrthographicLH(f32 left, f32 right, f32 bottom, f32 top, f32 nearZ, f32 farZ) {
            Float4x4 p{};
            p.m[0][0] = 2.0f / (right - left);
            p.m[1][1] = 2.0f / (top - bottom);
            p.m[2][2] = 1.0f / (farZ - nearZ);
            p.m[3][0] = -(right + left) / (right - left);
            p.m[3][1] = -(top + bottom) / (top - bottom);
            p.m[3][2] = -nearZ / (farZ - nearZ);
            p.m[3][3] = 1.0f;
            return p;
        }

        static Float4x4 Scale(const Float3& s) {
            Float4x4 r{};
            r.m[0][0] = s.x; r.m[1][1] = s.y; r.m[2][2] = s.z;
            return r;
        }

        // X 軸まわりの回転 (左手系・行ベクトル・ラジアン)
        static Float4x4 RotationX(f32 angle) {
            const f32 c = std::cos(angle);
            const f32 s = std::sin(angle);
            Float4x4 r{};
            r.m[1][1] =  c;   r.m[1][2] =  s;
            r.m[2][1] = -s;   r.m[2][2] =  c;
            return r;
        }

        // Z 軸まわりの回転 (左手系・行ベクトル・ラジアン)
        static Float4x4 RotationZ(f32 angle) {
            const f32 c = std::cos(angle);
            const f32 s = std::sin(angle);
            Float4x4 r{};
            r.m[0][0] = c;    r.m[0][1] = s;
            r.m[1][0] = -s;   r.m[1][1] = c;
            return r;
        }

        // 3x3 部分の逆行列の転置 (法線変換用)。正則でない場合は 3x3 部分の転置で代替。
        static Float4x4 InverseTranspose3x3(const Float4x4& m) {
            const Float4x4& a = m;
            const f32 m00 = a.m[0][0], m01 = a.m[0][1], m02 = a.m[0][2];
            const f32 m10 = a.m[1][0], m11 = a.m[1][1], m12 = a.m[1][2];
            const f32 m20 = a.m[2][0], m21 = a.m[2][1], m22 = a.m[2][2];
            const f32 c00 = m11 * m22 - m12 * m21;
            const f32 c10 = m01 * m22 - m02 * m21;
            const f32 c20 = m01 * m12 - m02 * m11;
            const f32 det = m00 * c00 - m10 * c10 + m20 * c20;
            Float4x4 r{};
            if (std::fabs(det) < 1e-6f) {
                // 退化: 転置のみ(近似)。正確な法線は非一様スケール時に要精査(Phase 7)
                r.m[0][0] = m00; r.m[0][1] = m10; r.m[0][2] = m20;
                r.m[1][0] = m01; r.m[1][1] = m11; r.m[1][2] = m21;
                r.m[2][0] = m02; r.m[2][1] = m12; r.m[2][2] = m22;
                return r;
            }
            const f32 inv = 1.0f / det;
            // inverse(3x3)の転置を m[row][col] に展開
            r.m[0][0] = c00 * inv;
            r.m[0][1] = (m12 * m20 - m10 * m22) * inv;
            r.m[0][2] = (m10 * m21 - m11 * m20) * inv;
            r.m[1][0] = c10 * inv;
            r.m[1][1] = (m00 * m22 - m02 * m20) * inv;
            r.m[1][2] = (m02 * m20 - m00 * m21) * inv;
            r.m[2][0] = c20 * inv;
            r.m[2][1] = (m02 * m10 - m00 * m12) * inv;
            r.m[2][2] = (m00 * m11 - m01 * m10) * inv;
            return r;
        }
    };

    // 点(4成分 w=1)を行列で変換 (行ベクトル前提: v * M)
    inline Float3 TransformPoint(const Float4x4& m, const Float3& p) {
        return {
            p.x * m.m[0][0] + p.y * m.m[1][0] + p.z * m.m[2][0] + m.m[3][0],
            p.x * m.m[0][1] + p.y * m.m[1][1] + p.z * m.m[2][1] + m.m[3][1],
            p.x * m.m[0][2] + p.y * m.m[1][2] + p.z * m.m[2][2] + m.m[3][2],
        };
    }

    // 方向ベクトル(w=0, 平行移動を除外)を行列の 3x3 部分で変換
    inline Float3 TransformVector(const Float4x4& m, const Float3& v) {
        return {
            v.x * m.m[0][0] + v.y * m.m[1][0] + v.z * m.m[2][0],
            v.x * m.m[0][1] + v.y * m.m[1][1] + v.z * m.m[2][1],
            v.x * m.m[0][2] + v.y * m.m[1][2] + v.z * m.m[2][2],
        };
    }

} // namespace Math
