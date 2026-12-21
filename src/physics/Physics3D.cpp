#include "physics/Physics3D.h"

#include "components/CharacterController3D.h"
#include "components/Collider3DComponent.h"
#include "components/RigidBody3DComponent.h"
#include "core/ErrorCode.h"
#include "log/Logger.h"
#include "scene/Node.h"
#include "scene/Scene.h"

#include <algorithm>
#include <cmath>
#include <exception>
#include <set>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace ge {

namespace {

constexpr float kPhysicsEps = 1e-6f;
constexpr float kMaxSpeed = 80.0f;
constexpr float kMaxAngSpeed = 30.0f;

// ---------------------------------------------------------------------------
// Small math helpers
// ---------------------------------------------------------------------------

Quat WorldQuat(const Node* node) {
    if (node == nullptr) return Quat::Identity();
    const Quat local = node->LocalTransform().RotationQuat();
    const Node* parent = node->Parent();
    return parent != nullptr ? WorldQuat(parent) * local : local;
}

// Converts a quaternion to Euler XYZ degrees matching Transform::FromEulerXYZ (qY*qX*qZ).
Vec3 QuatToEulerDegrees(const Quat& q) {
    const float sinr = 2.0f * (q.w * q.x + q.y * q.z);
    const float cosr = 1.0f - 2.0f * (q.x * q.x + q.y * q.y);
    const float rx = std::atan2(sinr, cosr);
    const float sinp = 2.0f * (q.w * q.y - q.z * q.x);
    const float ry = std::asin(math::Clamp(sinp, -1.0f, 1.0f));
    const float siny = 2.0f * (q.w * q.z + q.x * q.y);
    const float cosy = 1.0f - 2.0f * (q.y * q.y + q.z * q.z);
    const float rz = std::atan2(siny, cosy);
    return Vec3{rx * kRadToDeg, ry * kRadToDeg, rz * kRadToDeg};
}

Vec3 AxisX() { return Vec3{1, 0, 0}; }
Vec3 AxisY() { return Vec3{0, 1, 0}; }
Vec3 AxisZ() { return Vec3{0, 0, 1}; }

// Ray vs axis-aligned box in the same space. Returns nearest positive t and entry normal.
bool RayAabb(const Vec3& o, const Vec3& d, const Vec3& mn, const Vec3& mx, float& outT,
             Vec3& outNormal) {
    float tmin = 0.0f;
    float tmax = 1e30f;
    Vec3 nmin{0, 0, 0};
    const Vec3 axes[3] = {AxisX(), AxisY(), AxisZ()};
    for (int i = 0; i < 3; ++i) {
        const float oi = i == 0 ? o.x : (i == 1 ? o.y : o.z);
        const float di = i == 0 ? d.x : (i == 1 ? d.y : d.z);
        const float lo = i == 0 ? mn.x : (i == 1 ? mn.y : mn.z);
        const float hi = i == 0 ? mx.x : (i == 1 ? mx.y : mx.z);
        if (std::fabs(di) < kPhysicsEps) {
            if (oi < lo || oi > hi) return false;
            continue;
        }
        float t1 = (lo - oi) / di;
        float t2 = (hi - oi) / di;
        float sign = -1.0f;
        if (t1 > t2) {
            std::swap(t1, t2);
            sign = 1.0f;
        }
        if (t1 > tmin) {
            tmin = t1;
            nmin = axes[i] * sign;
        }
        tmax = std::min(tmax, t2);
        if (tmin > tmax) return false;
    }
    if (tmin < 0.0f) tmin = 0.0f;
    outT = tmin;
    outNormal = nmin;
    return true;
}

// ---------------------------------------------------------------------------
// Runtime physics data
// ---------------------------------------------------------------------------

enum class BodyKind { Static, Dynamic, Kinematic };

struct Shape3D {
    Collider3DComponent* comp = nullptr;
    int type = 0; // 0 sphere, 1 box, 2 capsule
    Vec3 offset{0, 0, 0};
    float radius = 0.5f;
    Vec3 halfExtents{0.5f, 0.5f, 0.5f};
    float height = 1.0f; // capsule cylinder height (excluding the two hemispheres)
    float friction = 0.4f;
    float restitution = 0.0f;
    uint32_t category = 1u;
    uint32_t mask = 0xFFFFFFFFu;
    bool trigger = false;
};

struct Body {
    Node* node = nullptr;
    BodyKind kind = BodyKind::Static;
    Vec3 pos{0, 0, 0};
    Quat rot{1, 0, 0, 0};
    Vec3 vel{0, 0, 0};
    Vec3 angVel{0, 0, 0};
    Vec3 forceAccum{0, 0, 0};
    float mass = 1.0f;
    float invMass = 0.0f;
    float invInertia = 0.0f; // simplified scalar inertia; 0 for static/kinematic/fixed rotation
    float gravityScale = 1.0f;
    float linearDamping = 0.0f;
    float angularDamping = 0.0f;
    bool fixedRotation = false;
    bool useGravity = true;
    bool isController = false;
    bool grounded = false;
    bool awake = true;
    float sleepTimer = 0.0f;
    Vec3 prevPos{0, 0, 0};
    Quat prevRot{1, 0, 0, 0};
    std::vector<Shape3D> shapes;
};

struct Contact {
    Body* a = nullptr;
    Body* b = nullptr;
    Collider3DComponent* ca = nullptr;
    Collider3DComponent* cb = nullptr;
    Vec3 normal{0, 1, 0}; // points from A to B
    Vec3 point{0, 0, 0};
    float penetration = 0.0f;
    float friction = 0.4f;
    float restitution = 0.0f;
    bool trigger = false;
};

struct ContactEvent {
    enum class Kind { Enter, Stay, Exit } kind;
    Collider3DComponent* a = nullptr;
    Collider3DComponent* b = nullptr;
};

using PairKey = std::pair<Collider3DComponent*, Collider3DComponent*>;

PairKey MakePairKey(Collider3DComponent* a, Collider3DComponent* b) {
    return std::minmax(a, b);
}

// ---------------------------------------------------------------------------
// Narrow phase shape tests. Normal always points from shape A to shape B.
// ---------------------------------------------------------------------------

bool CollideSphereSphere(const Vec3& ca, float ra, const Vec3& cb, float rb, Vec3& n, float& pen,
                         Vec3& point) {
    Vec3 d = cb - ca;
    const float dist = d.Length();
    const float sum = ra + rb;
    if (dist >= sum) return false;
    n = dist > kPhysicsEps ? d / dist : Vec3{0, 1, 0};
    pen = sum - dist;
    point = ca + n * ra;
    return true;
}

// Sphere A vs oriented box B.
bool CollideSphereBox(const Vec3& sa, float ra, const Vec3& cb, const Quat& qb, const Vec3& hb,
                       Vec3& n, float& pen, Vec3& point) {
    const Quat qbInv = qb.Inverse();
    const Vec3 local = qbInv.Rotate(sa - cb);
    const Vec3 closest{math::Clamp(local.x, -hb.x, hb.x), math::Clamp(local.y, -hb.y, hb.y),
                        math::Clamp(local.z, -hb.z, hb.z)};
    const Vec3 delta = local - closest;
    const float distSq = delta.LengthSquared();
    if (distSq > ra * ra) return false;

    if (distSq > kPhysicsEps * kPhysicsEps) {
        const float dist = std::sqrt(distSq);
        // delta points from the box closest point toward the sphere; the A(sphere)->B(box)
        // normal is the opposite direction.
        const Vec3 localN = -delta / dist;
        n = qb.Rotate(localN);
        pen = ra - dist;
        point = sa + n * ra; // sphere surface facing the box
        return true;
    }
    // Sphere center inside the box: the solver separates A along -n, so n points from the
    // sphere toward the box interior (opposite the outward push axis).
    float bestPen = hb.x - std::fabs(local.x) + ra;
    Vec3 bestAxis{local.x >= 0.0f ? 1.0f : -1.0f, 0, 0};
    float p = hb.y - std::fabs(local.y) + ra;
    if (p < bestPen) {
        bestPen = p;
        bestAxis = Vec3{0, local.y >= 0.0f ? 1.0f : -1.0f, 0};
    }
    p = hb.z - std::fabs(local.z) + ra;
    if (p < bestPen) {
        bestPen = p;
        bestAxis = Vec3{0, 0, local.z >= 0.0f ? 1.0f : -1.0f};
    }
    n = qb.Rotate(-bestAxis);
    pen = bestPen;
    point = sa - n * ra;
    return true;
}

// Sphere A vs capsule B (segment along local Y, half height hh).
bool CollideSphereCapsule(const Vec3& sa, float ra, const Vec3& cb, const Quat& qb, float rb,
                          float hh, Vec3& n, float& pen, Vec3& point) {
    const Vec3 axis = qb.Rotate(AxisY());
    const Vec3 top = cb + axis * hh;
    const Vec3 bottom = cb - axis * hh;
    // Closest point on segment [bottom, top] to sa.
    const Vec3 seg = top - bottom;
    const float segLenSq = seg.LengthSquared();
    float t = 0.0f;
    if (segLenSq > kPhysicsEps) t = math::Clamp((sa - bottom).Dot(seg) / segLenSq, 0.0f, 1.0f);
    const Vec3 closest = bottom + seg * t;
    const Vec3 d = closest - sa;
    const float dist = d.Length();
    const float sum = ra + rb;
    if (dist >= sum) return false;
    n = dist > kPhysicsEps ? d / dist : Vec3{0, 1, 0};
    pen = sum - dist;
    point = sa + n * ra;
    return true;
}

// Box A vs box B via SAT (axis-aligned in body local frames, orientations supported).
bool CollideBoxBox(const Vec3& ca, const Quat& qa, const Vec3& ha, const Vec3& cb, const Quat& qb,
                   const Vec3& hb, Vec3& n, float& pen, Vec3& point) {
    const Vec3 ax[3] = {qa.Rotate(AxisX()), qa.Rotate(AxisY()), qa.Rotate(AxisZ())};
    const Vec3 bx[3] = {qb.Rotate(AxisX()), qb.Rotate(AxisY()), qb.Rotate(AxisZ())};
    const float haArr[3] = {ha.x, ha.y, ha.z};
    const float hbArr[3] = {hb.x, hb.y, hb.z};
    const Vec3 delta = cb - ca;

    float minOverlap = 1e30f;
    Vec3 minAxis{0, 1, 0};
    auto testAxis = [&](const Vec3& axis) -> bool {
        const float lenSq = axis.LengthSquared();
        if (lenSq < kPhysicsEps) return true;
        const Vec3 a = axis / std::sqrt(lenSq);
        float ra = 0.0f;
        float rb = 0.0f;
        for (int i = 0; i < 3; ++i) {
            ra += std::fabs(ax[i].Dot(a)) * haArr[i];
            rb += std::fabs(bx[i].Dot(a)) * hbArr[i];
        }
        const float dist = std::fabs(delta.Dot(a));
        const float overlap = ra + rb - dist;
        if (overlap <= 0.0f) return false;
        if (overlap < minOverlap) {
            minOverlap = overlap;
            minAxis = a;
        }
        return true;
    };

    for (int i = 0; i < 3; ++i) {
        if (!testAxis(ax[i])) return false;
        if (!testAxis(bx[i])) return false;
    }
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) {
            if (!testAxis(ax[i].Cross(bx[j]))) return false;
        }
    }
    if (delta.Dot(minAxis) < 0.0f) minAxis = -minAxis; // normal A -> B
    n = minAxis;
    pen = minOverlap;
    point = (ca + cb) * 0.5f;
    return true;
}

