#include "editor/scene_editor/GizmoMath3D.h"

#include "GE_Test.h"

using namespace ge;
using namespace ge::editor;

GE_TEST(gizmo3d, ring_basis_is_right_handed) {
    for (int a = 0; a < 3; ++a) {
        Vec3 u, v;
        RingBasis(a, u, v);
        const Vec3 expected = a == 0 ? Vec3{1, 0, 0} : (a == 1 ? Vec3{0, 1, 0} : Vec3{0, 0, 1});
        const Vec3 c = u.Cross(v);
        GE_CHECK(std::fabs(c.x - expected.x) < 1e-5f);
        GE_CHECK(std::fabs(c.y - expected.y) < 1e-5f);
        GE_CHECK(std::fabs(c.z - expected.z) < 1e-5f);
    }
}

GE_TEST(gizmo3d, euler_roundtrip_through_quaternion) {
    const Vec3 cases[] = {{0, 0, 0}, {10, 20, 30}, {-35, 120, 15}, {5, -170, -45}};
    for (const Vec3& e : cases) {
        const Quat q = Quat::FromEulerXYZ(math::Radians(e.x), math::Radians(e.y),
                                          math::Radians(e.z));
        const Vec3 back = QuatToEulerDegYXZ(q);
        GE_CHECK(std::fabs(back.x - e.x) < 0.05f);
        GE_CHECK(std::fabs(WrapAnglePi(math::Radians(back.y - e.y))) < 0.001f);
        GE_CHECK(std::fabs(WrapAnglePi(math::Radians(back.z - e.z))) < 0.001f);
        // Rebuilding from the decomposed angles must produce the same rotation.
        const Quat q2 = Quat::FromEulerXYZ(math::Radians(back.x), math::Radians(back.y),
                                           math::Radians(back.z));
        GE_CHECK(std::fabs(std::fabs(q.Dot(q2)) - 1.0f) < 1e-4f);
    }
}

GE_TEST(gizmo3d, rotate_around_world_axis_matches_quaternion) {
    // Node local rotation 30 deg around Y, rotate 90 deg around world X on top of it.
    const Quat local = Quat::FromAxisAngle(Vec3{0, 1, 0}, math::Radians(30.0f));
    const Quat worldDelta = Quat::FromAxisAngle(Vec3{1, 0, 0}, math::Radians(90.0f));
    const Quat newWorld = (worldDelta * local).Normalized();
    const Vec3 euler = QuatToEulerDegYXZ(newWorld);
    const Quat rebuilt = Quat::FromEulerXYZ(math::Radians(euler.x), math::Radians(euler.y),
                                            math::Radians(euler.z));
    GE_CHECK(std::fabs(std::fabs(newWorld.Dot(rebuilt)) - 1.0f) < 1e-4f);
    // Gimbal-lock case must stay finite and normalized.
    const Quat locked = Quat::FromAxisAngle(Vec3{0, 0, 1}, 0.3f) * Quat::FromAxisAngle(Vec3{1, 0, 0}, math::Radians(90.0f));
    const Vec3 le = QuatToEulerDegYXZ(locked);
    GE_CHECK(std::isfinite(le.x) && std::isfinite(le.y) && std::isfinite(le.z));
}

GE_TEST(gizmo3d, wrap_angle_pi) {
    GE_CHECK(std::fabs(WrapAnglePi(3.5f) - (3.5f - 6.2831853f)) < 1e-4f);
    GE_CHECK(std::fabs(WrapAnglePi(-3.5f) - (-3.5f + 6.2831853f)) < 1e-4f);
    GE_CHECK(std::fabs(WrapAnglePi(0.5f) - 0.5f) < 1e-6f);
}