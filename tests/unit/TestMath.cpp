#include "GE_Test.h"

#include "math/Math.h"

using namespace ge;

GE_TEST(math, vec2_basic) {
    const Vec2 a(3.0f, 4.0f);
    const Vec2 b(1.0f, 2.0f);
    GE_CHECK_NEAR(a.Length(), 5.0f, 1e-5f);
    GE_CHECK_NEAR(a.LengthSquared(), 25.0f, 1e-5f);
    GE_CHECK_NEAR((a + b).x, 4.0f, 1e-6f);
    GE_CHECK_NEAR((a - b).y, 2.0f, 1e-6f);
    GE_CHECK_NEAR((a * 2.0f).x, 6.0f, 1e-6f);
    GE_CHECK_NEAR(a.Dot(b), 11.0f, 1e-6f);
    const Vec2 n = a.Normalized();
    GE_CHECK_NEAR(n.Length(), 1.0f, 1e-5f);
    GE_CHECK_NEAR(a.Distance(b), std::sqrt(13.0f), 1e-5f);
}

GE_TEST(math, vec3_ops) {
    const Vec3 x(1.0f, 0.0f, 0.0f);
    const Vec3 y(0.0f, 1.0f, 0.0f);
    const Vec3 z = x.Cross(y);
    GE_CHECK_NEAR(z.x, 0.0f, 1e-6f);
    GE_CHECK_NEAR(z.y, 0.0f, 1e-6f);
    GE_CHECK_NEAR(z.z, 1.0f, 1e-6f);
    GE_CHECK_NEAR(x.Dot(y), 0.0f, 1e-6f);
    const Vec3 v(1.0f, 2.0f, 2.0f);
    GE_CHECK_NEAR(v.Length(), 3.0f, 1e-5f);
    GE_CHECK_NEAR(v.Normalized().x, 1.0f / 3.0f, 1e-5f);
}

GE_TEST(math, mat4_identity_and_multiply) {
    const Mat4 id = Mat4::Identity();
    const Vec4 v(1.0f, 2.0f, 3.0f, 1.0f);
    const Vec4 r = id * v;
    GE_CHECK_NEAR(r.x, 1.0f, 1e-6f);
    GE_CHECK_NEAR(r.y, 2.0f, 1e-6f);
    GE_CHECK_NEAR(r.z, 3.0f, 1e-6f);
    GE_CHECK_NEAR(r.w, 1.0f, 1e-6f);
    GE_CHECK_NEAR(id.Determinant(), 1.0f, 1e-5f);

    const Mat4 t = Mat4::Translation(10.0f, 20.0f, 30.0f);
    const Mat4 s = Mat4::Scale(2.0f, 2.0f, 2.0f);
    const Mat4 ts = t * s;
    const Vec3 p = ts.TransformPoint({1.0f, 1.0f, 1.0f});
    GE_CHECK_NEAR(p.x, 12.0f, 1e-5f);
    GE_CHECK_NEAR(p.y, 22.0f, 1e-5f);
    GE_CHECK_NEAR(p.z, 32.0f, 1e-5f);
}

GE_TEST(math, mat4_rotation_and_inverse) {
    const Mat4 rot = Mat4::RotationZ(kHalfPi);
    const Vec3 p = rot.TransformPoint({1.0f, 0.0f, 0.0f});
    GE_CHECK_NEAR(p.x, 0.0f, 1e-5f);
    GE_CHECK_NEAR(p.y, 1.0f, 1e-5f);

    const Mat4 m = Mat4::Translation(3.0f, -2.0f, 5.0f) * Mat4::RotationY(0.7f) * Mat4::Scale(2.0f, 3.0f, 4.0f);
    Mat4 inv;
    GE_CHECK(m.Inverted(inv));
    const Mat4 prod = m * inv;
    for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 4; ++c) {
            const float expected = (r == c) ? 1.0f : 0.0f;
            GE_CHECK_NEAR(prod.At(r, c), expected, 1e-4f);
        }
    }
    const Vec3 p2(1.5f, -2.5f, 0.75f);
    const Vec3 roundTrip = inv.TransformPoint(m.TransformPoint(p2));
    GE_CHECK_NEAR(roundTrip.x, p2.x, 1e-3f);
    GE_CHECK_NEAR(roundTrip.y, p2.y, 1e-3f);
    GE_CHECK_NEAR(roundTrip.z, p2.z, 1e-3f);

    Mat4 singular = Mat4::Zero();
    Mat4 out;
    GE_CHECK_FALSE(singular.Inverted(out));
}