// Capsule A vs capsule B approximated by 2 endpoint spheres.
bool CollideCapsuleCapsule(const Vec3& ca, const Quat& qa, float ra, float ha, const Vec3& cb,
                           const Quat& qb, float rb, float hb, Vec3& n, float& pen, Vec3& point) {
    const Vec3 axisA = qa.Rotate(AxisY());
    const Vec3 axisB = qb.Rotate(AxisY());
    const Vec3 aEnds[2] = {ca - axisA * ha, ca + axisA * ha};
    const Vec3 bEnds[2] = {cb - axisB * hb, cb + axisB * hb};
    bool found = false;
    float bestPen = 0.0f;
    Vec3 bestN{0, 1, 0};
    Vec3 bestPoint{0, 0, 0};
    for (const Vec3& ae : aEnds) {
        for (const Vec3& be : bEnds) {
            Vec3 nn;
            float pp;
            Vec3 pt;
            if (CollideSphereSphere(ae, ra, be, rb, nn, pp, pt) && pp > bestPen) {
                bestPen = pp;
                bestN = nn;
                bestPoint = pt;
                found = true;
            }
        }
    }
    if (!found) return false;
    n = bestN;
    pen = bestPen;
    point = bestPoint;
    return true;
}

// One shape pair dispatch. `n` is always A -> B.
bool CollideShapes(const Shape3D& sa, const Body& ba, const Shape3D& sb, const Body& bb,
                   Vec3& n, float& pen, Vec3& point) {
    const Vec3 ca = ba.pos + ba.rot.Rotate(sa.offset);
    const Vec3 cb = bb.pos + bb.rot.Rotate(sb.offset);
    if (sa.type == 0 && sb.type == 0) {
        return CollideSphereSphere(ca, sa.radius, cb, sb.radius, n, pen, point);
    }
    if (sa.type == 0 && sb.type == 1) {
        return CollideSphereBox(ca, sa.radius, cb, bb.rot, sb.halfExtents, n, pen, point);
    }
    if (sa.type == 1 && sb.type == 0) {
        Vec3 localN;
        float localPen;
        Vec3 localPoint;
        if (CollideSphereBox(cb, sb.radius, ca, ba.rot, sa.halfExtents, localN, localPen,
                             localPoint)) {
            n = -localN; // flip to A(box) -> B(sphere)
            pen = localPen;
            point = localPoint;
            return true;
        }
        return false;
    }
    if (sa.type == 0 && sb.type == 2) {
        return CollideSphereCapsule(ca, sa.radius, cb, bb.rot, sb.radius, sb.height * 0.5f, n,
                                    pen, point);
    }
    if (sa.type == 2 && sb.type == 0) {
        Vec3 localN;
        float localPen;
        Vec3 localPoint;
        if (CollideSphereCapsule(cb, sb.radius, ca, ba.rot, sa.radius, sa.height * 0.5f, localN,
                                 localPen, localPoint)) {
            n = -localN;
            pen = localPen;
            point = localPoint;
            return true;
        }
        return false;
    }
    if (sa.type == 1 && sb.type == 1) {
        return CollideBoxBox(ca, ba.rot, sa.halfExtents, cb, bb.rot, sb.halfExtents, n, pen,
                              point);
    }
    if (sa.type == 1 && sb.type == 2) {
        // Box A vs capsule B: test the capsule's two endpoint spheres against the box.
        const Vec3 axisB = bb.rot.Rotate(AxisY());
        const Vec3 ends[2] = {cb - axisB * sb.height * 0.5f, cb + axisB * sb.height * 0.5f};
        bool found = false;
        float bestPen = 0.0f;
        Vec3 bestN{0, 1, 0};
        Vec3 bestPoint{0, 0, 0};
        for (const Vec3& e : ends) {
            Vec3 nn;
            float pp;
            Vec3 pt;
            if (CollideSphereBox(e, sb.radius, ca, ba.rot, sa.halfExtents, nn, pp, pt) &&
                pp > bestPen) {
                // nn points from capsule sphere (B) to box (A); flip to A -> B.
                bestPen = pp;
                bestN = -nn;
                bestPoint = pt;
                found = true;
            }
        }
        if (!found) return false;
        n = bestN;
        pen = bestPen;
        point = bestPoint;
        return true;
    }
    if (sa.type == 2 && sb.type == 1) {
        Vec3 localN;
        float localPen;
        Vec3 localPoint;
        if (CollideShapes(sb, bb, sa, ba, localN, localPen, localPoint)) {
            n = -localN;
            pen = localPen;
            point = localPoint;
            return true;
        }
        return false;
    }
    if (sa.type == 2 && sb.type == 2) {
        return CollideCapsuleCapsule(ca, ba.rot, sa.radius, sa.height * 0.5f, cb, bb.rot,
                                     sb.radius, sb.height * 0.5f, n, pen, point);
    }
    return false;
}

