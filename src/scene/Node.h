#pragma once

#include "components/Component.h"
#include "math/Math.h"
#include "scene/Transform.h"
#include "scene/Uid.h"

#include <memory>
#include <string>
#include <vector>

namespace ge {

class Scene;

// Lifecycle states driven by Scene traversal.
enum class NodeState : int {
    Created = 0,
    AwakeDone = 1,
    Started = 2,
    Destroyed = 3,
};

// Scene graph node with local transform, hierarchy and lifecycle hooks.
// Lifecycle order: Awake -> Start -> FixedUpdate -> Update -> Render.
class Node {
public:
    explicit Node(std::string name = "Node");
    virtual ~Node();

    // True while `node` points at a live Node. Script bindings use this to reject stale handles
    // (e.g. a Lua variable still referencing a node destroyed by ge.destroy_node) instead of
    // dereferencing freed memory.
    static bool IsAlive(const Node* node);

    Node(const Node&) = delete;
    Node& operator=(const Node&) = delete;

    // ---- identity ----
    const std::string& Name() const { return m_name; }
    void SetName(const std::string& name) { m_name = name; }
    const Uid& Id() const { return m_uid; }
    void SetId(const Uid& uid) { m_uid = uid; }
    // Node kind name used by serialization / editor (default "Node").
    const std::string& Kind() const { return m_kind; }
    void SetKind(const std::string& kind) { m_kind = kind; }

    // ---- hierarchy ----
    Node* Parent() const { return m_parent; }
    const std::vector<std::unique_ptr<Node>>& Children() const { return m_children; }
    std::vector<std::unique_ptr<Node>>& ChildrenMutable() { return m_children; }
    size_t ChildCount() const { return m_children.size(); }
    Node* ChildAt(size_t index) const;

    Node* AddChild(std::unique_ptr<Node> child);
    // Detaches a direct child without destroying it.
    std::unique_ptr<Node> DetachChild(Node* child);
    // Detaches and destroys a direct child (fires OnDestroy hooks).
    bool RemoveChild(Node* child);
    Node* FindChild(const std::string& name) const;                 // direct children
    Node* FindDescendant(const std::string& name) const;            // recursive pre-order
    Node* FindByUid(const Uid& uid) const;                          // recursive
    Node* FindByPath(const std::string& path) const;                // "A/B/C" relative to this
    bool IsAncestorOf(const Node* other) const;
    int IndexInParent() const;
    bool MoveChild(Node* child, int newIndex);

    Scene* GetScene() const { return m_scene; }
    bool IsInTree() const { return m_parent != nullptr || m_scene != nullptr; }
    size_t SubtreeCount() const;

    // ---- transform ----
    Transform& LocalTransform() { return m_transform; }
    const Transform& LocalTransform() const { return m_transform; }
    void SetLocalTransform(const Transform& t);
    void SetPosition(const Vec3& p);
    void SetRotationEuler(const Vec3& eulerDegrees);
    void SetScale(const Vec3& s);
    Vec3 Position() const { return m_transform.position; }
    Vec3 RotationEuler() const { return m_transform.rotationEuler; }
    Vec3 Scale() const { return m_transform.scale; }

    const Mat4& LocalMatrix() const;
    const Mat4& WorldMatrix() const;
    Vec3 WorldPosition() const;
    void MarkTransformDirty();
    void MarkWorldDirtyRecursive();

    // ---- activation / flags ----
    bool IsActiveSelf() const { return m_active; }
    void SetActive(bool active);
    bool IsActiveInHierarchy() const;
    bool IsPendingDestroy() const { return m_pendingDestroy; }

    // ---- lifecycle ----
    NodeState State() const { return m_state; }
    bool IsStarted() const { return m_state == NodeState::Started; }

    // Script binding (path relative to project root, empty if none).
    const std::string& ScriptPath() const { return m_scriptPath; }
    void SetScriptPath(const std::string& path) { m_scriptPath = path; }

    // Prefab source link (non-empty on the root of a prefab instance; empty otherwise).
    const std::string& PrefabPath() const { return m_prefabPath; }
    void SetPrefabPath(const std::string& path) { m_prefabPath = path; }
    // Baseline template snapshot (per-node comparable JSON map) captured at instantiate/sync
    // time; used to distinguish per-instance overrides from template updates.
    const std::string& PrefabBaseJson() const { return m_prefabBaseJson; }
    void SetPrefabBaseJson(const std::string& json) { m_prefabBaseJson = json; }

    // ---- components (stage 5) ----
    Component* AddComponent(std::unique_ptr<Component> component);
    template <typename T>
    T* AddComponent(std::unique_ptr<T> component) {
        T* raw = component.get();
        if (AddComponent(std::unique_ptr<Component>(std::move(component))) != nullptr) return raw;
        return nullptr;
    }
    Component* GetComponent(ComponentType type) const;
    template <typename T>
    T* GetComponent() const {
        for (const auto& c : m_components) {
            if (!c) continue;
            if (T* typed = dynamic_cast<T*>(c.get())) return typed;
        }
        return nullptr;
    }
    bool RemoveComponent(Component* component);
    const std::vector<std::unique_ptr<Component>>& Components() const { return m_components; }

    // ---- virtual hooks (overridable by C++ subclasses; scripts hook in via ScriptRuntime) ----
    virtual void OnAwake() {}
    virtual void OnStart() {}
    virtual void OnFixedUpdate(float fixedDt) { (void)fixedDt; }
    virtual void OnUpdate(float dt) { (void)dt; }
    virtual void OnRender() {}
    virtual void OnDestroy() {}

private:
    friend class Scene;
    friend class SceneSerializer;

    void SetParentInternal(Node* parent);
    void SetSceneRecursive(Scene* scene);
    void MarkSubtreeForDestroy();

    std::string m_name;
    std::string m_kind = "Node";
    Uid m_uid;
    Node* m_parent = nullptr;
    Scene* m_scene = nullptr;
    std::vector<std::unique_ptr<Node>> m_children;
    Transform m_transform;
    mutable Mat4 m_localMatrix;
    mutable Mat4 m_worldMatrix;
    mutable bool m_localDirty = true;
    mutable bool m_worldDirty = true;
    bool m_active = true;
    bool m_pendingDestroy = false;
    NodeState m_state = NodeState::Created;
    std::string m_scriptPath;
    std::string m_prefabPath;
    std::string m_prefabBaseJson;
    std::vector<std::unique_ptr<Component>> m_components;
};

} // namespace ge
