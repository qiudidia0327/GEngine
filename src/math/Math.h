#pragma once

// Lightweight math library: Vec2/3/4, Mat4 (column-major, OpenGL convention), Quat.
// Header-only for inlining; all functions deterministic.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>

namespace ge {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kTwoPi = 6.28318530717958647692f;
constexpr float kHalfPi = 1.57079632679489661923f;
constexpr float kDegToRad = kPi / 180.0f;
constexpr float kRadToDeg = 180.0f / kPi;
constexpr float kEpsilon = 1e-6f;

namespace math {
inline float Radians(float degrees) { return degrees * kDegToRad; }
inline float Degrees(float radians) { return radians * kRadToDeg; }
inline float Clamp(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
inline float Clamp01(float v) { return Clamp(v, 0.0f, 1.0f); }
inline float Lerp(float a, float b, float t) { return a + (b - a) * t; }
inline float LerpClamped(float a, float b, float t) { return Lerp(a, b, Clamp01(t)); }
inline float InverseLerp(float a, float b, float v) {
    return (std::fabs(b - a) < 1e-12f) ? 0.0f : (v - a) / (b - a);
}
inline float SmoothStep(float edge0, float edge1, float x) {
    const float t = Clamp01(InverseLerp(edge0, edge1, x));
    return t * t * (3.0f - 2.0f * t);
}
inline float SmoothDamp(float current, float target, float* velocity, float smoothTime, float dt) {
    if (dt <= 0.0f || smoothTime <= 1e-5f) return target;
    const float omega = 2.0f / smoothTime;
    const float x = omega * dt;
    const float expFactor = 1.0f / (1.0f + x + 0.48f * x * x + 0.235f * x * x * x);
    const float change = current - target;
    const float temp = (velocity != nullptr ? (*velocity + omega * change) * dt : omega * change * dt);
    if (velocity != nullptr) *velocity = (*velocity - omega * temp) * expFactor;
    return target + (change + temp) * expFactor;
}
inline bool NearlyEqual(float a, float b, float eps = kEpsilon) { return std::fabs(a - b) <= eps; }
inline float MoveTowards(float current, float target, float maxDelta) {
    const float diff = target - current;
    if (std::fabs(diff) <= maxDelta) return target;
    return current + (diff > 0.0f ? maxDelta : -maxDelta);
}
} // namespace math

struct Vec2 {
    float x = 0.0f;
    float y = 0.0f;

    constexpr Vec2() = default;
    constexpr Vec2(float x_, float y_) : x(x_), y(y_) {}

    Vec2 operator+(const Vec2& o) const { return {x + o.x, y + o.y}; }
    Vec2 operator-(const Vec2& o) const { return {x - o.x, y - o.y}; }
    Vec2 operator*(float s) const { return {x * s, y * s}; }
    Vec2 operator*(const Vec2& o) const { return {x * o.x, y * o.y}; }
    Vec2 operator/(float s) const { return {x / s, y / s}; }
    Vec2 operator-() const { return {-x, -y}; }
    Vec2& operator+=(const Vec2& o) { x += o.x; y += o.y; return *this; }
    Vec2& operator-=(const Vec2& o) { x -= o.x; y -= o.y; return *this; }
    Vec2& operator*=(float s) { x *= s; y *= s; return *this; }
    bool operator==(const Vec2& o) const { return x == o.x && y == o.y; }
    bool operator!=(const Vec2& o) const { return !(*this == o); }

    float LengthSquared() const { return x * x + y * y; }
    float Length() const { return std::sqrt(LengthSquared()); }
    Vec2 Normalized() const {
        const float len = Length();
        return len > kEpsilon ? Vec2{x / len, y / len} : Vec2{0.0f, 0.0f};
    }
    float Dot(const Vec2& o) const { return x * o.x + y * o.y; }
    float Distance(const Vec2& o) const { return (*this - o).Length(); }
};

inline Vec2 operator*(float s, const Vec2& v) { return v * s; }

struct Vec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;

    constexpr Vec3() = default;
    constexpr Vec3(float x_, float y_, float z_) : x(x_), y(y_), z(z_) {}