float ShapeBoundingRadius(const Shape3D& s) {
    if (s.type == 0) return s.radius;
    if (s.type == 1) return s.halfExtents.Length();
    return s.radius + s.height * 0.5f;
}

} // namespace

// ---------------------------------------------------------------------------
// Physics3D::Impl
// ---------------------------------------------------------------------------

struct Physics3D::Impl {
    Vec3 gravity{0.0f, -9.81f, 0.0f};
    uint64_t stepCount = 0;
    Scene* scene = nullptr;
    std::unordered_map<Node*, std::unique_ptr<Body>> bodies;
    std::set<PairKey> activePairs;
    std::vector<ContactEvent> events;

    Body* FindBody(Node* node) {
        auto it = bodies.find(node);
        return it == bodies.end() ? nullptr : it->second.get();
    }

    Body* EnsureBody(Node* node) {
        if (node == nullptr) return nullptr;
        if (Body* existing = FindBody(node)) return existing;
        auto body = std::make_unique<Body>();
        body->node = node;
        body->pos = node->WorldPosition();
        body->rot = WorldQuat(node);
        body->prevPos = body->pos;
        body->prevRot = body->rot;
        if (auto* rb = node->GetComponent<RigidBody3DComponent>()) {
            body->kind = rb->bodyType == BodyType3D::Static   ? BodyKind::Static
                         : rb->bodyType == BodyType3D::Kinematic ? BodyKind::Kinematic
                                                                 : BodyKind::Dynamic;
            body->mass = std::max(rb->mass, 0.001f);
            body->invMass = body->kind == BodyKind::Dynamic ? 1.0f / body->mass : 0.0f;
            body->invInertia = body->kind == BodyKind::Dynamic && !rb->fixedRotation ? 1.0f / body->mass
                                                                                       : 0.0f;
            body->gravityScale = rb->gravityScale;
            body->linearDamping = rb->linearDamping;
            body->angularDamping = rb->angularDamping;
            body->fixedRotation = rb->fixedRotation;
            body->useGravity = rb->useGravity;
        } else {
            body->kind = BodyKind::Static;
        }
        Body* raw = body.get();
        bodies.emplace(node, std::move(body));
        return raw;
    }

