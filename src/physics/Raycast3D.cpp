#include "physics/Raycast3D.h"

#include "components/MeshComponent.h"
#include "resource/Resource.h"
#include "scene/Node.h"
#include "scene/Scene.h"

#include <cmath>
#include <functional>

namespace ge {

bool RayIntersectAabb(const Vec3& origin, const Vec3& direction, const Vec3& boxMin,
                      const Vec3& boxMax, float maxDistance, float* outT, Vec3* outNormal) {
    const float limit = maxDistance > 0.0f ? maxDistance : 1.0e30f;
    float tMin = 0.0f;
    float tMax = limit;
    int hitAxis = -1;
    float hitSign = 0.0f;
    const float o[3] = {origin.x, origin.y, origin.z};
    const float d[3] = {direction.x, direction.y, direction.z};
    const float mn[3] = {boxMin.x, boxMin.y, boxMin.z};
    const float mx[3] = {boxMax.x, boxMax.y, boxMax.z};
    for (int a = 0; a < 3; ++a) {
        if (std::fabs(d[a]) < 1.0e-8f) {
            if (o[a] < mn[a] || o[a] > mx[a]) return false;
            continue;
        }
        float t1 = (mn[a] - o[a]) / d[a];
        float t2 = (mx[a] - o[a]) / d[a];
        float sign = -1.0f; // entering through the minimum face => outward normal points -axis
        if (t1 > t2) {
            std::swap(t1, t2);
            sign = 1.0f;
        }
        if (t1 > tMin) {
            tMin = t1;
            hitAxis = a;
            hitSign = sign;
        }
        if (t2 < tMax) tMax = t2;
        if (tMin > tMax) return false;
    }
    if (hitAxis < 0) {
        // Ray starts inside the box: report an immediate hit with an inward-facing fallback normal.
        if (outT != nullptr) *outT = 0.0f;
        if (outNormal != nullptr) *outNormal = Vec3{0.0f, 1.0f, 0.0f};
        return true;
    }
    if (outT != nullptr) *outT = tMin;
    if (outNormal != nullptr) {
        Vec3 n{0.0f, 0.0f, 0.0f};
        if (hitAxis == 0) n.x = hitSign;
        else if (hitAxis == 1) n.y = hitSign;
        else n.z = hitSign;
        *outNormal = n;
    }
    return true;
}

Raycast3DHit RaycastScene3D(const Scene& scene, const Vec3& origin, const Vec3& direction,
                            float maxDistance, const Node* ignore) {
    Raycast3DHit best;
    const float dirLen = direction.Length();
    if (!(dirLen > 1.0e-6f) || scene.Root() == nullptr) return best;
    const Vec3 dir = direction * (1.0f / dirLen);
    const float limit = maxDistance > 0.0f ? maxDistance : 1.0e30f;
    float bestT = limit;

    std::function<void(const Node*)> visit = [&](const Node* node) {
        if (node == nullptr || node == ignore || !node->IsActiveInHierarchy()) return;
        if (const MeshComponent* meshComp = node->GetComponent<MeshComponent>()) {
            if (meshComp->visible) {
                const MeshData* mesh = meshComp->GetMesh();
                if (mesh != nullptr) {
                    const Mat4 world = node->WorldMatrix();
                    const float det = world.Determinant();
                    if (std::fabs(det) > 1.0e-10f) {
                        const Mat4 inv = world.Inverse();
                        // Ray in the node's local space; OBB test becomes an AABB slab test.
                        const Vec3 lo = inv.TransformPoint(origin);
                        const Vec3 ld = inv.TransformDirection(dir);
                        // Inflate flat meshes (planes/lines) slightly so they still register.
                        const float eps = 0.002f;
                        const Vec3 bmin{mesh->boundsMin.x - eps, mesh->boundsMin.y - eps,
                                        mesh->boundsMin.z - eps};
                        const Vec3 bmax{mesh->boundsMax.x + eps, mesh->boundsMax.y + eps,
                                        mesh->boundsMax.z + eps};
                        // The local direction is not unit length under (non-uniform) scale, so the
                        // slab parameter t is a world-space distance (lo + ld * t maps back to
                        // origin + dir * t) - valid as long as the inverse transform is affine.
                        float t = 0.0f;
                        Vec3 localNormal{0.0f, 1.0f, 0.0f};
                        if (RayIntersectAabb(lo, ld, bmin, bmax, bestT, &t, &localNormal) &&
                            t < bestT) {
                            bestT = t;
                            // Normal transform: inverse-transpose of the world matrix.
                            const Vec3 worldNormal =
                                inv.Transposed().TransformDirection(localNormal).Normalized();
                            best.node = const_cast<Node*>(node);
                            best.distance = t;
                            best.point = origin + dir * t;
                            best.normal = worldNormal;
                        }
                    }
                }
            }
        }
        for (const auto& child : node->Children()) {
            if (child) visit(child.get());
        }
    };
    visit(scene.Root());
    return best;
}

} // namespace ge