GE_TEST(math, mat4_projection_and_lookat) {
    const Mat4 proj = Mat4::Perspective(kHalfPi, 16.0f / 9.0f, 0.1f, 100.0f);
    // A point at z = -1 in view space maps inside NDC.
    const Vec4 clip = proj * Vec4(0.0f, 0.0f, -1.0f, 1.0f);
    GE_CHECK(clip.w > 0.0f);
    const float ndcZ = clip.z / clip.w;
    GE_CHECK(ndcZ > -1.0f && ndcZ < 1.0f);

    const Mat4 ortho = Mat4::Ortho(-10.0f, 10.0f, -5.0f, 5.0f, -1.0f, 1.0f);
    (void)ortho;

    const Mat4 view = Mat4::LookAt({0.0f, 0.0f, 5.0f}, {0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f});
    const Vec3 originInView = view.TransformPoint({0.0f, 0.0f, 0.0f});
    GE_CHECK_NEAR(originInView.x, 0.0f, 1e-5f);
    GE_CHECK_NEAR(originInView.y, 0.0f, 1e-5f);
    GE_CHECK_NEAR(originInView.z, -5.0f, 1e-5f);
}

GE_TEST(math, quat_rotate_and_slerp) {
    const Quat q = Quat::FromAxisAngle({0.0f, 0.0f, 1.0f}, kHalfPi);
    const Vec3 v = q.Rotate({1.0f, 0.0f, 0.0f});
    GE_CHECK_NEAR(v.x, 0.0f, 1e-5f);
    GE_CHECK_NEAR(v.y, 1.0f, 1e-5f);
    GE_CHECK_NEAR(v.z, 0.0f, 1e-5f);

    const Quat q90 = Quat::FromAxisAngle({0.0f, 1.0f, 0.0f}, kHalfPi);
    const Quat identity = Quat::Identity();
    const Quat half = Quat::Slerp(identity, q90, 0.5f);
    const Vec3 vh = half.Rotate({1.0f, 0.0f, 0.0f});
    GE_CHECK_NEAR(vh.x, std::cos(kPi / 4.0f), 1e-4f);
    GE_CHECK_NEAR(vh.z, -std::sin(kPi / 4.0f), 1e-4f);

    const Quat q2 = q * q.Inverse();
    GE_CHECK_NEAR(q2.w, 1.0f, 1e-5f);

    const Mat4 m = q.ToMat4();
    const Vec3 vm = m.TransformPoint({1.0f, 0.0f, 0.0f});
    GE_CHECK_NEAR(vm.y, 1.0f, 1e-5f);
}

GE_TEST(math, helpers) {
    GE_CHECK_NEAR(math::Radians(180.0f), kPi, 1e-6f);
    GE_CHECK_NEAR(math::Degrees(kPi), 180.0f, 1e-4f);
    GE_CHECK_NEAR(math::Clamp(5.0f, 0.0f, 1.0f), 1.0f, 1e-6f);
    GE_CHECK_NEAR(math::Lerp(2.0f, 4.0f, 0.25f), 2.5f, 1e-6f);
    GE_CHECK_NEAR(math::SmoothStep(0.0f, 1.0f, 0.5f), 0.5f, 1e-6f);
    GE_CHECK_NEAR(math::MoveTowards(0.0f, 10.0f, 3.0f), 3.0f, 1e-6f);
    GE_CHECK_NEAR(math::MoveTowards(0.0f, 2.0f, 3.0f), 2.0f, 1e-6f);
    GE_CHECK(math::NearlyEqual(1.0f, 1.0f + 1e-7f));
}