    Vec3 operator+(const Vec3& o) const { return {x + o.x, y + o.y, z + o.z}; }
    Vec3 operator-(const Vec3& o) const { return {x - o.x, y - o.y, z - o.z}; }
    Vec3 operator*(float s) const { return {x * s, y * s, z * s}; }
    Vec3 operator*(const Vec3& o) const { return {x * o.x, y * o.y, z * o.z}; }
    Vec3 operator/(float s) const { return {x / s, y / s, z / s}; }
    Vec3 operator-() const { return {-x, -y, -z}; }
    Vec3& operator+=(const Vec3& o) { x += o.x; y += o.y; z += o.z; return *this; }
    Vec3& operator-=(const Vec3& o) { x -= o.x; y -= o.y; z -= o.z; return *this; }
    Vec3& operator*=(float s) { x *= s; y *= s; z *= s; return *this; }
    bool operator==(const Vec3& o) const { return x == o.x && y == o.y && z == o.z; }
    bool operator!=(const Vec3& o) const { return !(*this == o); }

    float LengthSquared() const { return x * x + y * y + z * z; }
    float Length() const { return std::sqrt(LengthSquared()); }
    Vec3 Normalized() const {
        const float len = Length();
        return len > kEpsilon ? Vec3{x / len, y / len, z / len} : Vec3{0.0f, 0.0f, 0.0f};
    }
    float Dot(const Vec3& o) const { return x * o.x + y * o.y + z * o.z; }
    Vec3 Cross(const Vec3& o) const {
        return {y * o.z - z * o.y, z * o.x - x * o.z, x * o.y - y * o.x};
    }
    float Distance(const Vec3& o) const { return (*this - o).Length(); }
};

inline Vec3 operator*(float s, const Vec3& v) { return v * s; }

struct Vec4 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float w = 0.0f;

    constexpr Vec4() = default;
    constexpr Vec4(float x_, float y_, float z_, float w_) : x(x_), y(y_), z(z_), w(w_) {}
    constexpr Vec4(const Vec3& v, float w_) : x(v.x), y(v.y), z(v.z), w(w_) {}

    Vec4 operator+(const Vec4& o) const { return {x + o.x, y + o.y, z + o.z, w + o.w}; }
    Vec4 operator-(const Vec4& o) const { return {x - o.x, y - o.y, z - o.z, w - o.w}; }
    Vec4 operator*(float s) const { return {x * s, y * s, z * s, w * s}; }
    bool operator==(const Vec4& o) const { return x == o.x && y == o.y && z == o.z && w == o.w; }
    float LengthSquared() const { return x * x + y * y + z * z + w * w; }
    float Length() const { return std::sqrt(LengthSquared()); }
    Vec4 Normalized() const {
        const float len = Length();
        return len > kEpsilon ? Vec4{x / len, y / len, z / len, w / len} : Vec4{0, 0, 0, 0};
    }
};

// Column-major 4x4 matrix (OpenGL convention): element (row, col) at m[col * 4 + row].
// Transforms column vectors: v' = M * v.
struct Mat4 {
    float m[16];

    Mat4() { Identity(); }

