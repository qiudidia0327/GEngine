#pragma once

// Pure math helpers shared by the 3D viewport gizmo (and covered by unit tests).
#include "math/Math.h"

#include <algorithm>
#include <cmath>

namespace ge::editor {

// Ring basis (u, v) for rotating around `axis`; u x v == axis so positive angles are right-handed.
inline void RingBasis(int axis, Vec3& u, Vec3& v) {
    if (axis == 0) { u = Vec3{0, 1, 0}; v = Vec3{0, 0, 1}; }
    else if (axis == 1) { u = Vec3{0, 0, 1}; v = Vec3{1, 0, 0}; }
    else { u = Vec3{1, 0, 0}; v = Vec3{0, 1, 0}; }
}

// Inverse of Quat::FromEulerXYZ (Y * X * Z order). Returns degrees.
inline Vec3 QuatToEulerDegYXZ(const Quat& qIn) {
    const Mat4 m = qIn.Normalized().ToMat4();
    const float m00 = m.At(0, 0), m02 = m.At(0, 2);
    const float m10 = m.At(1, 0), m11 = m.At(1, 1), m12 = m.At(1, 2);
    const float m20 = m.At(2, 0), m22 = m.At(2, 2);
    const float sinX = std::clamp(-m12, -1.0f, 1.0f);
    const float rx = std::asin(sinX);
    float ry = 0.0f, rz = 0.0f;
    if (std::fabs(m12) < 0.9995f) {
        ry = std::atan2(m02, m22);
        rz = std::atan2(m10, m11);
    } else {
        // Gimbal lock: fold roll into yaw and keep roll at zero.
        ry = std::atan2(-m20, m00);
        rz = 0.0f;
    }
    return Vec3{math::Degrees(rx), math::Degrees(ry), math::Degrees(rz)};
}

inline float WrapAnglePi(float a) {
    while (a > 3.14159265f) a -= 6.2831853f;
    while (a < -3.14159265f) a += 6.2831853f;
    return a;
}

} // namespace ge::editor