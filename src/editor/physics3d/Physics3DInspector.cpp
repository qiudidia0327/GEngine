// GEngine 4.0 3D physics component inspectors.
// Registered through RegisterComponentInspector; edits are undoable via
// ctx.sceneEditor->ApplyComponentJson(node, &component, before, after, desc).

#include "physics/Physics3DEditor.h"

#include "components/CharacterController3D.h"
#include "components/Collider3DComponent.h"
#include "components/ComponentRegistry.h"
#include "components/RigidBody3DComponent.h"
#include "editor/i18n/I18n.h"
#include "editor/panels/ComponentInspectorRegistry.h"
#include "editor/scene_editor/SceneEditor.h"
#include "editor/shell/EditorContext.h"
#include "editor/shell/EditorShell.h"
#include "physics/Physics3D.h"
#include "scene/Node.h"

#include "imgui.h"
#include "nlohmann/json.hpp"

#include <cstdio>
#include <string>

namespace ge::editor {

namespace {

// Shared drag-edit undo state (only one inspector widget is active at a time).
struct InspectorUndo {
    Component* lastComponent = nullptr;
    bool editing = false;
    nlohmann::json before;

    void Reset(Component* component) {
        if (lastComponent != component) {
            lastComponent = component;
            editing = false;
        }
    }
    void Begin(Component& component, const ComponentRegistry& registry) {
        if (!editing) before = registry.ToJson(component);
    }
    void End(EditorContext& ctx, Node* node, Component& component, const char* desc) {
        if (!ImGui::IsItemDeactivatedAfterEdit()) return;
        editing = false;
        const nlohmann::json after = ComponentRegistry::Get().ToJson(component);
        if (after != before && ctx.sceneEditor != nullptr) {
            ctx.sceneEditor->ApplyComponentJson(node, &component, before, after, desc);
        }
    }
};

void DrawVec3Row(const char* label, Vec3& value, float speed, InspectorUndo& undo,
                 EditorContext& ctx, Node* node, Component& component, const char* desc) {
    float v[3] = {value.x, value.y, value.z};
    undo.Begin(component, ComponentRegistry::Get());
    if (ImGui::DragFloat3(label, v, speed, 0.0f, 0.0f, "%.3f")) {
        value = Vec3{v[0], v[1], v[2]};
        undo.editing = true;
    }
    undo.End(ctx, node, component, desc);
}

void DrawFloatRow(const char* label, float& value, float speed, InspectorUndo& undo,
                  EditorContext& ctx, Node* node, Component& component, const char* desc,
                  float minValue = 0.0f) {
    undo.Begin(component, ComponentRegistry::Get());
    if (ImGui::DragFloat(label, &value, speed, minValue, 0.0f, "%.3f")) undo.editing = true;
    undo.End(ctx, node, component, desc);
}

void DrawIntRow(const char* label, uint32_t& value, InspectorUndo& undo, EditorContext& ctx,
                Node* node, Component& component, const char* desc) {
    int v = static_cast<int>(value);
    undo.Begin(component, ComponentRegistry::Get());
    if (ImGui::DragInt(label, &v, 1.0f, 0, 0x7FFFFFFF)) {
        value = static_cast<uint32_t>(v);
        undo.editing = true;
    }
    undo.End(ctx, node, component, desc);
}

void DrawCheckboxRow(const char* label, bool& value, EditorContext& ctx, Node* node,
                     Component& component, const char* desc) {
    const nlohmann::json before = ComponentRegistry::Get().ToJson(component);
    if (ImGui::Checkbox(label, &value)) {
        const nlohmann::json after = ComponentRegistry::Get().ToJson(component);
        if (after != before && ctx.sceneEditor != nullptr) {
            ctx.sceneEditor->ApplyComponentJson(node, &component, before, after, desc);
        }
    }
}

bool DrawRigidBodyInspector(EditorContext& ctx, Node* node, Component& component) {
    auto* rb = dynamic_cast<RigidBody3DComponent*>(&component);
    if (rb == nullptr) return false;
    static InspectorUndo undo;
    undo.Reset(&component);
    const ComponentRegistry& registry = ComponentRegistry::Get();

    const char* types[] = {tr("phys3d.body_static").c_str(), tr("phys3d.body_dynamic").c_str(),
                           tr("phys3d.body_kinematic").c_str()};
    int type = static_cast<int>(rb->bodyType);
    const nlohmann::json beforeType = registry.ToJson(component);
    if (ImGui::Combo(tr("phys3d.body_type").c_str(), &type, types, 3)) {
        rb->bodyType = static_cast<BodyType3D>(type);
        const nlohmann::json afterType = registry.ToJson(component);
        if (afterType != beforeType && ctx.sceneEditor != nullptr) {
            ctx.sceneEditor->ApplyComponentJson(node, &component, beforeType, afterType,
                                                 "Edit RigidBody3D");
        }
    }

    DrawFloatRow(tr("phys3d.mass").c_str(), rb->mass, 0.1f, undo, ctx, node, component,
                  "Edit RigidBody3D", 0.001f);
    DrawFloatRow(tr("phys3d.gravity_scale").c_str(), rb->gravityScale, 0.05f, undo, ctx, node,
                  component, "Edit RigidBody3D");
    DrawFloatRow(tr("phys3d.linear_damping").c_str(), rb->linearDamping, 0.01f, undo, ctx, node,
                  component, "Edit RigidBody3D");
    DrawFloatRow(tr("phys3d.angular_damping").c_str(), rb->angularDamping, 0.01f, undo, ctx, node,
                  component, "Edit RigidBody3D");
    DrawCheckboxRow(tr("phys3d.fixed_rotation").c_str(), rb->fixedRotation, ctx, node, component,
                    "Edit RigidBody3D");
    DrawCheckboxRow(tr("phys3d.use_gravity").c_str(), rb->useGravity, ctx, node, component,
                    "Edit RigidBody3D");

    const Vec3 v = Physics3D::Get().LinearVelocity(node);
    ImGui::TextDisabled("%s: %.3f, %.3f, %.3f", tr("phys3d.velocity").c_str(), v.x, v.y, v.z);
    return true;
}

bool DrawBoxColliderInspector(EditorContext& ctx, Node* node, Component& component) {
    auto* col = dynamic_cast<BoxCollider3D*>(&component);
    if (col == nullptr) return false;
    static InspectorUndo undo;
    undo.Reset(&component);

    DrawVec3Row(tr("phys3d.offset").c_str(), col->offset, 0.05f, undo, ctx, node, component,
                "Edit BoxCollider3D");
    DrawVec3Row(tr("phys3d.half_extents").c_str(), col->halfExtents, 0.05f, undo, ctx, node,
                component, "Edit BoxCollider3D");
    DrawCheckboxRow(tr("phys3d.trigger").c_str(), col->trigger, ctx, node, component,
                    "Edit BoxCollider3D");
    DrawFloatRow(tr("phys3d.friction").c_str(), col->friction, 0.01f, undo, ctx, node, component,
                 "Edit BoxCollider3D");
    DrawFloatRow(tr("phys3d.restitution").c_str(), col->restitution, 0.01f, undo, ctx, node,
                 component, "Edit BoxCollider3D");
    DrawIntRow(tr("phys3d.category").c_str(), col->category, undo, ctx, node, component,
               "Edit BoxCollider3D");
    DrawIntRow(tr("phys3d.mask").c_str(), col->mask, undo, ctx, node, component,
               "Edit BoxCollider3D");
    return true;
}

bool DrawSphereColliderInspector(EditorContext& ctx, Node* node, Component& component) {
    auto* col = dynamic_cast<SphereCollider3D*>(&component);
    if (col == nullptr) return false;
    static InspectorUndo undo;
    undo.Reset(&component);

    DrawVec3Row(tr("phys3d.offset").c_str(), col->offset, 0.05f, undo, ctx, node, component,
                "Edit SphereCollider3D");
    DrawFloatRow(tr("phys3d.radius").c_str(), col->radius, 0.05f, undo, ctx, node, component,
                 "Edit SphereCollider3D", 0.001f);
    DrawCheckboxRow(tr("phys3d.trigger").c_str(), col->trigger, ctx, node, component,
                    "Edit SphereCollider3D");
    DrawFloatRow(tr("phys3d.friction").c_str(), col->friction, 0.01f, undo, ctx, node, component,
                 "Edit SphereCollider3D");
    DrawFloatRow(tr("phys3d.restitution").c_str(), col->restitution, 0.01f, undo, ctx, node,
                 component, "Edit SphereCollider3D");
    DrawIntRow(tr("phys3d.category").c_str(), col->category, undo, ctx, node, component,
               "Edit SphereCollider3D");
    DrawIntRow(tr("phys3d.mask").c_str(), col->mask, undo, ctx, node, component,
               "Edit SphereCollider3D");
    return true;
}

bool DrawCapsuleColliderInspector(EditorContext& ctx, Node* node, Component& component) {
    auto* col = dynamic_cast<CapsuleCollider3D*>(&component);
    if (col == nullptr) return false;
    static InspectorUndo undo;
    undo.Reset(&component);

    DrawVec3Row(tr("phys3d.offset").c_str(), col->offset, 0.05f, undo, ctx, node, component,
                "Edit CapsuleCollider3D");
    DrawFloatRow(tr("phys3d.radius").c_str(), col->radius, 0.05f, undo, ctx, node, component,
                 "Edit CapsuleCollider3D", 0.001f);
    DrawFloatRow(tr("phys3d.height").c_str(), col->height, 0.05f, undo, ctx, node, component,
                 "Edit CapsuleCollider3D", 0.001f);
    DrawCheckboxRow(tr("phys3d.trigger").c_str(), col->trigger, ctx, node, component,
                    "Edit CapsuleCollider3D");
    DrawFloatRow(tr("phys3d.friction").c_str(), col->friction, 0.01f, undo, ctx, node, component,
                 "Edit CapsuleCollider3D");
    DrawFloatRow(tr("phys3d.restitution").c_str(), col->restitution, 0.01f, undo, ctx, node,
                 component, "Edit CapsuleCollider3D");
    DrawIntRow(tr("phys3d.category").c_str(), col->category, undo, ctx, node, component,
               "Edit CapsuleCollider3D");
    DrawIntRow(tr("phys3d.mask").c_str(), col->mask, undo, ctx, node, component,
               "Edit CapsuleCollider3D");
    return true;
}

bool DrawCharacterControllerInspector(EditorContext& ctx, Node* node, Component& component) {
    auto* cc = dynamic_cast<CharacterController3D*>(&component);
    if (cc == nullptr) return false;
    static InspectorUndo undo;
    undo.Reset(&component);

    DrawFloatRow(tr("phys3d.speed").c_str(), cc->speed, 0.1f, undo, ctx, node, component,
                 "Edit CharacterController3D");
    DrawFloatRow(tr("phys3d.jump_speed").c_str(), cc->jumpSpeed, 0.1f, undo, ctx, node, component,
                 "Edit CharacterController3D");
    DrawFloatRow(tr("phys3d.gravity").c_str(), cc->gravity, 0.1f, undo, ctx, node, component,
                 "Edit CharacterController3D");
    DrawFloatRow(tr("phys3d.radius").c_str(), cc->radius, 0.02f, undo, ctx, node, component,
                 "Edit CharacterController3D", 0.001f);
    DrawFloatRow(tr("phys3d.height").c_str(), cc->height, 0.05f, undo, ctx, node, component,
                 "Edit CharacterController3D", 0.001f);
    DrawFloatRow(tr("phys3d.step_offset").c_str(), cc->stepOffset, 0.02f, undo, ctx, node,
                 component, "Edit CharacterController3D");
    ImGui::TextDisabled("%s: %s", tr("phys3d.grounded").c_str(), cc->grounded ? "true" : "false");
    ImGui::TextDisabled("%s: %.3f, %.3f, %.3f", tr("phys3d.velocity").c_str(), cc->velocity.x,
                       cc->velocity.y, cc->velocity.z);
    return true;
}

} // namespace

void RegisterPhysics3DEditorHooks(EditorShell& shell) {
    (void)shell;
    RegisterComponentInspector("RigidBody3DComponent", &DrawRigidBodyInspector);
    RegisterComponentInspector("BoxCollider3D", &DrawBoxColliderInspector);
    RegisterComponentInspector("SphereCollider3D", &DrawSphereColliderInspector);
    RegisterComponentInspector("CapsuleCollider3D", &DrawCapsuleColliderInspector);
    RegisterComponentInspector("CharacterController3D", &DrawCharacterControllerInspector);
}

} // namespace ge::editor