    static Mat4 Identity() {
        Mat4 r;
        for (int i = 0; i < 16; ++i) r.m[i] = 0.0f;
        r.m[0] = r.m[5] = r.m[10] = r.m[15] = 1.0f;
        return r;
    }
    static Mat4 Zero() {
        Mat4 r;
        for (int i = 0; i < 16; ++i) r.m[i] = 0.0f;
        return r;
    }
    static Mat4 Translation(float x, float y, float z) {
        Mat4 r = Identity();
        r.m[12] = x;
        r.m[13] = y;
        r.m[14] = z;
        return r;
    }
    static Mat4 Translation(const Vec3& t) { return Translation(t.x, t.y, t.z); }
    static Mat4 Scale(float x, float y, float z) {
        Mat4 r = Identity();
        r.m[0] = x;
        r.m[5] = y;
        r.m[10] = z;
        return r;
    }
    static Mat4 Scale(const Vec3& s) { return Scale(s.x, s.y, s.z); }
    static Mat4 RotationX(float radians) {
        Mat4 r = Identity();
        const float c = std::cos(radians);
        const float s = std::sin(radians);
        r.m[5] = c;  r.m[9] = -s;
        r.m[6] = s;  r.m[10] = c;
        return r;
    }
    static Mat4 RotationY(float radians) {
        Mat4 r = Identity();
        const float c = std::cos(radians);
        const float s = std::sin(radians);
        r.m[0] = c;  r.m[8] = s;
        r.m[2] = -s; r.m[10] = c;
        return r;
    }
    static Mat4 RotationZ(float radians) {
        Mat4 r = Identity();
        const float c = std::cos(radians);
        const float s = std::sin(radians);
        r.m[0] = c;  r.m[4] = -s;
        r.m[1] = s;  r.m[5] = c;
        return r;
    }
    static Mat4 Perspective(float fovYRadians, float aspect, float nearZ, float farZ) {
        Mat4 r = Zero();
        const float f = 1.0f / std::tan(fovYRadians * 0.5f);
        r.m[0] = f / aspect;
        r.m[5] = f;
        r.m[10] = (farZ + nearZ) / (nearZ - farZ);
        r.m[11] = -1.0f;
        r.m[14] = (2.0f * farZ * nearZ) / (nearZ - farZ);
        return r;
    }
    static Mat4 Ortho(float left, float right, float bottom, float top, float nearZ, float farZ) {
        Mat4 r = Identity();
        r.m[0] = 2.0f / (right - left);
        r.m[5] = 2.0f / (top - bottom);
        r.m[10] = -2.0f / (farZ - nearZ);
        r.m[12] = -(right + left) / (right - left);
        r.m[13] = -(top + bottom) / (top - bottom);
        r.m[14] = -(farZ + nearZ) / (farZ - nearZ);
        return r;
    }
    static Mat4 LookAt(const Vec3& eye, const Vec3& target, const Vec3& up) {
        const Vec3 f = (target - eye).Normalized();
        const Vec3 s = f.Cross(up).Normalized();
        const Vec3 u = s.Cross(f);
        Mat4 r = Identity();
        r.m[0] = s.x;  r.m[4] = s.y;  r.m[8] = s.z;
        r.m[1] = u.x;  r.m[5] = u.y;  r.m[9] = u.z;
        r.m[2] = -f.x; r.m[6] = -f.y; r.m[10] = -f.z;
        r.m[12] = -s.Dot(eye);
        r.m[13] = -u.Dot(eye);
        r.m[14] = f.Dot(eye);
        return r;
    }

    float& At(int row, int col) { return m[col * 4 + row]; }
    float At(int row, int col) const { return m[col * 4 + row]; }

    Mat4 operator*(const Mat4& o) const {
        Mat4 r = Zero();
        for (int col = 0; col < 4; ++col) {
            for (int row = 0; row < 4; ++row) {
                float sum = 0.0f;
                for (int k = 0; k < 4; ++k) {
                    sum += At(row, k) * o.At(k, col);
                }
                r.At(row, col) = sum;
            }
        }
        return r;
    }

    Vec4 operator*(const Vec4& v) const {
        return {At(0, 0) * v.x + At(0, 1) * v.y + At(0, 2) * v.z + At(0, 3) * v.w,
                At(1, 0) * v.x + At(1, 1) * v.y + At(1, 2) * v.z + At(1, 3) * v.w,
                At(2, 0) * v.x + At(2, 1) * v.y + At(2, 2) * v.z + At(2, 3) * v.w,
                At(3, 0) * v.x + At(3, 1) * v.y + At(3, 2) * v.z + At(3, 3) * v.w};
    }
    Vec3 TransformPoint(const Vec3& p) const {
        const Vec4 r = (*this) * Vec4(p, 1.0f);
        return {r.x, r.y, r.z};
    }
    Vec3 TransformDirection(const Vec3& d) const {
        const Vec4 r = (*this) * Vec4(d, 0.0f);
        return {r.x, r.y, r.z};
    }

    Mat4 Transposed() const {
        Mat4 r;
        for (int row = 0; row < 4; ++row)
            for (int col = 0; col < 4; ++col) r.At(row, col) = At(col, row);
        return r;
    }

