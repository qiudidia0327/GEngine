#include "scene/Node.h"

#include "components/Component.h"
#include "scene/Scene.h"

#include <algorithm>
#include <mutex>
#include <unordered_set>

namespace ge {

namespace {
// Heap-allocated so it outlives static destruction order (nodes may be destroyed very late).
std::mutex& LiveNodesMutex() {
    static std::mutex* mutex = new std::mutex();
    return *mutex;
}
std::unordered_set<const Node*>& LiveNodes() {
    static std::unordered_set<const Node*>* set = new std::unordered_set<const Node*>();
    return *set;
}
} // namespace

Node::Node(std::string name) : m_name(std::move(name)), m_uid(Uid::Generate()) {
    std::lock_guard<std::mutex> lock(LiveNodesMutex());
    LiveNodes().insert(this);
}

Node::~Node() {
    {
        std::lock_guard<std::mutex> lock(LiveNodesMutex());
        LiveNodes().erase(this);
    }
    // Detach components so they see a valid null owner; children are destroyed by unique_ptr.
    for (auto& comp : m_components) {
        if (comp) comp->Detach();
    }
    m_components.clear();
    for (auto& child : m_children) {
        if (child) child->m_parent = nullptr;
    }
}

bool Node::IsAlive(const Node* node) {
    if (node == nullptr) return false;
    std::lock_guard<std::mutex> lock(LiveNodesMutex());
    return LiveNodes().count(node) != 0;
}

Node* Node::ChildAt(size_t index) const {
    return index < m_children.size() ? m_children[index].get() : nullptr;
}

Node* Node::AddChild(std::unique_ptr<Node> child) {
    if (!child) return nullptr;
    if (child.get() == this || child->IsAncestorOf(this)) return nullptr; // prevent cycles
    if (child->m_parent != nullptr) {
        // Reparent: the old parent is still the sole owner of the node. Release our reference
        // first, then let DetachChild hand ownership back instead of letting the temporary
        // unique_ptr destroy the node while the old parent still holds it.
        Node* oldParent = child->m_parent;
        Node* rawChild = child.get();
        child.release();
        std::unique_ptr<Node> detached = oldParent->DetachChild(rawChild);
        if (!detached) {
            child.reset(rawChild); // restore ownership if the parent link was out of sync
            return nullptr;
        }
        child = std::move(detached);
    }
    Node* raw = child.get();
    raw->SetParentInternal(this);
    raw->SetSceneRecursive(m_scene);
    m_children.push_back(std::move(child));
    // Explicitly mark the attached subtree dirty: MarkWorldDirtyRecursive() early-outs when
    // `this` was already dirty, which would leave the new child's cached world matrix stale.
    raw->MarkWorldDirtyRecursive();
    MarkWorldDirtyRecursive();
    return raw;
}

void Node::SetParentInternal(Node* parent) { m_parent = parent; }

void Node::SetSceneRecursive(Scene* scene) {
    m_scene = scene;
    for (auto& c : m_children) c->SetSceneRecursive(scene);
}

std::unique_ptr<Node> Node::DetachChild(Node* child) {
    if (child == nullptr) return nullptr;
    for (auto it = m_children.begin(); it != m_children.end(); ++it) {
        if (it->get() == child) {
            std::unique_ptr<Node> owned = std::move(*it);
            m_children.erase(it);
            owned->m_parent = nullptr;
            owned->SetSceneRecursive(nullptr);
            // The detached subtree must recompute its world matrices without the old parent.
            owned->MarkWorldDirtyRecursive();
            MarkWorldDirtyRecursive();
            return owned;
        }
    }
    return nullptr;
}

namespace {
void FireDestroyPostOrder(Node* node) {
    for (auto& c : node->ChildrenMutable()) {
        if (c) FireDestroyPostOrder(c.get());
    }
    if (node->State() != NodeState::Destroyed) {
        node->OnDestroy();
    }
}
} // namespace

bool Node::RemoveChild(Node* child) {
    std::unique_ptr<Node> owned = DetachChild(child);
    if (!owned) return false;
    FireDestroyPostOrder(owned.get());
    owned->m_state = NodeState::Destroyed;
    owned.reset();
    return true;
}

Node* Node::FindChild(const std::string& name) const {
    for (const auto& c : m_children) {
        if (c && c->Name() == name) return c.get();
    }
    return nullptr;
}

Node* Node::FindDescendant(const std::string& name) const {
    for (const auto& c : m_children) {
        if (!c) continue;
        if (c->Name() == name) return c.get();
        if (Node* found = c->FindDescendant(name)) return found;
    }
    return nullptr;
}

Node* Node::FindByUid(const Uid& uid) const {
    if (m_uid == uid) return const_cast<Node*>(this);
    for (const auto& c : m_children) {
        if (!c) continue;
        if (Node* found = c->FindByUid(uid)) return found;
    }
    return nullptr;
}

Node* Node::FindByPath(const std::string& path) const {
    if (path.empty()) return const_cast<Node*>(this);
    // Split on '/'.
    Node* current = const_cast<Node*>(this);
    size_t start = 0;
    while (start <= path.size() && current != nullptr) {
        const size_t slash = path.find('/', start);
        const std::string part =
            (slash == std::string::npos) ? path.substr(start) : path.substr(start, slash - start);
        if (part == "." || part.empty()) {
            // skip
        } else {
            Node* next = current->FindChild(part);
            if (next == nullptr) next = current->FindDescendant(part);
            current = next;
        }
        if (slash == std::string::npos) break;
        start = slash + 1;
    }
    return current;
}

bool Node::IsAncestorOf(const Node* other) const {
    const Node* cur = other;
    while (cur != nullptr) {
        if (cur == this) return true;
        cur = cur->m_parent;
    }
    return false;
}

int Node::IndexInParent() const {
    if (m_parent == nullptr) return -1;
    const auto& siblings = m_parent->m_children;
    for (size_t i = 0; i < siblings.size(); ++i) {
        if (siblings[i].get() == this) return static_cast<int>(i);
    }
    return -1;
}

bool Node::MoveChild(Node* child, int newIndex) {
    if (child == nullptr || child->m_parent != this) return false;
    const int oldIndex = child->IndexInParent();
    if (oldIndex < 0) return false;
    if (newIndex < 0) newIndex = 0;
    if (newIndex >= static_cast<int>(m_children.size())) newIndex = static_cast<int>(m_children.size()) - 1;
    if (oldIndex == newIndex) return true;
    std::unique_ptr<Node> owned = std::move(m_children[oldIndex]);
    m_children.erase(m_children.begin() + oldIndex);
    m_children.insert(m_children.begin() + newIndex, std::move(owned));
    return true;
}

size_t Node::SubtreeCount() const {
    size_t n = 1;
    for (const auto& c : m_children) {
        if (c) n += c->SubtreeCount();
    }
    return n;
}

// ---------------------------------------------------------------------------
// Transform
// ---------------------------------------------------------------------------
void Node::SetLocalTransform(const Transform& t) {
    m_transform = t;
    MarkTransformDirty();
}

void Node::SetPosition(const Vec3& p) {
    m_transform.position = p;
    MarkTransformDirty();
}

void Node::SetRotationEuler(const Vec3& eulerDegrees) {
    m_transform.rotationEuler = eulerDegrees;
    MarkTransformDirty();
}

void Node::SetScale(const Vec3& s) {
    m_transform.scale = s;
    MarkTransformDirty();
}

void Node::MarkTransformDirty() {
    m_localDirty = true;
    MarkWorldDirtyRecursive();
}

void Node::MarkWorldDirtyRecursive() {
    if (!m_worldDirty) {
        m_worldDirty = true;
        for (auto& c : m_children) {
            if (c) c->MarkWorldDirtyRecursive();
        }
    } else {
        // Even if we were already dirty, a descendant might have been marked? Not needed:
        // if this node is dirty, its world matrix is recomputed fresh including children's
        // cached dirtiness flags.
    }
}

const Mat4& Node::LocalMatrix() const {
    if (m_localDirty) {
        m_localMatrix = m_transform.LocalMatrix();
        m_localDirty = false;
    }
    return m_localMatrix;
}

const Mat4& Node::WorldMatrix() const {
    if (m_worldDirty || m_localDirty) {
        const Mat4 local = LocalMatrix();
        if (m_parent != nullptr) {
            m_worldMatrix = m_parent->WorldMatrix() * local;
        } else {
            m_worldMatrix = local;
        }
        m_worldDirty = false;
    }
    return m_worldMatrix;
}

Vec3 Node::WorldPosition() const {
    const Mat4& m = WorldMatrix();
    return {m.At(0, 3), m.At(1, 3), m.At(2, 3)};
}

// ---------------------------------------------------------------------------
// Activation
// ---------------------------------------------------------------------------
void Node::SetActive(bool active) {
    if (m_active == active) return;
    m_active = active;
}

bool Node::IsActiveInHierarchy() const {
    const Node* cur = this;
    while (cur != nullptr) {
        if (!cur->m_active) return false;
        cur = cur->m_parent;
    }
    return true;
}

// ---------------------------------------------------------------------------
// Components
// ---------------------------------------------------------------------------
Component* Node::AddComponent(std::unique_ptr<Component> component) {
    if (!component) return nullptr;
    Component* raw = component.get();
    raw->AttachTo(this);
    m_components.push_back(std::move(component));
    // Nodes that are already running get OnAttach immediately; otherwise Scene::Awake fires it.
    if (m_state == NodeState::Started) raw->OnAttach();
    return raw;
}

Component* Node::GetComponent(ComponentType type) const {
    for (const auto& c : m_components) {
        if (c && c->Type() == type) return c.get();
    }
    return nullptr;
}

bool Node::RemoveComponent(Component* component) {
    if (component == nullptr) return false;
    for (auto it = m_components.begin(); it != m_components.end(); ++it) {
        if (it->get() == component) {
            (*it)->Detach();
            m_components.erase(it);
            return true;
        }
    }
    return false;
}

void Node::MarkSubtreeForDestroy() {
    m_pendingDestroy = true;
    for (auto& c : m_children) {
        if (c) c->MarkSubtreeForDestroy();
    }
}

} // namespace ge
