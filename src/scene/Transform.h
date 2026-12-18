#pragma once

#include "math/Math.h"

namespace ge {

// Local transform of a node. Rotation is stored as Euler angles in degrees,
// applied in Y * X * Z quaternion order (yaw, pitch, roll).
struct Transform {
    Vec3 position{0.0f, 0.0f, 0.0f};
    Vec3 rotationEuler{0.0f, 0.0f, 0.0f}; // degrees
    Vec3 scale{1.0f, 1.0f, 1.0f};

    Mat4 LocalMatrix() const {
        const Quat q = Quat::FromEulerXYZ(math::Radians(rotationEuler.x),
                                          math::Radians(rotationEuler.y),
                                          math::Radians(rotationEuler.z));
        return Mat4::Translation(position) * q.ToMat4() * Mat4::Scale(scale);
    }

    Quat RotationQuat() const {
        return Quat::FromEulerXYZ(math::Radians(rotationEuler.x), math::Radians(rotationEuler.y),
                                  math::Radians(rotationEuler.z));
    }

    bool operator==(const Transform& o) const {
        return position == o.position && rotationEuler == o.rotationEuler && scale == o.scale;
    }
    bool operator!=(const Transform& o) const { return !(*this == o); }
};

} // namespace ge