    float Determinant() const {
        const float* a = m; // column-major
        auto mm = [&](int r, int c) { return a[c * 4 + r]; };
        const float a00 = mm(0, 0), a01 = mm(0, 1), a02 = mm(0, 2), a03 = mm(0, 3);
        const float a10 = mm(1, 0), a11 = mm(1, 1), a12 = mm(1, 2), a13 = mm(1, 3);
        const float a20 = mm(2, 0), a21 = mm(2, 1), a22 = mm(2, 2), a23 = mm(2, 3);
        const float a30 = mm(3, 0), a31 = mm(3, 1), a32 = mm(3, 2), a33 = mm(3, 3);
        const float b00 = a00 * a11 - a01 * a10;
        const float b01 = a00 * a12 - a02 * a10;
        const float b02 = a00 * a13 - a03 * a10;
        const float b03 = a01 * a12 - a02 * a11;
        const float b04 = a01 * a13 - a03 * a11;
        const float b05 = a02 * a13 - a03 * a12;
        const float b06 = a20 * a31 - a21 * a30;
        const float b07 = a20 * a32 - a22 * a30;
        const float b08 = a20 * a33 - a23 * a30;
        const float b09 = a21 * a32 - a22 * a31;
        const float b10 = a21 * a33 - a23 * a31;
        const float b11 = a22 * a33 - a23 * a32;
        return b00 * b11 - b01 * b10 + b02 * b09 + b03 * b08 - b04 * b07 + b05 * b06;
    }

    bool Inverted(Mat4& out) const {
        const float* a = m;
        auto mm = [&](int r, int c) { return a[c * 4 + r]; };
        const float a00 = mm(0, 0), a01 = mm(0, 1), a02 = mm(0, 2), a03 = mm(0, 3);
        const float a10 = mm(1, 0), a11 = mm(1, 1), a12 = mm(1, 2), a13 = mm(1, 3);
        const float a20 = mm(2, 0), a21 = mm(2, 1), a22 = mm(2, 2), a23 = mm(2, 3);
        const float a30 = mm(3, 0), a31 = mm(3, 1), a32 = mm(3, 2), a33 = mm(3, 3);
        const float b00 = a00 * a11 - a01 * a10;
        const float b01 = a00 * a12 - a02 * a10;
        const float b02 = a00 * a13 - a03 * a10;
        const float b03 = a01 * a12 - a02 * a11;
        const float b04 = a01 * a13 - a03 * a11;
        const float b05 = a02 * a13 - a03 * a12;
        const float b06 = a20 * a31 - a21 * a30;
        const float b07 = a20 * a32 - a22 * a30;
        const float b08 = a20 * a33 - a23 * a30;
        const float b09 = a21 * a32 - a22 * a31;
        const float b10 = a21 * a33 - a23 * a31;
        const float b11 = a22 * a33 - a23 * a32;
        const float det = b00 * b11 - b01 * b10 + b02 * b09 + b03 * b08 - b04 * b07 + b05 * b06;
        if (std::fabs(det) < 1e-12f) return false;
        const float invDet = 1.0f / det;

        auto set = [&](int r, int c, float v) { out.m[c * 4 + r] = v * invDet; };
        set(0, 0, a11 * b11 - a12 * b10 + a13 * b09);
        set(0, 1, a02 * b10 - a01 * b11 - a03 * b09);
        set(0, 2, a31 * b05 - a32 * b04 + a33 * b03);
        set(0, 3, a22 * b04 - a21 * b05 - a23 * b03);
        set(1, 0, a12 * b08 - a10 * b11 - a13 * b07);
        set(1, 1, a00 * b11 - a02 * b08 + a03 * b07);
        set(1, 2, a32 * b02 - a30 * b05 - a33 * b01);
        set(1, 3, a20 * b05 - a22 * b02 + a23 * b01);
        set(2, 0, a10 * b10 - a11 * b08 + a13 * b06);
        set(2, 1, a01 * b08 - a00 * b10 - a03 * b06);
        set(2, 2, a30 * b04 - a31 * b02 + a33 * b00);
        set(2, 3, a21 * b02 - a20 * b04 - a23 * b00);
        set(3, 0, a11 * b07 - a10 * b09 - a12 * b06);
        set(3, 1, a00 * b09 - a01 * b07 + a02 * b06);
        set(3, 2, a31 * b01 - a30 * b03 - a32 * b00);
        set(3, 3, a20 * b03 - a21 * b01 + a22 * b00);
        return true;
    }

    Mat4 Inverse() const {
        Mat4 r = Identity();
        Inverted(r);
        return r;
    }
};

