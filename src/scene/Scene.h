#pragma once

#include "scene/Node.h"

#include <memory>
#include <string>
#include <vector>

namespace ge {

// Owns a node tree and drives node lifecycle:
//   Start(): Awake -> Start (pre-order) for all nodes
//   FixedUpdate(fixedDt) / Update(dt) / Render(): active-in-hierarchy nodes only
//   DestroyNode(): deferred destruction processed at the end of Update()
class Scene {
public:
    explicit Scene(std::string name = "Scene");
    ~Scene();

    Scene(const Scene&) = delete;
    Scene& operator=(const Scene&) = delete;

    const std::string& Name() const { return m_name; }
    void SetName(const std::string& name) { m_name = name; }

    Node* Root() { return m_root.get(); }
    const Node* Root() const { return m_root.get(); }

    // Creates a node (default parent = Root()).
    Node* CreateNode(const std::string& name = "Node", Node* parent = nullptr);
    // Convenience: attach an already-constructed node (e.g. C++ subclass).
    Node* AddNode(std::unique_ptr<Node> node, Node* parent = nullptr);

    // Deferred destroy: node stays alive until ProcessPendingDestroy() (end of Update).
    bool DestroyNode(Node* node);
    void ProcessPendingDestroy();

    Node* FindNodeByUid(const Uid& uid) const;
    Node* FindNodeByName(const std::string& name) const;
    Node* FindNodeByPath(const std::string& path) const;
    size_t NodeCount() const;

    // ---- lifecycle ----
    void Start();
    void FixedUpdate(float fixedDt);
    void Update(float dt);
    void Render();
    // Destroys all nodes below root (fires OnDestroy), keeps root and name.
    void Clear();
    bool IsStarted() const { return m_started; }

    // Called at start of every Update: creates the default camera etc. (reserved).
    uint64_t FrameCount() const { return m_frameCount; }

private:
    friend class SceneSerializer;

    void EnsureStartedRecursive(Node* node);
    void FixedUpdateRecursive(Node* node, float fixedDt);
    void UpdateRecursive(Node* node, float dt);
    void RenderRecursive(Node* node);
    void DestroySubtree(Node* node);

    std::string m_name;
    std::unique_ptr<Node> m_root;
    // Pending destroys are tracked by Uid rather than raw Node*: a node queued here can still be
    // detached, reparented or deleted before ProcessPendingDestroy() runs (prefab sync clears
    // children, remove_child, scene reload); a raw pointer would dangle.
    std::vector<Uid> m_pendingDestroy;
    bool m_started = false;
    uint64_t m_frameCount = 0;
};

} // namespace ge
