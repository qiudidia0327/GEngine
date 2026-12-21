#include "scene/Scene.h"

#include "components/Component.h"
#include "core/ErrorCode.h"
#include "log/Logger.h"

#include <algorithm>

namespace ge {

Scene::Scene(std::string name) : m_name(std::move(name)) {
    m_root = std::make_unique<Node>(m_name);
    m_root->m_scene = this;
}

Scene::~Scene() {
    // Fire OnDestroy for the whole tree before destruction.
    if (m_root) {
        DestroySubtree(m_root.get());
    }
}

Node* Scene::CreateNode(const std::string& name, Node* parent) {
    auto node = std::make_unique<Node>(name);
    return AddNode(std::move(node), parent);
}

Node* Scene::AddNode(std::unique_ptr<Node> node, Node* parent) {
    if (!node) return nullptr;
    Node* target = parent != nullptr ? parent : m_root.get();
    Node* raw = target->AddChild(std::move(node));
    return raw;
}

bool Scene::DestroyNode(Node* node) {
    if (node == nullptr) return false;
    if (node == m_root.get()) {
        GE_WARN("scene", ErrorCode::InvalidArgument, "Cannot destroy the scene root node");
        return false;
    }
    if (node->GetScene() != this) return false;
    if (!node->m_pendingDestroy) {
        node->MarkSubtreeForDestroy();
        m_pendingDestroy.push_back(node->Id());
    }
    return true;
}

void Scene::DestroySubtree(Node* node) {
    if (node == nullptr) return;
    for (auto& c : node->ChildrenMutable()) {
        if (c) DestroySubtree(c.get());
    }
    for (auto& comp : node->m_components) {
        if (comp) comp->Detach();
    }
    node->m_components.clear();
    if (node->m_state != NodeState::Destroyed) {
        node->OnDestroy();
        node->m_state = NodeState::Destroyed;
    }
}

void Scene::ProcessPendingDestroy() {
    if (m_pendingDestroy.empty()) return;
    auto pending = std::move(m_pendingDestroy);
    m_pendingDestroy.clear();
    for (const Uid& uid : pending) {
        Node* node = FindNodeByUid(uid);
        if (node == nullptr || node == m_root.get() || node->m_parent == nullptr) continue;
        // Skip nodes whose ancestor is also pending (they were destroyed with the ancestor).
        Node* cur = node->m_parent;
        bool ancestorPending = false;
        while (cur != nullptr) {
            if (cur->m_pendingDestroy) {
                ancestorPending = true;
                break;
            }
            cur = cur->m_parent;
        }
        if (ancestorPending) continue;
        std::unique_ptr<Node> owned = node->m_parent->DetachChild(node);
        if (!owned) continue;
        DestroySubtree(owned.get());
        owned.reset();
    }
}

Node* Scene::FindNodeByUid(const Uid& uid) const {
    return m_root ? m_root->FindByUid(uid) : nullptr;
}

Node* Scene::FindNodeByName(const std::string& name) const {
    return m_root ? m_root->FindDescendant(name) : nullptr;
}

Node* Scene::FindNodeByPath(const std::string& path) const {
    return m_root ? m_root->FindByPath(path) : nullptr;
}

size_t Scene::NodeCount() const { return m_root ? m_root->SubtreeCount() : 0; }

// ---------------------------------------------------------------------------
// Lifecycle
// ---------------------------------------------------------------------------
void Scene::EnsureStartedRecursive(Node* node) {
    if (node == nullptr) return;
    if (node->m_state == NodeState::Created) {
        node->OnAwake();
        for (auto& comp : node->m_components) {
            if (comp && comp->IsEnabled()) comp->OnAttach();
        }
        node->m_state = NodeState::AwakeDone;
    }
    if (node->m_state == NodeState::AwakeDone) {
        node->OnStart();
        node->m_state = NodeState::Started;
    }
    // Snapshot the child count: OnAwake/OnStart callbacks may spawn children (vector realloc).
    const size_t count = node->ChildrenMutable().size();
    for (size_t i = 0; i < count && i < node->ChildrenMutable().size(); ++i) {
        Node* c = node->ChildrenMutable()[i].get();
        if (c) EnsureStartedRecursive(c);
    }
}

void Scene::Start() {
    m_started = true;
    if (m_root) EnsureStartedRecursive(m_root.get());
}

void Scene::FixedUpdateRecursive(Node* node, float fixedDt) {
    if (node == nullptr || !node->m_active) return;
    EnsureStartedRecursive(node);
    node->OnFixedUpdate(fixedDt);
    // Index loop with a snapshot count: callbacks may add/remove components on this node.
    const size_t compCount = node->m_components.size();
    for (size_t i = 0; i < compCount && i < node->m_components.size(); ++i) {
        Component* comp = node->m_components[i].get();
        if (comp && comp->IsEnabled()) comp->OnFixedUpdate(fixedDt);
    }
    // Snapshot the child count so fixed-update callbacks may safely spawn children.
    const size_t count = node->ChildrenMutable().size();
    for (size_t i = 0; i < count && i < node->ChildrenMutable().size(); ++i) {
        Node* c = node->ChildrenMutable()[i].get();
        if (c) FixedUpdateRecursive(c, fixedDt);
    }
}

void Scene::FixedUpdate(float fixedDt) {
    if (!m_started) Start();
    if (m_root) FixedUpdateRecursive(m_root.get(), fixedDt);
}

void Scene::UpdateRecursive(Node* node, float dt) {
    if (node == nullptr || !node->m_active) return;
    EnsureStartedRecursive(node);
    node->OnUpdate(dt);
    // Index loop with a snapshot count: callbacks may add/remove components on this node.
    const size_t compCount = node->m_components.size();
    for (size_t i = 0; i < compCount && i < node->m_components.size(); ++i) {
        Component* comp = node->m_components[i].get();
        if (comp && comp->IsEnabled()) comp->OnUpdate(dt);
    }
    // Iterate over a snapshot count so children added during update are still visited next frame.
    const size_t count = node->ChildrenMutable().size();
    for (size_t i = 0; i < count && i < node->ChildrenMutable().size(); ++i) {
        Node* child = node->ChildrenMutable()[i].get();
        if (child && !child->m_pendingDestroy) UpdateRecursive(child, dt);
    }
}

void Scene::Update(float dt) {
    if (!m_started) Start();
    ++m_frameCount;
    if (m_root) UpdateRecursive(m_root.get(), dt);
    ProcessPendingDestroy();
}

void Scene::RenderRecursive(Node* node) {
    if (node == nullptr || !node->m_active) return;
    node->OnRender();
    // Snapshot the child count: render hooks may spawn nodes (vector realloc).
    const size_t count = node->ChildrenMutable().size();
    for (size_t i = 0; i < count && i < node->ChildrenMutable().size(); ++i) {
        Node* c = node->ChildrenMutable()[i].get();
        if (c) RenderRecursive(c);
    }
}

void Scene::Render() {
    if (m_root) RenderRecursive(m_root.get());
}

void Scene::Clear() {
    if (!m_root) return;
    auto children = std::move(m_root->ChildrenMutable());
    m_root->ChildrenMutable().clear();
    for (auto& c : children) {
        if (!c) continue;
        c->m_parent = nullptr;
        c->SetSceneRecursive(nullptr);
        DestroySubtree(c.get());
        c.reset();
    }
    m_pendingDestroy.clear();
    m_started = false;
    m_frameCount = 0;
    m_root->m_state = NodeState::Created;
}

} // namespace ge
