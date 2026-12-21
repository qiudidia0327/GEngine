#include "editor/scene_editor/Scene3DPicking.h"

#include "components/MeshComponent.h"
#include "resource/ResourceManager.h"
#include "scene/Node.h"
#include "scene/Scene.h"

#include <algorithm>
#include <cmath>
#include <functional>

namespace ge::editor {

Ray3D ScreenPointToRay(float ndcX, float ndcY, const Mat4& viewProj) {
    Ray3D ray;
    const Mat4 inv = viewProj.Inverse();
    const Vec4 nearClip = inv * Vec4{ndcX, ndcY, -1.0f, 1.0f};
    const Vec4 farClip = inv * Vec4{ndcX, ndcY, 1.0f, 1.0f};
    if (std::fabs(nearClip.w) < 1e-8f || std::fabs(farClip.w) < 1e-8f) return ray;
    const Vec3 nearP{nearClip.x / nearClip.w, nearClip.y / nearClip.w, nearClip.z / nearClip.w};
    const Vec3 farP{farClip.x / farClip.w, farClip.y / farClip.w, farClip.z / farClip.w};
    ray.origin = nearP;
    const Vec3 dir = farP - nearP;
    ray.direction = dir.LengthSquared() > 1e-12f ? dir.Normalized() : Vec3{0.0f, 0.0f, -1.0f};
    return ray;
}

bool RayIntersectsAABB(const Vec3& origin, const Vec3& direction, const Vec3& boundsMin,
                       const Vec3& boundsMax, float& tHit) {
    float tmin = -1e30f;
    float tmax = 1e30f;
    const float o[3] = {origin.x, origin.y, origin.z};
    const float d[3] = {direction.x, direction.y, direction.z};
    const float mn[3] = {boundsMin.x, boundsMin.y, boundsMin.z};
    const float mx[3] = {boundsMax.x, boundsMax.y, boundsMax.z};
    for (int i = 0; i < 3; ++i) {
        if (std::fabs(d[i]) < 1e-8f) {
            if (o[i] < mn[i] || o[i] > mx[i]) return false;
            continue;
        }
        float t1 = (mn[i] - o[i]) / d[i];
        float t2 = (mx[i] - o[i]) / d[i];
        if (t1 > t2) std::swap(t1, t2);
        tmin = std::max(tmin, t1);
        tmax = std::min(tmax, t2);
        if (tmin > tmax) return false;
    }
    if (tmax < 0.0f) return false;
    tHit = tmin >= 0.0f ? tmin : tmax;
    return true;
}

Node* PickNode3D(Scene& scene, const Ray3D& ray, float* outT) {
    Node* best = nullptr;
    float bestT = 1e30f;
    std::function<void(Node*)> visit = [&](Node* node) {
        if (node == nullptr || !node->IsActiveInHierarchy()) return;
        const MeshComponent* meshComp = node->GetComponent<MeshComponent>();
        if (meshComp != nullptr && meshComp->visible && !meshComp->meshPath.empty()) {
            ResourceHandle<MeshData> handle =
                ResourceManager::Get().Load<MeshData>(meshComp->meshPath);
            const MeshData* data = handle.Get();
            if (data != nullptr && !data->IsPlaceholder() && !data->vertices.empty()) {
                // Test in the node's local space so rotation/scale are handled exactly.
                const Mat4 inv = node->WorldMatrix().Inverse();
                const Vec3 localOrigin = inv.TransformPoint(ray.origin);
                const Vec3 localDir = inv.TransformDirection(ray.direction);
                float t = 0.0f;
                if (RayIntersectsAABB(localOrigin, localDir, data->boundsMin, data->boundsMax, t) &&
                    t >= 0.0f && t < bestT) {
                    bestT = t;
                    best = node;
                }
            }
        }
        for (const auto& child : node->Children()) visit(child.get());
    };
    if (scene.Root() != nullptr) visit(scene.Root());
    if (outT != nullptr) *outT = best != nullptr ? bestT : 0.0f;
    return best;
}

} // namespace ge::editor