    void SyncBodyFromComponents(Node* node, Body* body, float dt) {
        auto* rb = node->GetComponent<RigidBody3DComponent>();
        auto* controller = node->GetComponent<CharacterController3D>();

        BodyKind newKind = BodyKind::Static;
        if (controller != nullptr) newKind = BodyKind::Kinematic;
        else if (rb != nullptr) {
            newKind = rb->bodyType == BodyType3D::Static   ? BodyKind::Static
                      : rb->bodyType == BodyType3D::Kinematic ? BodyKind::Kinematic
                                                              : BodyKind::Dynamic;
        }
        const bool kindChanged = body->kind != newKind;
        body->kind = newKind;
        body->isController = controller != nullptr;

        if (rb != nullptr) {
            body->mass = std::max(rb->mass, 0.001f);
            body->gravityScale = rb->gravityScale;
            body->linearDamping = rb->linearDamping;
            body->angularDamping = rb->angularDamping;
            body->fixedRotation = rb->fixedRotation;
            body->useGravity = rb->useGravity;
        }
        body->invMass = body->kind == BodyKind::Dynamic ? 1.0f / body->mass : 0.0f;
        body->invInertia = (body->kind == BodyKind::Dynamic && !body->fixedRotation)
                               ? 1.0f / body->mass
                               : 0.0f;

        // Rebuild shape list from enabled collider components.
        body->shapes.clear();
        for (const auto& comp : node->Components()) {
            if (!comp || !comp->IsEnabled()) continue;
            auto* col = dynamic_cast<Collider3DComponent*>(comp.get());
            if (col == nullptr) continue;
            Shape3D shape;
            shape.comp = col;
            shape.offset = col->offset;
            shape.friction = col->friction;
            shape.restitution = col->restitution;
            shape.category = col->category;
            shape.mask = col->mask;
            shape.trigger = col->trigger;
            if (auto* box = dynamic_cast<BoxCollider3D*>(col)) {
                shape.type = 1;
                shape.halfExtents = box->halfExtents;
            } else if (auto* sphere = dynamic_cast<SphereCollider3D*>(col)) {
                shape.type = 0;
                shape.radius = sphere->radius;
            } else if (auto* capsule = dynamic_cast<CapsuleCollider3D*>(col)) {
                shape.type = 2;
                shape.radius = capsule->radius;
                shape.height = capsule->height;
            }
            body->shapes.push_back(shape);
        }

        const Vec3 worldPos = node->WorldPosition();
        const Quat worldRot = WorldQuat(node);

        if (body->kind == BodyKind::Dynamic) {
            if (kindChanged) {
                body->pos = worldPos;
                body->rot = worldRot;
                body->vel = Vec3{0, 0, 0};
                body->angVel = Vec3{0, 0, 0};
            }
            // Dynamic bodies own their transform; the node is written back after integration.
        } else {
            // Static / kinematic / controller: node transform is authoritative.
            if (dt > 0.0f && body->kind == BodyKind::Kinematic && !body->isController) {
                body->vel = (worldPos - body->prevPos) / dt;
            } else {
                body->vel = Vec3{0, 0, 0};
            }
            body->pos = worldPos;
            body->rot = worldRot;
            body->angVel = Vec3{0, 0, 0};
        }
        body->prevPos = body->pos;
        body->prevRot = body->rot;
    }

    void CollectNodes(Node* node, std::vector<Node*>& out) {
        if (node == nullptr || !node->IsActiveInHierarchy()) return;
        out.push_back(node);
        for (const auto& child : node->Children()) CollectNodes(child.get(), out);
    }

    // ---- character controller ----
    bool CapsuleOverlaps(const Vec3& center, float radius, float halfHeight, const Node* ignore,
                         Vec3* outNormal) {
        Body probe;
        probe.pos = center;
        probe.rot = Quat::Identity();
        Shape3D probeShape;
        probeShape.type = 2;
        probeShape.radius = radius;
        probeShape.height = halfHeight * 2.0f;
        for (auto& kv : bodies) {
            Body* other = kv.second.get();
            if (other->node == ignore) continue;
            for (const Shape3D& s : other->shapes) {
                if (s.trigger) continue;
                Vec3 n;
                float pen;
                Vec3 pt;
                if (CollideShapes(probeShape, probe, s, *other, n, pen, pt) && pen > 0.0f) {
                    if (outNormal != nullptr) *outNormal = n;
                    return true;
                }
            }
        }
        return false;
    }

    bool MoveCharacter(Node* node, const Vec3& desiredDelta, float dt) {
        if (node == nullptr) return false;
        auto* controller = node->GetComponent<CharacterController3D>();
        Body* body = EnsureBody(node);
        if (controller == nullptr || body == nullptr) {
            // No controller component: best-effort direct translation.
            node->SetPosition(node->Position() + desiredDelta);
            return false;
        }

        const float radius = std::max(controller->radius, 0.05f);
        const float halfHeight = std::max(controller->height * 0.5f, 0.05f);
        Vec3 center = node->WorldPosition();

        // Gravity / jump velocity integration. A grounded controller with non-positive
        // vertical velocity sticks to the ground; a jumping (positive vy) or airborne one
        // still receives gravity.
        if (dt > 0.0f) {
            if (controller->grounded && controller->velocity.y <= 0.0f) {
                controller->velocity.y = -0.5f; // stick to ground
            } else {
                controller->velocity.y -= controller->gravity * dt;
                controller->velocity.y = std::max(controller->velocity.y, -30.0f);
            }
        }

        Vec3 move = desiredDelta;
        if (dt > 0.0f) move.y += controller->velocity.y * dt;

        const float maxStep = std::max(radius * 0.5f, 0.05f);
        bool grounded = false;
        Vec3 actualMove{0, 0, 0};

        auto moveAxis = [&](int axis, float amount) {
            if (std::fabs(amount) < kPhysicsEps) return;
            const int steps = std::max(1, static_cast<int>(std::ceil(std::fabs(amount) / maxStep)));
            const float step = amount / steps;
            for (int s = 0; s < steps; ++s) {
                Vec3 candidate = center;
                if (axis == 0) candidate.x += step;
                else if (axis == 1) candidate.y += step;
                else candidate.z += step;
                Vec3 hitNormal;
                if (CapsuleOverlaps(candidate, radius, halfHeight, node, &hitNormal)) {
                    if (axis == 1) {
                        if (step < 0.0f) grounded = true;
                        controller->velocity.y = 0.0f;
                    } else if (axis == 0) {
                        controller->velocity.x = 0.0f;
                    } else {
                        controller->velocity.z = 0.0f;
                    }
                    break;
                }
                center = candidate;
                if (axis == 0) actualMove.x += step;
                else if (axis == 1) actualMove.y += step;
                else actualMove.z += step;
            }
        };

        // Horizontal first so wall sliding works, then vertical.
        moveAxis(0, move.x);
        moveAxis(2, move.z);
        moveAxis(1, move.y);

        // Ground probe (skin width) when not already grounded by a downward block.
        if (!grounded) {
            Vec3 probeCenter = center + Vec3{0, -0.05f, 0};
            if (CapsuleOverlaps(probeCenter, radius, halfHeight, node, nullptr)) grounded = true;
        }
        controller->grounded = grounded;
        if (dt > 0.0f) {
            controller->velocity.x = actualMove.x / dt;
            controller->velocity.z = actualMove.z / dt;
        }

        // Write world center back to node local space (best effort for parented nodes).
        Node* parent = node->Parent();
        if (parent == nullptr) {
            node->SetPosition(center);
        } else {
            node->SetPosition(parent->WorldMatrix().Inverse().TransformPoint(center));
        }
        if (body != nullptr) {
            body->pos = center;
            body->prevPos = center;
        }
        return grounded;
    }

