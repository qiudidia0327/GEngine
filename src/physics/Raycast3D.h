#pragma once

#include "math/Math.h"

namespace ge {

class Node;
class Scene;

// Result of a 3D scene ray query (see RaycastScene3D).
struct Raycast3DHit {
    Node* node = nullptr; // first hit node, nullptr on miss
    float distance = 0.0f;
    Vec3 point{0.0f, 0.0f, 0.0f};
    Vec3 normal{0.0f, 0.0f, 0.0f};
};

// Lightweight 3D ray query: tests active nodes that have a visible MeshComponent against
// their oriented local bounding box (mesh AABB transformed by the node's world matrix).
// This needs no physics engine and stays in sync with what the renderer draws, making it
// suitable for hitscan weapons, editor picking and simple gameplay triggers.
//   origin/direction: world space; direction is normalized internally (zero vector -> miss).
//   maxDistance:      <= 0 means unbounded.
//   ignore:           node whose subtree is skipped (e.g. the shooter itself).
Raycast3DHit RaycastScene3D(const Scene& scene, const Vec3& origin, const Vec3& direction,
                            float maxDistance, const Node* ignore);

// Exposed for unit tests: ray vs axis-aligned box in the same space as the ray.
bool RayIntersectAabb(const Vec3& origin, const Vec3& direction, const Vec3& boxMin,
                      const Vec3& boxMax, float maxDistance, float* outT, Vec3* outNormal);

} // namespace ge