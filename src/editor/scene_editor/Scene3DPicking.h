#pragma once

#include "math/Math.h"

namespace ge {
class Node;
class Scene;
} // namespace ge

namespace ge::editor {

// 3D viewport picking helpers (pure math + scene query; headless-testable, no ImGui needed).
struct Ray3D {
    Vec3 origin{};
    Vec3 direction{0.0f, 0.0f, -1.0f}; // normalized world-space direction
};

// Unprojects an NDC point (x,y in [-1,1], z = -1 near / +1 far) through a view-projection matrix.
Ray3D ScreenPointToRay(float ndcX, float ndcY, const Mat4& viewProj);

// Slab test. Returns true when the ray hits the AABB; tHit = ray parameter of the first hit
// (>= 0). `direction` need not be normalized, tHit is in units of `direction`.
bool RayIntersectsAABB(const Vec3& origin, const Vec3& direction, const Vec3& boundsMin,
                       const Vec3& boundsMax, float& tHit);

// Returns the nearest active node whose MeshComponent bounds contain the ray (tested in each
// node's local space, so rotated / scaled meshes pick accurately). nullptr when nothing is hit.
Node* PickNode3D(Scene& scene, const Ray3D& ray, float* outT = nullptr);

} // namespace ge::editor