    void DispatchEvents(const std::vector<ContactEvent>& events) {
        for (const ContactEvent& ev : events) {
            Collider3DComponent* a = ev.a;
            Collider3DComponent* b = ev.b;
            if (a == nullptr || b == nullptr) continue;
            Node* na = a->GetNode();
            Node* nb = b->GetNode();
            if (!Node::IsAlive(na) || !Node::IsAlive(nb)) continue;
            if (a->GetNode() != na || b->GetNode() != nb) continue;

            auto callA = [&](std::function<void(Node*)> fn) {
                if (!fn) return;
                try {
                    fn(nb);
                } catch (...) {
                    GE_WARNF("physics3d", ErrorCode::Ok, "Physics3D contact callback threw an exception");
                }
            };
            auto callB = [&](std::function<void(Node*)> fn) {
                if (!fn) return;
                try {
                    fn(na);
                } catch (...) {
                    GE_WARNF("physics3d", ErrorCode::Ok, "Physics3D contact callback threw an exception");
                }
            };

            if (ev.kind == ContactEvent::Kind::Enter) {
                if (a->trigger || b->trigger) {
                    callA(a->onTriggerEnter);
                    if (Node::IsAlive(na) && Node::IsAlive(nb)) callB(b->onTriggerEnter);
                } else {
                    callA(a->onCollisionEnter);
                    if (Node::IsAlive(na) && Node::IsAlive(nb)) callB(b->onCollisionEnter);
                }
            } else if (ev.kind == ContactEvent::Kind::Stay) {
                if (a->trigger || b->trigger) {
                    callA(a->onTriggerStay);
                    if (Node::IsAlive(na) && Node::IsAlive(nb)) callB(b->onTriggerStay);
                } else {
                    callA(a->onCollisionStay);
                    if (Node::IsAlive(na) && Node::IsAlive(nb)) callB(b->onCollisionStay);
                }
            } else {
                if (a->trigger || b->trigger) {
                    callA(a->onTriggerExit);
                    if (Node::IsAlive(na) && Node::IsAlive(nb)) callB(b->onTriggerExit);
                } else {
                    callA(a->onCollisionExit);
                    if (Node::IsAlive(na) && Node::IsAlive(nb)) callB(b->onCollisionExit);
                }
            }
        }
    }
};

// ---------------------------------------------------------------------------
// Physics3D public API
// ---------------------------------------------------------------------------

Physics3D& Physics3D::Get() {
    static Physics3D instance;
    return instance;
}

Physics3D::Physics3D() : m_impl(std::make_unique<Impl>()) {}
Physics3D::~Physics3D() { Shutdown(); }

void Physics3D::Shutdown() { Clear(); }

void Physics3D::Clear() {
    if (!m_impl) return;
    m_impl->bodies.clear();
    m_impl->activePairs.clear();
    m_impl->events.clear();
    m_impl->scene = nullptr;
    m_impl->stepCount = 0;
}

void Physics3D::SetGravity(const Vec3& gravity) { m_impl->gravity = gravity; }
Vec3 Physics3D::Gravity() const { return m_impl->gravity; }
int Physics3D::BodyCount() const { return static_cast<int>(m_impl->bodies.size()); }
uint64_t Physics3D::StepCount() const { return m_impl->stepCount; }

void Physics3D::RegisterNode(Node* node) { EnsureBodyForNode(node); }

void Physics3D::UnregisterNode(Node* node) {
    if (node == nullptr) return;
    auto it = m_impl->bodies.find(node);
    if (it == m_impl->bodies.end()) return;
    // Drop active contact pairs referencing this node's colliders.
    std::unordered_set<Collider3DComponent*> cols;
    for (const auto& comp : node->Components()) {
        if (auto* col = dynamic_cast<Collider3DComponent*>(comp.get())) cols.insert(col);
    }
    for (auto pit = m_impl->activePairs.begin(); pit != m_impl->activePairs.end();) {
        if (cols.count(pit->first) || cols.count(pit->second)) pit = m_impl->activePairs.erase(pit);
        else ++pit;
    }
    m_impl->bodies.erase(it);
}

void Physics3D::EnsureBodyForNode(Node* node) {
    if (node == nullptr) return;
    m_impl->EnsureBody(node);
}

Vec3 Physics3D::LinearVelocity(const Node* node) const {
    if (node == nullptr) return Vec3{0, 0, 0};
    auto it = m_impl->bodies.find(const_cast<Node*>(node));
    return it == m_impl->bodies.end() ? Vec3{0, 0, 0} : it->second->vel;
}

void Physics3D::SetLinearVelocity(Node* node, const Vec3& velocity) {
    Body* body = m_impl->EnsureBody(node);
    if (body == nullptr || body->kind != BodyKind::Dynamic) return;
    body->vel = velocity;
    body->awake = true;
}

Vec3 Physics3D::AngularVelocity(const Node* node) const {
    if (node == nullptr) return Vec3{0, 0, 0};
    auto it = m_impl->bodies.find(const_cast<Node*>(node));
    return it == m_impl->bodies.end() ? Vec3{0, 0, 0} : it->second->angVel;
}

void Physics3D::SetAngularVelocity(Node* node, const Vec3& angularVelocity) {
    Body* body = m_impl->EnsureBody(node);
    if (body == nullptr || body->kind != BodyKind::Dynamic) return;
    body->angVel = angularVelocity;
    body->awake = true;
}

void Physics3D::ApplyImpulse(Node* node, const Vec3& impulse) {
    Body* body = m_impl->EnsureBody(node);
    if (body == nullptr || body->kind != BodyKind::Dynamic) return;
    body->vel += impulse * body->invMass;
    body->awake = true;
    body->sleepTimer = 0.0f;
}