// Unit quaternion (w, x, y, z).
struct Quat {
    float w = 1.0f;
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;

    constexpr Quat() = default;
    constexpr Quat(float w_, float x_, float y_, float z_) : w(w_), x(x_), y(y_), z(z_) {}

    static Quat Identity() { return Quat(1.0f, 0.0f, 0.0f, 0.0f); }
    static Quat FromAxisAngle(const Vec3& axis, float radians) {
        const Vec3 n = axis.Normalized();
        const float half = radians * 0.5f;
        const float s = std::sin(half);
        return Quat(std::cos(half), n.x * s, n.y * s, n.z * s);
    }
    static Quat FromEulerXYZ(float rx, float ry, float rz) {
        // Roll (Z) then pitch (X) then yaw (Y) applied as qY * qX * qZ (matches Transform rotation order).
        const Quat qx = FromAxisAngle({1, 0, 0}, rx);
        const Quat qy = FromAxisAngle({0, 1, 0}, ry);
        const Quat qz = FromAxisAngle({0, 0, 1}, rz);
        return qy * qx * qz;
    }

    Quat operator*(const Quat& o) const {
        return Quat(w * o.w - x * o.x - y * o.y - z * o.z,
                    w * o.x + x * o.w + y * o.z - z * o.y,
                    w * o.y - x * o.z + y * o.w + z * o.x,
                    w * o.z + x * o.y - y * o.x + z * o.w);
    }

    float LengthSquared() const { return w * w + x * x + y * y + z * z; }
    float Length() const { return std::sqrt(LengthSquared()); }
    Quat Normalized() const {
        const float len = Length();
        if (len < 1e-8f) return Identity();
        const float inv = 1.0f / len;
        return Quat(w * inv, x * inv, y * inv, z * inv);
    }
    Quat Conjugate() const { return Quat(w, -x, -y, -z); }
    Quat Inverse() const { return Conjugate().Normalized(); }
    float Dot(const Quat& o) const { return w * o.w + x * o.x + y * o.y + z * o.z; }

    Vec3 Rotate(const Vec3& v) const {
        const Quat qv(0.0f, v.x, v.y, v.z);
        const Quat r = (*this) * qv * Conjugate();
        return {r.x, r.y, r.z};
    }

    Mat4 ToMat4() const {
        const Quat n = Normalized();
        Mat4 r = Mat4::Identity();
        const float xx = n.x * n.x, yy = n.y * n.y, zz = n.z * n.z;
        const float xy = n.x * n.y, xz = n.x * n.z, yz = n.y * n.z;
        const float wx = n.w * n.x, wy = n.w * n.y, wz = n.w * n.z;
        r.At(0, 0) = 1.0f - 2.0f * (yy + zz);
        r.At(0, 1) = 2.0f * (xy - wz);
        r.At(0, 2) = 2.0f * (xz + wy);
        r.At(1, 0) = 2.0f * (xy + wz);
        r.At(1, 1) = 1.0f - 2.0f * (xx + zz);
        r.At(1, 2) = 2.0f * (yz - wx);
        r.At(2, 0) = 2.0f * (xz - wy);
        r.At(2, 1) = 2.0f * (yz + wx);
        r.At(2, 2) = 1.0f - 2.0f * (xx + yy);
        return r;
    }

    static Quat Slerp(const Quat& a, const Quat& bIn, float t) {
        Quat b = bIn;
        float cosTheta = a.Dot(b);
        if (cosTheta < 0.0f) {
            b = Quat(-b.w, -b.x, -b.y, -b.z);
            cosTheta = -cosTheta;
        }
        if (cosTheta > 0.9995f) {
            return Quat(a.w + (b.w - a.w) * t, a.x + (b.x - a.x) * t,
                        a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t)
                .Normalized();
        }
        const float theta = std::acos(std::min(cosTheta, 1.0f));
        const float sinTheta = std::sin(theta);
        const float wa = std::sin((1.0f - t) * theta) / sinTheta;
        const float wb = std::sin(t * theta) / sinTheta;
        return Quat(a.w * wa + b.w * wb, a.x * wa + b.x * wb, a.y * wa + b.y * wb,
                    a.z * wa + b.z * wb)
            .Normalized();
    }
};

} // namespace ge
