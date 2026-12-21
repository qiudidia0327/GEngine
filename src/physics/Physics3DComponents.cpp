#include "physics/Physics3DComponents.h"

#include "components/CharacterController3D.h"
#include "components/Collider3DComponent.h"
#include "components/ComponentRegistry.h"
#include "components/RigidBody3DComponent.h"

#include "nlohmann/json.hpp"

namespace ge {

using json = nlohmann::json;

namespace {

json Vec3ToJson(const Vec3& v) { return json::array({v.x, v.y, v.z}); }

Vec3 Vec3FromJson(const json& j, const Vec3& fallback) {
    if (!j.is_array() || j.size() < 3) return fallback;
    Vec3 v = fallback;
    if (j[0].is_number()) v.x = j[0].get<float>();
    if (j[1].is_number()) v.y = j[1].get<float>();
    if (j[2].is_number()) v.z = j[2].get<float>();
    return v;
}

} // namespace

void RegisterPhysics3DComponents(ComponentRegistry& reg) {
    // ---- RigidBody3DComponent ----
    reg.Register(
        "RigidBody3DComponent", [] { return std::make_unique<RigidBody3DComponent>(); },
        [](const Component& c, json& j) {
            const auto& rb = static_cast<const RigidBody3DComponent&>(c);
            j["bodyType"] = static_cast<int>(rb.bodyType);
            j["mass"] = rb.mass;
            j["gravityScale"] = rb.gravityScale;
            j["linearDamping"] = rb.linearDamping;
            j["angularDamping"] = rb.angularDamping;
            j["fixedRotation"] = rb.fixedRotation;
            j["useGravity"] = rb.useGravity;
        },
        [](Component& c, const json& j) {
            auto& rb = static_cast<RigidBody3DComponent&>(c);
            rb.bodyType = static_cast<BodyType3D>(j.value("bodyType", static_cast<int>(rb.bodyType)));
            rb.mass = j.value("mass", rb.mass);
            rb.gravityScale = j.value("gravityScale", rb.gravityScale);
            rb.linearDamping = j.value("linearDamping", rb.linearDamping);
            rb.angularDamping = j.value("angularDamping", rb.angularDamping);
            rb.fixedRotation = j.value("fixedRotation", rb.fixedRotation);
            rb.useGravity = j.value("useGravity", rb.useGravity);
        });

    // ---- BoxCollider3D ----
    reg.Register(
        "BoxCollider3D", [] { return std::make_unique<BoxCollider3D>(); },
        [](const Component& c, json& j) {
            const auto& col = static_cast<const BoxCollider3D&>(c);
            j["offset"] = Vec3ToJson(col.offset);
            j["halfExtents"] = Vec3ToJson(col.halfExtents);
            j["trigger"] = col.trigger;
            j["friction"] = col.friction;
            j["restitution"] = col.restitution;
            j["category"] = static_cast<int>(col.category);
            j["mask"] = static_cast<int>(col.mask);
        },
        [](Component& c, const json& j) {
            auto& col = static_cast<BoxCollider3D&>(c);
            if (j.contains("offset")) col.offset = Vec3FromJson(j["offset"], col.offset);
            if (j.contains("halfExtents")) col.halfExtents = Vec3FromJson(j["halfExtents"], col.halfExtents);
            col.trigger = j.value("trigger", col.trigger);
            col.friction = j.value("friction", col.friction);
            col.restitution = j.value("restitution", col.restitution);
            col.category = static_cast<uint32_t>(j.value("category", static_cast<int>(col.category)));
            col.mask = static_cast<uint32_t>(j.value("mask", static_cast<int>(col.mask)));
        });

    // ---- SphereCollider3D ----
    reg.Register(
        "SphereCollider3D", [] { return std::make_unique<SphereCollider3D>(); },
        [](const Component& c, json& j) {
            const auto& col = static_cast<const SphereCollider3D&>(c);
            j["offset"] = Vec3ToJson(col.offset);
            j["radius"] = col.radius;
            j["trigger"] = col.trigger;
            j["friction"] = col.friction;
            j["restitution"] = col.restitution;
            j["category"] = static_cast<int>(col.category);
            j["mask"] = static_cast<int>(col.mask);
        },
        [](Component& c, const json& j) {
            auto& col = static_cast<SphereCollider3D&>(c);
            if (j.contains("offset")) col.offset = Vec3FromJson(j["offset"], col.offset);
            col.radius = j.value("radius", col.radius);
            col.trigger = j.value("trigger", col.trigger);
            col.friction = j.value("friction", col.friction);
            col.restitution = j.value("restitution", col.restitution);
            col.category = static_cast<uint32_t>(j.value("category", static_cast<int>(col.category)));
            col.mask = static_cast<uint32_t>(j.value("mask", static_cast<int>(col.mask)));
        });

    // ---- CapsuleCollider3D ----
    reg.Register(
        "CapsuleCollider3D", [] { return std::make_unique<CapsuleCollider3D>(); },
        [](const Component& c, json& j) {
            const auto& col = static_cast<const CapsuleCollider3D&>(c);
            j["offset"] = Vec3ToJson(col.offset);
            j["radius"] = col.radius;
            j["height"] = col.height;
            j["trigger"] = col.trigger;
            j["friction"] = col.friction;
            j["restitution"] = col.restitution;
            j["category"] = static_cast<int>(col.category);
            j["mask"] = static_cast<int>(col.mask);
        },
        [](Component& c, const json& j) {
            auto& col = static_cast<CapsuleCollider3D&>(c);
            if (j.contains("offset")) col.offset = Vec3FromJson(j["offset"], col.offset);
            col.radius = j.value("radius", col.radius);
            col.height = j.value("height", col.height);
            col.trigger = j.value("trigger", col.trigger);
            col.friction = j.value("friction", col.friction);
            col.restitution = j.value("restitution", col.restitution);
            col.category = static_cast<uint32_t>(j.value("category", static_cast<int>(col.category)));
            col.mask = static_cast<uint32_t>(j.value("mask", static_cast<int>(col.mask)));
        });

    // ---- CharacterController3D ----
    reg.Register(
        "CharacterController3D", [] { return std::make_unique<CharacterController3D>(); },
        [](const Component& c, json& j) {
            const auto& cc = static_cast<const CharacterController3D&>(c);
            j["speed"] = cc.speed;
            j["jumpSpeed"] = cc.jumpSpeed;
            j["gravity"] = cc.gravity;
            j["radius"] = cc.radius;
            j["height"] = cc.height;
            j["stepOffset"] = cc.stepOffset;
        },
        [](Component& c, const json& j) {
            auto& cc = static_cast<CharacterController3D&>(c);
            cc.speed = j.value("speed", cc.speed);
            cc.jumpSpeed = j.value("jumpSpeed", cc.jumpSpeed);
            cc.gravity = j.value("gravity", cc.gravity);
            cc.radius = j.value("radius", cc.radius);
            cc.height = j.value("height", cc.height);
            cc.stepOffset = j.value("stepOffset", cc.stepOffset);
        });
}

} // namespace ge