void Physics3D::ApplyForce(Node* node, const Vec3& force) {
    Body* body = m_impl->EnsureBody(node);
    if (body == nullptr || body->kind != BodyKind::Dynamic) return;
    body->forceAccum += force;
    body->awake = true;
}

void Physics3D::ApplyTorqueImpulse(Node* node, const Vec3& torqueImpulse) {
    Body* body = m_impl->EnsureBody(node);
    if (body == nullptr || body->kind != BodyKind::Dynamic || body->fixedRotation) return;
    body->angVel += torqueImpulse * body->invInertia;
    body->awake = true;
}

float Physics3D::Mass(const Node* node) const {
    if (node == nullptr) return 0.0f;
    auto it = m_impl->bodies.find(const_cast<Node*>(node));
    return it == m_impl->bodies.end() ? 0.0f : it->second->mass;
}

void Physics3D::SetMass(Node* node, float mass) {
    Body* body = m_impl->EnsureBody(node);
    if (body == nullptr) return;
    body->mass = std::max(mass, 0.001f);
    body->invMass = body->kind == BodyKind::Dynamic ? 1.0f / body->mass : 0.0f;
    body->invInertia = (body->kind == BodyKind::Dynamic && !body->fixedRotation)
                           ? 1.0f / body->mass
                           : 0.0f;
}

bool Physics3D::MoveCharacter(Node* node, const Vec3& desiredDelta, float dt) {
    return m_impl->MoveCharacter(node, desiredDelta, dt);
}

bool Physics3D::IsGrounded(const Node* node) const {
    if (node == nullptr) return false;
    auto it = m_impl->bodies.find(const_cast<Node*>(node));
    return it == m_impl->bodies.end() ? false : it->second->grounded;
}

// ---------------------------------------------------------------------------
// Step
// ---------------------------------------------------------------------------

