#include "physics/Physics3DBindings.h"

#include "components/CharacterController3D.h"
#include "physics/Physics3D.h"
#include "scene/Node.h"
#include "scene/Scene.h"
#include "scripting/LuaApiRegistry.h"
#include "scripting/LuaVM.h"

#include <string>
#include <vector>

namespace ge {

namespace {

Node* ResolveNode(sol::optional<Node*> nodeOpt) {
    if (!nodeOpt) return nullptr;
    Node* node = *nodeOpt;
    return Node::IsAlive(node) ? node : nullptr;
}

void AddApiMeta(const std::string& name, const std::string& signature, const std::string& description,
                 std::vector<std::string> params, const std::string& returns) {
    LuaApiRegistry::Get().Add(LuaApiFunction{name, "physics3d", signature, description,
                                            std::move(params), returns});
}

} // namespace

void RegisterPhysics3DBindings(sol::table& ge, LuaVM& vm) {
    sol::table p3d = ge.create_named("physics3d");

    p3d.set_function("set_gravity", [](float x, float y, float z) {
        Physics3D::Get().SetGravity(Vec3{x, y, z});
    });

    p3d.set_function("gravity", []() {
        const Vec3 g = Physics3D::Get().Gravity();
        return std::make_tuple(g.x, g.y, g.z);
    });

    p3d.set_function("body_count", []() { return Physics3D::Get().BodyCount(); });

    p3d.set_function("clear", []() { Physics3D::Get().Clear(); });

    p3d.set_function("apply_impulse", [](sol::optional<Node*> nodeOpt, float x, float y, float z) {
        Node* node = ResolveNode(nodeOpt);
        if (node != nullptr) Physics3D::Get().ApplyImpulse(node, Vec3{x, y, z});
    });

    p3d.set_function("apply_force", [](sol::optional<Node*> nodeOpt, float x, float y, float z) {
        Node* node = ResolveNode(nodeOpt);
        if (node != nullptr) Physics3D::Get().ApplyForce(node, Vec3{x, y, z});
    });

    p3d.set_function("set_velocity", [](sol::optional<Node*> nodeOpt, float x, float y, float z) {
        Node* node = ResolveNode(nodeOpt);
        if (node != nullptr) Physics3D::Get().SetLinearVelocity(node, Vec3{x, y, z});
    });

    p3d.set_function("velocity", [](sol::optional<Node*> nodeOpt) {
        Node* node = ResolveNode(nodeOpt);
        const Vec3 v = node != nullptr ? Physics3D::Get().LinearVelocity(node) : Vec3{0, 0, 0};
        return std::make_tuple(v.x, v.y, v.z);
    });

    p3d.set_function("set_angular_velocity",
                     [](sol::optional<Node*> nodeOpt, float x, float y, float z) {
                         Node* node = ResolveNode(nodeOpt);
                         if (node != nullptr) Physics3D::Get().SetAngularVelocity(node, Vec3{x, y, z});
                     });

    p3d.set_function("mass", [](sol::optional<Node*> nodeOpt) -> float {
        Node* node = ResolveNode(nodeOpt);
        return node != nullptr ? Physics3D::Get().Mass(node) : 0.0f;
    });

    p3d.set_function("is_grounded", [](sol::optional<Node*> nodeOpt) -> bool {
        Node* node = ResolveNode(nodeOpt);
        return node != nullptr && Physics3D::Get().IsGrounded(node);
    });

    p3d.set_function("raycast",
                     [&vm](float ox, float oy, float oz, float dx, float dy, float dz,
                           sol::optional<float> maxDist, sol::optional<Node*> ignoreOpt) {
                         Scene* scene = vm.GetScene();
                         if (scene == nullptr) {
                             return std::make_tuple(static_cast<Node*>(nullptr), 0.0f, 0.0f, 0.0f,
                                                    0.0f, 0.0f, 1.0f, 0.0f);
                         }
                         Node* ignore = ResolveNode(ignoreOpt);
                         Physics3DRayHit hit;
                         const bool found = Physics3D::Get().Raycast(
                             *scene, Vec3{ox, oy, oz}, Vec3{dx, dy, dz},
                             maxDist.value_or(0.0f), &hit, ignore);
                         if (!found) {
                             return std::make_tuple(static_cast<Node*>(nullptr), 0.0f, 0.0f, 0.0f,
                                                    0.0f, 0.0f, 1.0f, 0.0f);
                         }
                         return std::make_tuple(hit.node, hit.distance, hit.point.x, hit.point.y,
                                                hit.point.z, hit.normal.x, hit.normal.y,
                                                hit.normal.z);
                     });

    p3d.set_function("move_character",
                     [](sol::optional<Node*> nodeOpt, float dx, float dy, float dz,
                        sol::optional<float> dtOpt) -> bool {
                         Node* node = ResolveNode(nodeOpt);
                         if (node == nullptr) return false;
                         return Physics3D::Get().MoveCharacter(node, Vec3{dx, dy, dz},
                                                               dtOpt.value_or(1.0f / 60.0f));
                     });

    // ---- API metadata for docs / autocomplete ----
    AddApiMeta("ge.physics3d.set_gravity", "ge.physics3d.set_gravity(x, y, z)",
               "Sets the global 3D gravity vector (m/s^2).", {"x: number", "y: number", "z: number"},
               "nil");
    AddApiMeta("ge.physics3d.gravity", "ge.physics3d.gravity()", "Returns the global gravity vector.",
               {}, "x, y, z: number");
    AddApiMeta("ge.physics3d.body_count", "ge.physics3d.body_count()",
               "Number of active 3D physics bodies.", {}, "number");
    AddApiMeta("ge.physics3d.apply_impulse", "ge.physics3d.apply_impulse(node, x, y, z)",
               "Applies a linear impulse to a dynamic rigid body.",
               {"node: Node", "x: number", "y: number", "z: number"}, "nil");
    AddApiMeta("ge.physics3d.apply_force", "ge.physics3d.apply_force(node, x, y, z)",
               "Applies a force (accumulated over the next step) to a dynamic rigid body.",
               {"node: Node", "x: number", "y: number", "z: number"}, "nil");
    AddApiMeta("ge.physics3d.set_velocity", "ge.physics3d.set_velocity(node, x, y, z)",
               "Sets the linear velocity of a dynamic rigid body.",
               {"node: Node", "x: number", "y: number", "z: number"}, "nil");
    AddApiMeta("ge.physics3d.velocity", "ge.physics3d.velocity(node)",
               "Returns the linear velocity of a body.", {"node: Node"}, "x, y, z: number");
    AddApiMeta("ge.physics3d.set_angular_velocity",
               "ge.physics3d.set_angular_velocity(node, x, y, z)",
               "Sets the angular velocity of a dynamic rigid body.",
               {"node: Node", "x: number", "y: number", "z: number"}, "nil");
    AddApiMeta("ge.physics3d.mass", "ge.physics3d.mass(node)", "Returns the mass of a body.",
               {"node: Node"}, "number");
    AddApiMeta("ge.physics3d.is_grounded", "ge.physics3d.is_grounded(node)",
               "Returns whether a character controller is grounded.", {"node: Node"}, "boolean");
    AddApiMeta("ge.physics3d.raycast",
               "ge.physics3d.raycast(ox, oy, oz, dx, dy, dz, maxDist[, ignore])",
               "Casts a ray against 3D colliders; returns node, distance, point and normal.",
               {"ox: number", "oy: number", "oz: number", "dx: number", "dy: number", "dz: number",
                "maxDist: number", "ignore: Node?"},
               "node: Node?, distance: number, px: number, py: number, pz: number, nx: number, ny: number, nz: number");
    AddApiMeta("ge.physics3d.move_character",
               "ge.physics3d.move_character(node, dx, dy, dz[, dt])",
               "Moves a capsule character with wall sliding and ground collision.",
               {"node: Node", "dx: number", "dy: number", "dz: number", "dt: number?"},
               "grounded: boolean");
}

} // namespace ge