void Physics3D::Step(Scene& scene, float fixedDt) {
    if (fixedDt <= 0.0f) return;
    m_impl->scene = &scene;
    ++m_impl->stepCount;

    // 1) Collect active nodes and sync bodies.
    std::vector<Node*> nodes;
    m_impl->CollectNodes(scene.Root(), nodes);
    std::unordered_set<Node*> seen;
    seen.reserve(nodes.size() * 2);
    for (Node* node : nodes) {
        seen.insert(node);
        Body* body = m_impl->EnsureBody(node);
        if (body != nullptr) m_impl->SyncBodyFromComponents(node, body, fixedDt);
    }
    // Prune bodies whose node left the scene / was destroyed.
    for (auto it = m_impl->bodies.begin(); it != m_impl->bodies.end();) {
        if (!seen.count(it->first) || !Node::IsAlive(it->first)) {
            it = m_impl->bodies.erase(it);
        } else {
            ++it;
        }
    }

    // 2) Character controller pending moves (before collision solving).
    for (Node* node : nodes) {
        auto* controller = node->GetComponent<CharacterController3D>();
        if (controller == nullptr || !controller->IsEnabled()) continue;
        if (controller->hasPendingMove) {
            m_impl->MoveCharacter(node, controller->pendingDelta, fixedDt);
            controller->hasPendingMove = false;
        }
    }

    // 3) Broad phase (O(n^2) + bounding-radius AABB pre-filter).
    std::vector<Body*> active;
    active.reserve(m_impl->bodies.size());
    for (auto& kv : m_impl->bodies) {
        if (!kv.second->shapes.empty()) active.push_back(kv.second.get());
    }

    std::vector<Contact> contacts;
    std::set<PairKey> currentPairs;

    for (size_t i = 0; i < active.size(); ++i) {
        Body* a = active[i];
        for (size_t j = i + 1; j < active.size(); ++j) {
            Body* b = active[j];
            bool broadOverlap = false;
            for (const Shape3D& sa : a->shapes) {
                const Vec3 ca = a->pos + a->rot.Rotate(sa.offset);
                const float ra = ShapeBoundingRadius(sa);
                for (const Shape3D& sb : b->shapes) {
                    if (((sa.category & sb.mask) == 0u) || ((sb.category & sa.mask) == 0u)) continue;
                    const Vec3 cb = b->pos + b->rot.Rotate(sb.offset);
                    const float rb = ShapeBoundingRadius(sb);
                    const float distSq = (cb - ca).LengthSquared();
                    const float sum = ra + rb;
                    if (distSq <= sum * sum) {
                        broadOverlap = true;
                        break;
                    }
                }
                if (broadOverlap) break;
            }
            if (!broadOverlap) continue;

            // 4) Narrow phase.
            for (const Shape3D& sa : a->shapes) {
                for (const Shape3D& sb : b->shapes) {
                    if (((sa.category & sb.mask) == 0u) || ((sb.category & sa.mask) == 0u)) continue;
                    Vec3 n;
                    float pen;
                    Vec3 point;
                    if (!CollideShapes(sa, *a, sb, *b, n, pen, point)) continue;
                    const bool isTrigger = sa.trigger || sb.trigger;
                    if (sa.comp != nullptr && sb.comp != nullptr) {
                        currentPairs.insert(MakePairKey(sa.comp, sb.comp));
                    }
                    Contact c;
                    c.a = a;
                    c.b = b;
                    c.ca = sa.comp;
                    c.cb = sb.comp;
                    c.normal = n;
                    c.point = point;
                    c.penetration = pen;
                    c.friction = std::sqrt(std::max(sa.friction, 0.0f) * std::max(sb.friction, 0.0f));
                    c.restitution = std::min(sa.restitution, sb.restitution);
                    c.trigger = isTrigger;
                    contacts.push_back(c);
                }
            }
        }
    }

    // 5) Contact solving (normal impulse + friction + position correction).
    for (Body* body : active) body->grounded = false;

    const int kSolverIterations = 8;
    for (int iter = 0; iter < kSolverIterations; ++iter) {
        for (Contact& c : contacts) {
            if (c.trigger) continue;
            Body* a = c.a;
            Body* b = c.b;
            const float invMassSum = a->invMass + b->invMass;
            if (invMassSum <= 0.0f) continue;

            const Vec3 ra = c.point - a->pos;
            const Vec3 rb = c.point - b->pos;
            const Vec3 va = a->vel + a->angVel.Cross(ra);
            const Vec3 vb = b->vel + b->angVel.Cross(rb);
            const Vec3 vRel = vb - va;
            const float vn = vRel.Dot(c.normal);

            float denom = invMassSum;
            if (!a->fixedRotation && a->invInertia > 0.0f) {
                denom += ra.Cross(c.normal).LengthSquared() * a->invInertia;
            }
            if (!b->fixedRotation && b->invInertia > 0.0f) {
                denom += rb.Cross(c.normal).LengthSquared() * b->invInertia;
            }
            if (denom <= kPhysicsEps) continue;

            if (vn < 0.0f) {
                const float e = (-vn > 0.5f) ? c.restitution : 0.0f;
                float j = -(1.0f + e) * vn / denom;
                j = std::max(j, 0.0f);
                const Vec3 impulse = c.normal * j;
                a->vel -= impulse * a->invMass;
                b->vel += impulse * b->invMass;
                if (!a->fixedRotation && a->invInertia > 0.0f) {
                    a->angVel -= ra.Cross(impulse) * a->invInertia;
                }
                if (!b->fixedRotation && b->invInertia > 0.0f) {
                    b->angVel += rb.Cross(impulse) * b->invInertia;
                }

                // Coulomb friction.
                const Vec3 va2 = a->vel + a->angVel.Cross(ra);
                const Vec3 vb2 = b->vel + b->angVel.Cross(rb);
                const Vec3 vRel2 = vb2 - va2;
                Vec3 tangent = vRel2 - c.normal * vRel2.Dot(c.normal);
                const float tLen = tangent.Length();
                if (tLen > kPhysicsEps) {
                    tangent = tangent / tLen;
                    float denomT = invMassSum;
                    if (!a->fixedRotation && a->invInertia > 0.0f) {
                        denomT += ra.Cross(tangent).LengthSquared() * a->invInertia;
                    }
                    if (!b->fixedRotation && b->invInertia > 0.0f) {
                        denomT += rb.Cross(tangent).LengthSquared() * b->invInertia;
                    }
                    if (denomT > kPhysicsEps) {
                        float jt = -vRel2.Dot(tangent) / denomT;
                        const float maxFriction = c.friction * j;
                        jt = math::Clamp(jt, -maxFriction, maxFriction);
                        const Vec3 fImpulse = tangent * jt;
                        a->vel -= fImpulse * a->invMass;
                        b->vel += fImpulse * b->invMass;
                        if (!a->fixedRotation && a->invInertia > 0.0f) {
                            a->angVel -= ra.Cross(fImpulse) * a->invInertia;
                        }
                        if (!b->fixedRotation && b->invInertia > 0.0f) {
                            b->angVel += rb.Cross(fImpulse) * b->invInertia;
                        }
                    }
                }
            }

            // Grounded flag for resting contacts. The normal points from A to B; when it
            // points up, B is the body supported from below (and vice versa).
            if (c.normal.y > 0.5f && b->invMass > 0.0f) b->grounded = true;
            if (c.normal.y < -0.5f && a->invMass > 0.0f) a->grounded = true;
        }
    }

    // Position correction (Baumgarte) to remove penetration.
    for (const Contact& c : contacts) {
        if (c.trigger) continue;
        Body* a = c.a;
        Body* b = c.b;
        const float invMassSum = a->invMass + b->invMass;
        if (invMassSum <= 0.0f) continue;
        const float slop = 0.005f;
        const float percent = 0.2f;
        const float correction = std::max(c.penetration - slop, 0.0f) * percent / invMassSum;
        a->pos -= c.normal * correction * a->invMass;
        b->pos += c.normal * correction * b->invMass;
    }

    // 6) Integrate dynamic bodies.
    for (Body* body : active) {
        if (body->kind != BodyKind::Dynamic) continue;
        if (body->useGravity) body->vel.y += m_impl->gravity.y * body->gravityScale * fixedDt;
        if (body->linearDamping > 0.0f) {
            body->vel *= std::max(0.0f, 1.0f - body->linearDamping * fixedDt);
        }
        if (body->angularDamping > 0.0f) {
            body->angVel *= std::max(0.0f, 1.0f - body->angularDamping * fixedDt);
        }
        body->forceAccum *= body->invMass * fixedDt;
        body->vel += body->forceAccum;
        body->forceAccum = Vec3{0, 0, 0};

        // Stable resting: kill tiny velocities on ground to avoid jitter.
        if (body->grounded && body->vel.LengthSquared() < 0.01f) {
            body->vel *= 0.7f;
            if (std::fabs(body->vel.y) < 0.03f) body->vel.y = 0.0f;
        }
        body->vel.x = math::Clamp(body->vel.x, -kMaxSpeed, kMaxSpeed);
        body->vel.y = math::Clamp(body->vel.y, -kMaxSpeed, kMaxSpeed);
        body->vel.z = math::Clamp(body->vel.z, -kMaxSpeed, kMaxSpeed);
        body->angVel.x = math::Clamp(body->angVel.x, -kMaxAngSpeed, kMaxAngSpeed);
        body->angVel.y = math::Clamp(body->angVel.y, -kMaxAngSpeed, kMaxAngSpeed);
        body->angVel.z = math::Clamp(body->angVel.z, -kMaxAngSpeed, kMaxAngSpeed);

        body->pos += body->vel * fixedDt;
        if (!body->fixedRotation && body->angVel.LengthSquared() > kPhysicsEps) {
            const float speed = body->angVel.Length();
            const Quat dq = Quat::FromAxisAngle(body->angVel / speed, speed * fixedDt);
            body->rot = (dq * body->rot).Normalized();
        }

        // Sleep detection.
        if (body->grounded && body->vel.LengthSquared() < 0.002f &&
            body->angVel.LengthSquared() < 0.002f) {
            body->sleepTimer += fixedDt;
            if (body->sleepTimer > 0.5f) {
                body->awake = false;
                body->vel = Vec3{0, 0, 0};
                body->angVel = Vec3{0, 0, 0};
            }
        } else {
            body->sleepTimer = 0.0f;
            body->awake = true;
        }
    }

    // 7) Write dynamic body transforms back to nodes (world -> parent local, best effort).
    for (Body* body : active) {
        if (body->kind != BodyKind::Dynamic || body->node == nullptr) continue;
        Node* node = body->node;
        Node* parent = node->Parent();
        if (parent == nullptr) {
            node->SetPosition(body->pos);
            node->SetRotationEuler(QuatToEulerDegrees(body->rot));
        } else {
            const Mat4 parentInv = parent->WorldMatrix().Inverse();
            node->SetPosition(parentInv.TransformPoint(body->pos));
            const Quat parentQ = WorldQuat(parent);
            const Quat localQ = parentQ.Inverse() * body->rot;
            node->SetRotationEuler(QuatToEulerDegrees(localQ));
        }
    }

    // 8) Contact events: Enter / Stay / Exit, dispatched after the step.
    std::vector<ContactEvent> events;
    for (const PairKey& key : currentPairs) {
        if (m_impl->activePairs.find(key) == m_impl->activePairs.end()) {
            events.push_back({ContactEvent::Kind::Enter, key.first, key.second});
        } else {
            events.push_back({ContactEvent::Kind::Stay, key.first, key.second});
        }
    }
    for (const PairKey& key : m_impl->activePairs) {
        if (currentPairs.find(key) == currentPairs.end()) {
            events.push_back({ContactEvent::Kind::Exit, key.first, key.second});
        }
    }
    m_impl->activePairs = std::move(currentPairs);
    m_impl->DispatchEvents(events);
}

// ---------------------------------------------------------------------------
// Raycast
// ---------------------------------------------------------------------------

bool Physics3D::Raycast(const Scene& scene, const Vec3& origin, const Vec3& direction,
                       float maxDistance, Physics3DRayHit* outHit, const Node* ignore,
                       uint32_t mask) {
    const Vec3 dir = direction.Normalized();
    if (dir.LengthSquared() < kPhysicsEps) return false;

    std::vector<const Node*> nodes;
    std::function<void(const Node*)> collect = [&](const Node* node) {
        if (node == nullptr || !node->IsActiveInHierarchy()) return;
        nodes.push_back(node);
        for (const auto& child : node->Children()) collect(child.get());
    };
    collect(scene.Root());

    bool found = false;
    float bestT = maxDistance > 0.0f ? maxDistance : 1e30f;
    Physics3DRayHit best;

    for (const Node* node : nodes) {
        if (ignore != nullptr && (node == ignore || ignore->IsAncestorOf(node))) continue;
        const Vec3 worldPos = node->WorldPosition();
        const Quat worldRot = WorldQuat(node);
        const Mat4 worldMatrix = node->WorldMatrix();
        const Mat4 invWorld = worldMatrix.Inverse();

        for (const auto& comp : node->Components()) {
            if (!comp || !comp->IsEnabled()) continue;
            auto* col = dynamic_cast<const Collider3DComponent*>(comp.get());
            if (col == nullptr) continue;
            if ((col->category & mask) == 0u) continue;

            float t = -1.0f;
            Vec3 normal{0, 1, 0};
            bool hit = false;

            if (auto* sphere = dynamic_cast<const SphereCollider3D*>(col)) {
                const Vec3 center = worldPos + worldRot.Rotate(col->offset);
                const Vec3 oc = origin - center;
                const float b = oc.Dot(dir);
                const float c = oc.Dot(oc) - sphere->radius * sphere->radius;
                const float disc = b * b - c;
                if (disc >= 0.0f) {
                    const float sq = std::sqrt(disc);
                    float t0 = -b - sq;
                    if (t0 < 0.0f) t0 = -b + sq;
                    if (t0 >= 0.0f) {
                        t = t0;
                        normal = (origin + dir * t - center).Normalized();
                        hit = true;
                    }
                }
            } else if (auto* box = dynamic_cast<const BoxCollider3D*>(col)) {
                const Vec3 localO = invWorld.TransformPoint(origin);
                const Vec3 localD = invWorld.TransformDirection(dir);
                const Vec3 mn = col->offset - box->halfExtents;
                const Vec3 mx = col->offset + box->halfExtents;
                Vec3 localN;
                if (RayAabb(localO, localD, mn, mx, t, localN)) {
                    normal = worldRot.Rotate(localN).Normalized();
                    hit = true;
                }
            } else if (auto* capsule = dynamic_cast<const CapsuleCollider3D*>(col)) {
                const Vec3 localO = invWorld.TransformPoint(origin);
                const Vec3 localD = invWorld.TransformDirection(dir);
                const Vec3 off = col->offset;
                const float r = capsule->radius;
                const float hh = capsule->height * 0.5f;
                float bestLocalT = 1e30f;
                Vec3 bestLocalN{0, 1, 0};

                // Infinite cylinder side.
                const float a = localD.x * localD.x + localD.z * localD.z;
                if (a > kPhysicsEps) {
                    const float b = 2.0f * (localO.x * localD.x + localO.z * localD.z);
                    const float c = localO.x * localO.x + localO.z * localO.z - r * r;
                    const float disc = b * b - 4.0f * a * c;
                    if (disc >= 0.0f) {
                        const float sq = std::sqrt(disc);
                        for (float root : {-b - sq, -b + sq}) {
                            const float tt = root / (2.0f * a);
                            if (tt < 0.0f) continue;
                            const float y = localO.y + localD.y * tt;
                            if (y >= off.y - hh && y <= off.y + hh && tt < bestLocalT) {
                                bestLocalT = tt;
                                bestLocalN = Vec3{localO.x + localD.x * tt - off.x, 0.0f,
                                                  localO.z + localD.z * tt - off.z}
                                                 .Normalized();
                            }
                        }
                    }
                }
                // Two hemisphere spheres.
                for (int s = -1; s <= 1; s += 2) {
                    const Vec3 sc = off + Vec3{0, s * hh, 0};
                    const Vec3 oc = localO - sc;
                    const float bb = oc.Dot(localD);
                    const float cc = oc.Dot(oc) - r * r;
                    const float disc = bb * bb - cc;
                    if (disc >= 0.0f) {
                        const float sq = std::sqrt(disc);
                        float t0 = -bb - sq;
                        if (t0 < 0.0f) t0 = -bb + sq;
                        if (t0 >= 0.0f && t0 < bestLocalT) {
                            bestLocalT = t0;
                            bestLocalN = (localO + localD * t0 - sc).Normalized();
                        }
                    }
                }
                if (bestLocalT < 1e29f) {
                    t = bestLocalT;
                    normal = worldRot.Rotate(bestLocalN).Normalized();
                    hit = true;
                }
            }

            if (hit && t >= 0.0f && t < bestT) {
                bestT = t;
                best.node = const_cast<Node*>(node);
                best.distance = t;
                best.point = origin + dir * t;
                best.normal = normal;
                found = true;
            }
        }
    }

    if (found && outHit != nullptr) *outHit = best;
    return found;
}

} // namespace ge
