#include "editor/scene_editor/SceneEditor.h"

#include "components/AudioSourceComponent.h"
#include "components/Collider2D.h"
#include "components/ComponentRegistry.h"
#include "components/MeshComponent.h"
#include "components/RigidBody2DComponent.h"
#include "components/SpriteComponent.h"
#include "core/ErrorCode.h"
#include "editor/shell/EditorContext.h"
#include "log/Logger.h"
#include "platform/FileSystem.h"
#include "platform/Paths.h"
#include "scene/Node.h"
#include "scene/Prefab.h"
#include "scene/Scene.h"
#include "scene/SceneModule.h"
#include "scene/SceneSerializer.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>

namespace ge::editor {

namespace {

Node* ResolveNode(Scene* scene, const Uid& uid) {
    if (scene == nullptr || uid.Empty()) return nullptr;
    return scene->FindNodeByUid(uid);
}

Component* FindComponentByClassIndex(Node* node, const std::string& className, int classIndex) {
    if (node == nullptr || classIndex < 0) return nullptr;
    int seen = 0;
    for (const auto& comp : node->Components()) {
        if (!comp || comp->ClassName() != className) continue;
        if (seen == classIndex) return comp.get();
        ++seen;
    }
    return nullptr;
}

int ComponentClassIndex(const Node* node, const Component* component) {
    if (node == nullptr || component == nullptr) return -1;
    int seen = 0;
    for (const auto& comp : node->Components()) {
        if (!comp) continue;
        if (comp.get() == component) return seen;
        if (comp->ClassName() == component->ClassName()) ++seen;
    }
    return -1;
}

int ComponentCountOfClass(const Node* node, const std::string& className) {
    int count = 0;
    if (node == nullptr) return 0;
    for (const auto& comp : node->Components()) {
        if (comp && comp->ClassName() == className) ++count;
    }
    return count;
}

// ---------------------------------------------------------------------------
// Undoable commands (resolve nodes/components by Uid / class index so redo can
// re-create nodes/components without dangling pointers).
// ---------------------------------------------------------------------------
class AddNodeCommand : public ICommand {
public:
    AddNodeCommand(SceneEditor* editor, Scene* scene, const Uid& parentUid, std::string name)
        : m_editor(editor), m_scene(scene), m_parentUid(parentUid), m_name(std::move(name)) {}

    void Execute() override {
        Node* parent = ResolveNode(m_scene, m_parentUid);
        if (parent == nullptr) return;
        auto owned = std::make_unique<Node>(m_name);
        if (m_uid.IsValid()) owned->SetId(m_uid); // keep the same Uid across undo/redo
        m_node = m_scene->AddNode(std::move(owned), parent);
        if (m_node != nullptr) m_uid = m_node->Id();
        if (m_editor != nullptr) m_editor->ValidateSelection();
    }

    void Undo() override {
        Node* node = ResolveNode(m_scene, m_uid);
        if (node != nullptr && node->Parent() != nullptr) {
            node->Parent()->RemoveChild(node); // destroys the node
        }
        m_node = nullptr;
        if (m_editor != nullptr) m_editor->ValidateSelection();
    }

    std::string Name() const override { return "Add Node"; }
    Node* CreatedNode() const { return m_node; }

private:
    SceneEditor* m_editor;
    Scene* m_scene;
    Uid m_parentUid;
    std::string m_name;
    Uid m_uid;
    Node* m_node = nullptr;
};

class RemoveNodeCommand : public ICommand {
public:
    RemoveNodeCommand(SceneEditor* editor, Scene* scene, Node* node)
        : m_editor(editor), m_scene(scene) {
        m_uid = node->Id();
        if (node->Parent() != nullptr) {
            m_parentUid = node->Parent()->Id();
            m_index = node->IndexInParent();
        }
    }

    void Execute() override {
        Node* node = ResolveNode(m_scene, m_uid);
        if (node == nullptr || node->Parent() == nullptr) return;
        Node* parent = node->Parent();
        m_parentUid = parent->Id();
        m_index = node->IndexInParent();
        m_owned = parent->DetachChild(node);
        if (m_editor != nullptr) m_editor->ValidateSelection();
    }

    void Undo() override {
        Node* parent = ResolveNode(m_scene, m_parentUid);
        if (parent == nullptr || !m_owned) return;
        Node* raw = m_owned.get();
        parent->AddChild(std::move(m_owned));
        if (m_index >= 0) parent->MoveChild(raw, m_index);
        if (m_editor != nullptr) m_editor->ValidateSelection();
    }

    std::string Name() const override { return "Delete Node"; }

private:
    SceneEditor* m_editor;
    Scene* m_scene;
    Uid m_uid;
    Uid m_parentUid;
    int m_index = -1;
    std::unique_ptr<Node> m_owned;
};

class RenameNodeCommand : public ICommand {
public:
    RenameNodeCommand(SceneEditor* editor, Scene* scene, const Uid& uid, std::string oldName,
                      std::string newName)
        : m_editor(editor), m_scene(scene), m_uid(uid), m_oldName(std::move(oldName)),
          m_newName(std::move(newName)) {}

    void Execute() override {
        if (Node* node = ResolveNode(m_scene, m_uid)) node->SetName(m_newName);
    }
    void Undo() override {
        if (Node* node = ResolveNode(m_scene, m_uid)) node->SetName(m_oldName);
    }
    std::string Name() const override { return "Rename Node"; }

private:
    SceneEditor* m_editor;
    Scene* m_scene;
    Uid m_uid;
    std::string m_oldName;
    std::string m_newName;
};

class SetScriptPathCommand : public ICommand {
public:
    SetScriptPathCommand(Scene* scene, const Uid& uid, std::string oldPath, std::string newPath)
        : m_scene(scene), m_uid(uid), m_oldPath(std::move(oldPath)), m_newPath(std::move(newPath)) {}

    void Execute() override {
        if (Node* node = ResolveNode(m_scene, m_uid)) node->SetScriptPath(m_newPath);
    }
    void Undo() override {
        if (Node* node = ResolveNode(m_scene, m_uid)) node->SetScriptPath(m_oldPath);
    }
    std::string Name() const override { return "Set Script Path"; }

private:
    Scene* m_scene;
    Uid m_uid;
    std::string m_oldPath;
    std::string m_newPath;
};

class ReparentNodeCommand : public ICommand {
public:
    ReparentNodeCommand(SceneEditor* editor, Scene* scene, Node* node, Node* newParent,
                        int newIndex)
        : m_editor(editor), m_scene(scene), m_uid(node->Id()) {
        if (node->Parent() != nullptr) {
            m_oldParentUid = node->Parent()->Id();
            m_oldIndex = node->IndexInParent();
        }
        m_newParentUid = newParent->Id();
        m_newIndex = newIndex;
    }

    void Execute() override {
        Node* node = ResolveNode(m_scene, m_uid);
        if (node == nullptr || node->Parent() == nullptr) return;
        Node* newParent = ResolveNode(m_scene, m_newParentUid);
        if (newParent == nullptr) return;
        Node* oldParent = node->Parent();
        if (oldParent == newParent) {
            int target = m_newIndex;
            if (target < 0 || target >= static_cast<int>(newParent->ChildCount())) {
                target = static_cast<int>(newParent->ChildCount()) - 1;
            }
            if (target >= 0) newParent->MoveChild(node, target);
        } else {
            std::unique_ptr<Node> owned = oldParent->DetachChild(node);
            if (!owned) return;
            Node* raw = newParent->AddChild(std::move(owned));
            if (raw != nullptr && m_newIndex >= 0) newParent->MoveChild(raw, m_newIndex);
        }
        if (m_editor != nullptr) m_editor->ValidateSelection();
    }

    void Undo() override {
        Node* node = ResolveNode(m_scene, m_uid);
        if (node == nullptr || node->Parent() == nullptr) return;
        Node* oldParent = ResolveNode(m_scene, m_oldParentUid);
        if (oldParent == nullptr) return;
        Node* curParent = node->Parent();
        if (curParent == oldParent) {
            if (m_oldIndex >= 0) oldParent->MoveChild(node, m_oldIndex);
        } else {
            std::unique_ptr<Node> owned = curParent->DetachChild(node);
            if (!owned) return;
            Node* raw = oldParent->AddChild(std::move(owned));
            if (raw != nullptr && m_oldIndex >= 0) oldParent->MoveChild(raw, m_oldIndex);
        }
        if (m_editor != nullptr) m_editor->ValidateSelection();
    }

    std::string Name() const override { return "Reparent Node"; }

private:
    SceneEditor* m_editor;
    Scene* m_scene;
    Uid m_uid;
    Uid m_oldParentUid;
    Uid m_newParentUid;
    int m_oldIndex = -1;
    int m_newIndex = -1;
};

class NodeActiveCommand : public ICommand {
public:
    NodeActiveCommand(Scene* scene, const Uid& uid, bool active)
        : m_scene(scene), m_uid(uid), m_newActive(active) {}

    void Execute() override {
        if (Node* node = ResolveNode(m_scene, m_uid)) node->SetActive(m_newActive);
    }
    void Undo() override {
        if (Node* node = ResolveNode(m_scene, m_uid)) node->SetActive(!m_newActive);
    }
    std::string Name() const override { return "Toggle Active"; }

private:
    Scene* m_scene;
    Uid m_uid;
    bool m_newActive = true;
};

struct TransformChange {
    Uid uid;
    Transform before;
    Transform after;
};

class TransformEditCommand : public ICommand {
public:
    TransformEditCommand(Scene* scene, std::vector<TransformChange> changes, std::string name)
        : m_scene(scene), m_changes(std::move(changes)), m_name(std::move(name)) {}

    void Execute() override {
        for (const auto& change : m_changes) {
            if (Node* node = ResolveNode(m_scene, change.uid)) node->SetLocalTransform(change.after);
        }
    }
    void Undo() override {
        for (const auto& change : m_changes) {
            if (Node* node = ResolveNode(m_scene, change.uid)) node->SetLocalTransform(change.before);
        }
    }
    std::string Name() const override { return m_name; }

private:
    Scene* m_scene;
    std::vector<TransformChange> m_changes;
    std::string m_name;
};

class AddComponentCommand : public ICommand {
public:
    AddComponentCommand(SceneEditor* editor, Scene* scene, const Uid& nodeUid,
                        std::string className)
        : m_editor(editor), m_scene(scene), m_nodeUid(nodeUid), m_className(std::move(className)) {}

    void Execute() override {
        Node* node = ResolveNode(m_scene, m_nodeUid);
        if (node == nullptr) return;
        std::unique_ptr<Component> comp;
        if (!m_state.is_null()) {
            comp = ComponentRegistry::Get().FromJson(m_state);
        } else {
            comp = ComponentRegistry::Get().Create(m_className);
            if (comp) m_classIndex = ComponentCountOfClass(node, m_className);
        }
        if (!comp) return;
        m_className = comp->ClassName();
        Component* raw = node->AddComponent(std::move(comp));
        if (raw != nullptr) {
            m_state = ComponentRegistry::Get().ToJson(*raw);
            SceneEditor::AfterComponentJsonApplied(*raw);
        }
        if (m_editor != nullptr) m_editor->ValidateSelection();
    }

    void Undo() override {
        Node* node = ResolveNode(m_scene, m_nodeUid);
        if (node == nullptr) return;
        Component* comp = FindComponentByClassIndex(node, m_className, m_classIndex);
        if (comp == nullptr) return;
        m_state = ComponentRegistry::Get().ToJson(*comp);
        node->RemoveComponent(comp);
        if (m_editor != nullptr) m_editor->ValidateSelection();
    }

    std::string Name() const override { return "Add Component"; }

private:
    SceneEditor* m_editor;
    Scene* m_scene;
    Uid m_nodeUid;
    std::string m_className;
    int m_classIndex = 0;
    nlohmann::json m_state;
};

class RemoveComponentCommand : public ICommand {
public:
    RemoveComponentCommand(SceneEditor* editor, Scene* scene, const Uid& nodeUid,
                           std::string className, int classIndex)
        : m_editor(editor), m_scene(scene), m_nodeUid(nodeUid), m_className(std::move(className)),
          m_classIndex(classIndex) {}

    void Execute() override {
        Node* node = ResolveNode(m_scene, m_nodeUid);
        if (node == nullptr) return;
        Component* comp = FindComponentByClassIndex(node, m_className, m_classIndex);
        if (comp == nullptr) return;
        m_state = ComponentRegistry::Get().ToJson(*comp);
        node->RemoveComponent(comp);
        if (m_editor != nullptr) m_editor->ValidateSelection();
    }

    void Undo() override {
        Node* node = ResolveNode(m_scene, m_nodeUid);
        if (node == nullptr || m_state.is_null()) return;
        std::unique_ptr<Component> comp = ComponentRegistry::Get().FromJson(m_state);
        if (!comp) return;
        Component* raw = node->AddComponent(std::move(comp));
        if (raw != nullptr) SceneEditor::AfterComponentJsonApplied(*raw);
        if (m_editor != nullptr) m_editor->ValidateSelection();
    }

    std::string Name() const override { return "Remove Component"; }

private:
    SceneEditor* m_editor;
    Scene* m_scene;
    Uid m_nodeUid;
    std::string m_className;
    int m_classIndex = 0;
    nlohmann::json m_state;
};

class ApplyComponentJsonCommand : public ICommand {
public:
    ApplyComponentJsonCommand(Scene* scene, const Uid& nodeUid, std::string className,
                              int classIndex, nlohmann::json before, nlohmann::json after,
                              std::string name)
        : m_scene(scene), m_nodeUid(nodeUid), m_className(std::move(className)),
          m_classIndex(classIndex), m_before(std::move(before)), m_after(std::move(after)),
          m_name(std::move(name)) {}

    void Execute() override { Apply(m_after); }
    void Undo() override { Apply(m_before); }
    std::string Name() const override { return m_name; }

private:
    void Apply(const nlohmann::json& json) {
        Node* node = ResolveNode(m_scene, m_nodeUid);
        if (node == nullptr) return;
        Component* comp = FindComponentByClassIndex(node, m_className, m_classIndex);
        if (comp == nullptr) return;
        if (ComponentRegistry::Get().ApplyJson(*comp, json)) {
            SceneEditor::AfterComponentJsonApplied(*comp);
        }
    }

    Scene* m_scene;
    Uid m_nodeUid;
    std::string m_className;
    int m_classIndex = 0;
    nlohmann::json m_before;
    nlohmann::json m_after;
    std::string m_name;
};

class InstantiatePrefabCommand : public ICommand {
public:
    InstantiatePrefabCommand(SceneEditor* editor, Scene* scene, const Uid& parentUid, std::string path)
        : m_editor(editor), m_scene(scene), m_parentUid(parentUid), m_path(std::move(path)) {}

    void Execute() override {
        Node* parent = ResolveNode(m_scene, m_parentUid);
        if (parent == nullptr) return;
        Node* root = Prefab::Instantiate(*m_scene, m_path, parent);
        if (root == nullptr) return;
        if (m_uid.IsValid()) root->SetId(m_uid); // keep root Uid across undo/redo
        else m_uid = root->Id();
        m_node = root;
        if (m_editor != nullptr) m_editor->ValidateSelection();
    }

    void Undo() override {
        Node* node = ResolveNode(m_scene, m_uid);
        if (node != nullptr && node->Parent() != nullptr) node->Parent()->RemoveChild(node);
        m_node = nullptr;
        if (m_editor != nullptr) m_editor->ValidateSelection();
    }

    std::string Name() const override { return "Instantiate Prefab"; }
    Node* CreatedNode() const { return m_node; }

private:
    SceneEditor* m_editor;
    Scene* m_scene;
    Uid m_parentUid;
    std::string m_path;
    Uid m_uid;
    Node* m_node = nullptr;
};

// Adds a node subtree deserialized from JSON (used by Duplicate and scene instantiation).
class AddJsonNodeCommand : public ICommand {
public:
    AddJsonNodeCommand(SceneEditor* editor, Scene* scene, const Uid& parentUid, nlohmann::json json)
        : m_editor(editor), m_scene(scene), m_parentUid(parentUid), m_json(std::move(json)) {}

    void Execute() override {
        Node* parent = ResolveNode(m_scene, m_parentUid);
        if (parent == nullptr) return;
        nlohmann::json j = m_json;
        j.erase("uid");
        std::unique_ptr<Node> owned = SceneSerializer::NodeFromJson(j);
        if (!owned) return;
        if (m_uid.IsValid()) owned->SetId(m_uid); // keep the Uid stable across undo/redo
        Node* raw = parent->AddChild(std::move(owned));
        if (raw != nullptr) {
            if (!m_uid.IsValid()) m_uid = raw->Id();
            m_node = raw;
        }
        if (m_editor != nullptr) m_editor->ValidateSelection();
    }

    void Undo() override {
        Node* node = ResolveNode(m_scene, m_uid);
        if (node != nullptr && node->Parent() != nullptr) node->Parent()->RemoveChild(node);
        m_node = nullptr;
        if (m_editor != nullptr) m_editor->ValidateSelection();
    }

    std::string Name() const override { return "Duplicate Node"; }
    Node* CreatedNode() const { return m_node; }

private:
    SceneEditor* m_editor;
    Scene* m_scene;
    Uid m_parentUid;
    nlohmann::json m_json;
    Uid m_uid;
    Node* m_node = nullptr;
};

void StripUidsRecursive(nlohmann::json& j) {
    if (!j.is_object()) return;
    j.erase("uid");
    if (j.contains("children") && j["children"].is_array()) {
        for (auto& child : j["children"]) StripUidsRecursive(child);
    }
}

class PrefabSyncCommand : public ICommand {
public:
    PrefabSyncCommand(Scene* scene, const Uid& uid, nlohmann::json before, nlohmann::json after)
        : m_scene(scene), m_uid(uid), m_before(std::move(before)), m_after(std::move(after)) {}

    void Execute() override {
        if (Node* node = ResolveNode(m_scene, m_uid)) {
            Prefab::ApplyNodeJsonToExisting(*node, m_after);
        }
    }
    void Undo() override {
        if (Node* node = ResolveNode(m_scene, m_uid)) {
            Prefab::ApplyNodeJsonToExisting(*node, m_before);
        }
    }
    std::string Name() const override { return "Sync Prefab"; }

private:
    Scene* m_scene;
    Uid m_uid;
    nlohmann::json m_before;
    nlohmann::json m_after;
};

class SetPrefabPathCommand : public ICommand {
public:
    SetPrefabPathCommand(Scene* scene, const Uid& uid, std::string oldPath, std::string newPath,
                         std::string name)
        : m_scene(scene), m_uid(uid), m_oldPath(std::move(oldPath)), m_newPath(std::move(newPath)),
          m_name(std::move(name)) {}
    void Execute() override {
        if (Node* node = ResolveNode(m_scene, m_uid)) node->SetPrefabPath(m_newPath);
    }
    void Undo() override {
        if (Node* node = ResolveNode(m_scene, m_uid)) node->SetPrefabPath(m_oldPath);
    }
    std::string Name() const override { return m_name; }

private:
    Scene* m_scene;
    Uid m_uid;
    std::string m_oldPath;
    std::string m_newPath;
    std::string m_name;
};

void CollectNodesRecursive(Node* node, const Node* skipRoot, std::vector<Node*>& out) {
    if (node == nullptr) return;
    if (node != skipRoot) out.push_back(node);
    for (const auto& child : node->Children()) CollectNodesRecursive(child.get(), skipRoot, out);
}

} // namespace

SceneEditor::SceneEditor() = default;

Scene* SceneEditor::GetScene() const {
    if (m_ctx != nullptr && m_ctx->sceneModule != nullptr) return &m_ctx->sceneModule->GetScene();
    return m_scene;
}

bool SceneEditor::IsEditable() const {
    if (m_ctx != nullptr && m_ctx->playState != PlayState::Stopped) return false;
    return true;
}

std::string SceneEditor::UniqueChildName(Node* parent, const std::string& base) {
    if (parent == nullptr) return base;
    auto taken = [parent](const std::string& name) {
        for (const auto& child : parent->Children()) {
            if (child && child->Name() == name) return true;
        }
        return false;
    };
    if (!taken(base)) return base;
    for (int i = 2; i < 100000; ++i) {
        const std::string candidate = base + std::to_string(i);
        if (!taken(candidate)) return candidate;
    }
    return base;
}

bool SceneEditor::CanReparent(Node* node, Node* newParent) {
    if (node == nullptr || newParent == nullptr) return false;
    if (node == newParent) return false;
    if (node->Parent() == nullptr) return false; // scene root / detached nodes cannot be reparented
    if (node->IsAncestorOf(newParent)) return false;
    return true;
}

void SceneEditor::CollectSubtree(Node* node, std::vector<Node*>& out) {
    if (node == nullptr) return;
    out.push_back(node);
    for (const auto& child : node->Children()) CollectSubtree(child.get(), out);
}

void SceneEditor::AfterComponentJsonApplied(Component& component) {
    if (auto* sprite = dynamic_cast<SpriteComponent*>(&component)) {
        sprite->SetTexture(sprite->texturePath);
    } else if (auto* mesh = dynamic_cast<MeshComponent*>(&component)) {
        mesh->SetMesh(mesh->meshPath);
    } else if (auto* audio = dynamic_cast<AudioSourceComponent*>(&component)) {
        audio->SetClip(audio->clipPath);
    } else if (auto* rb = dynamic_cast<RigidBody2DComponent*>(&component)) {
        if (rb->GetNode() != nullptr) rb->Rebuild();
    } else if (auto* collider = dynamic_cast<Collider2D*>(&component)) {
        if (collider->GetNode() != nullptr) collider->Rebuild();
    }
}

// ---------------------------------------------------------------------------
// Undoable operations
// ---------------------------------------------------------------------------
Node* SceneEditor::AddNode(const std::string& name, Node* parent) {
    if (!IsEditable()) return nullptr;
    Scene* scene = GetScene();
    if (scene == nullptr || scene->Root() == nullptr) return nullptr;
    Node* target = parent != nullptr ? parent : scene->Root();
    if (target->GetScene() != scene) return nullptr;
    const std::string finalName = name.empty() ? UniqueChildName(target, "Node") : name;
    auto command = std::make_unique<AddNodeCommand>(this, scene, target->Id(), finalName);
    AddNodeCommand* raw = command.get();
    Undo().Push(std::move(command));
    Node* created = raw->CreatedNode();
    if (created != nullptr) SelectSingle(created);
    return created;
}

bool SceneEditor::RemoveNode(Node* node) {
    if (!IsEditable()) return false;
    Scene* scene = GetScene();
    if (scene == nullptr || node == nullptr) return false;
    if (node == scene->Root() || node->Parent() == nullptr) {
        GE_WARN("scene-editor", ErrorCode::InvalidArgument, "Cannot delete the scene root node");
        return false;
    }
    if (node->GetScene() != scene) return false;
    Undo().Push(std::make_unique<RemoveNodeCommand>(this, scene, node));
    ValidateSelection();
    return true;
}

bool SceneEditor::RenameNode(Node* node, const std::string& newName) {
    if (!IsEditable()) return false;
    Scene* scene = GetScene();
    if (scene == nullptr || node == nullptr || newName.empty() || node->Name() == newName) {
        return false;
    }
    Undo().Push(std::make_unique<RenameNodeCommand>(this, scene, node->Id(), node->Name(), newName));
    return true;
}

bool SceneEditor::ReparentNode(Node* node, Node* newParent, int index) {
    if (!IsEditable()) return false;
    Scene* scene = GetScene();
    if (scene == nullptr || !CanReparent(node, newParent)) return false;
    if (node->GetScene() != scene || newParent->GetScene() != scene) return false;
    Undo().Push(std::make_unique<ReparentNodeCommand>(this, scene, node, newParent, index));
    return true;
}

bool SceneEditor::SetNodeActive(Node* node, bool active) {
    if (!IsEditable()) return false;
    Scene* scene = GetScene();
    if (scene == nullptr || node == nullptr || node->IsActiveSelf() == active) return false;
    Undo().Push(std::make_unique<NodeActiveCommand>(scene, node->Id(), active));
    return true;
}

bool SceneEditor::SetNodeScriptPath(Node* node, const std::string& path) {
    if (!IsEditable()) return false;
    Scene* scene = GetScene();
    if (scene == nullptr || node == nullptr || node->ScriptPath() == path) return false;
    Undo().Push(std::make_unique<SetScriptPathCommand>(scene, node->Id(), node->ScriptPath(), path));
    return true;
}

bool SceneEditor::SetNodeTransform(Node* node, const Transform& transform,
                                   const std::string& description) {
    if (!IsEditable()) return false;
    Scene* scene = GetScene();
    if (scene == nullptr || node == nullptr) return false;
    if (node->LocalTransform() == transform) return false;
    std::vector<TransformChange> changes;
    TransformChange change;
    change.uid = node->Id();
    change.before = node->LocalTransform();
    change.after = transform;
    changes.push_back(change);
    Undo().Push(std::make_unique<TransformEditCommand>(scene, std::move(changes), description));
    return true;
}

bool SceneEditor::CommitTransforms(const std::vector<Node*>& nodes,
                                   const std::vector<Transform>& before,
                                   const std::string& description) {
    if (!IsEditable()) return false;
    Scene* scene = GetScene();
    if (scene == nullptr || nodes.size() != before.size()) return false;
    std::vector<TransformChange> changes;
    for (size_t i = 0; i < nodes.size(); ++i) {
        Node* node = nodes[i];
        if (node == nullptr || node->GetScene() != scene) continue;
        const Transform& current = node->LocalTransform();
        if (current == before[i]) continue;
        changes.push_back({node->Id(), before[i], current});
    }
    if (changes.empty()) return false;
    Undo().PushExecuted(std::make_unique<TransformEditCommand>(scene, std::move(changes),
                                                               description));
    return true;
}

bool SceneEditor::AddComponent(Node* node, const std::string& className) {
    if (!IsEditable()) return false;
    Scene* scene = GetScene();
    if (scene == nullptr || node == nullptr || node->GetScene() != scene) return false;
    if (!ComponentRegistry::Get().Has(className)) {
        GE_WARNF("scene-editor", ErrorCode::InvalidArgument, "Unknown component type '%s'",
                 className.c_str());
        return false;
    }
    Undo().Push(std::make_unique<AddComponentCommand>(this, scene, node->Id(), className));
    return true;
}

bool SceneEditor::RemoveComponent(Node* node, Component* component) {
    if (!IsEditable()) return false;
    Scene* scene = GetScene();
    if (scene == nullptr || node == nullptr || component == nullptr) return false;
    if (component->GetNode() != node) return false;
    const int index = ComponentClassIndex(node, component);
    if (index < 0) return false;
    Undo().Push(std::make_unique<RemoveComponentCommand>(this, scene, node->Id(),
                                                        component->ClassName(), index));
    return true;
}

bool SceneEditor::ApplyComponentJson(Node* node, Component* component,
                                     const nlohmann::json& before, const nlohmann::json& after,
                                     const std::string& description) {
    if (!IsEditable()) return false;
    Scene* scene = GetScene();
    if (scene == nullptr || node == nullptr || component == nullptr) return false;
    if (component->GetNode() != node) return false;
    if (before == after) return false;
    const int index = ComponentClassIndex(node, component);
    if (index < 0) return false;
    Undo().PushExecuted(std::make_unique<ApplyComponentJsonCommand>(
        scene, node->Id(), component->ClassName(), index, before, after, description));
    return true;
}

Node* SceneEditor::InstantiatePrefab(const std::string& path, Node* parent) {
    if (!IsEditable()) return nullptr;
    Scene* scene = GetScene();
    if (scene == nullptr || scene->Root() == nullptr || path.empty()) return nullptr;
    Node* target = parent != nullptr ? parent : scene->Root();
    if (target->GetScene() != scene) return nullptr;
    auto command = std::make_unique<InstantiatePrefabCommand>(this, scene, target->Id(), path);
    InstantiatePrefabCommand* raw = command.get();
    Undo().Push(std::move(command));
    Node* created = raw->CreatedNode();
    if (created != nullptr) SelectSingle(created);
    return created;
}

Node* SceneEditor::InstantiateSceneFile(const std::string& path, Node* parent) {
    if (!IsEditable() || path.empty()) return nullptr;
    Scene* scene = GetScene();
    if (scene == nullptr || scene->Root() == nullptr) return nullptr;
    std::string abs = path;
    if (!fs::IsRegularFile(abs)) abs = fs::JoinPath(paths::ProjectRoot(), path);
    std::string text;
    if (!fs::ReadTextFile(abs, text)) return nullptr;
    nlohmann::json doc = nlohmann::json::parse(text, nullptr, false);
    if (doc.is_discarded() || !doc.is_object() || !doc.contains("root") ||
        !doc["root"].is_object()) {
        return nullptr;
    }
    nlohmann::json rootJson = doc["root"];
    StripUidsRecursive(rootJson);
    std::string name = fs::FileName(abs);
    const size_t dot = name.find_last_of('.');
    if (dot != std::string::npos) name = name.substr(0, dot);
    if (name.empty()) name = "Scene";
    rootJson["name"] = name;
    Node* target = parent != nullptr ? parent : scene->Root();
    if (target->GetScene() != scene) return nullptr;
    auto command = std::make_unique<AddJsonNodeCommand>(this, scene, target->Id(),
                                                       std::move(rootJson));
    AddJsonNodeCommand* raw = command.get();
    Undo().Push(std::move(command));
    Node* created = raw->CreatedNode();
    if (created != nullptr) SelectSingle(created);
    return created;
}

std::vector<Node*> SceneEditor::DuplicateSelected() {
    std::vector<Node*> created;
    if (!IsEditable()) return created;
    Scene* scene = GetScene();
    if (scene == nullptr || scene->Root() == nullptr) return created;
    const std::vector<Node*> selected = SelectedNodes();
    for (Node* node : selected) {
        if (node == nullptr || node == scene->Root() || node->Parent() == nullptr) continue;
        Node* parent = node->Parent();
        nlohmann::json j = SceneSerializer::NodeToJson(*node);
        StripUidsRecursive(j);
        j["name"] = UniqueChildName(parent, node->Name());
        // Offset the copy slightly so it does not hide behind the original.
        if (j.contains("transform") && j["transform"].is_object()) {
            nlohmann::json& tj = j["transform"];
            if (tj.contains("position") && tj["position"].is_array() && tj["position"].size() >= 2) {
                if (tj["position"][0].is_number()) {
                    tj["position"][0] = tj["position"][0].get<float>() + 0.5f;
                }
                if (tj["position"][1].is_number()) {
                    tj["position"][1] = tj["position"][1].get<float>() + 0.5f;
                }
            }
        }
        auto command = std::make_unique<AddJsonNodeCommand>(this, scene, parent->Id(), std::move(j));
        AddJsonNodeCommand* raw = command.get();
        Undo().Push(std::move(command));
        if (Node* copy = raw->CreatedNode()) created.push_back(copy);
    }
    if (!created.empty()) SelectMultiple(created);
    return created;
}

bool SceneEditor::SyncPrefabInstance(Node* instanceRoot) {
    if (!IsEditable()) return false;
    Scene* scene = GetScene();
    if (scene == nullptr || instanceRoot == nullptr || instanceRoot->PrefabPath().empty()) return false;
    if (instanceRoot->GetScene() != scene) return false;
    const Uid uid = instanceRoot->Id();
    const nlohmann::json before = SceneSerializer::NodeToJson(*instanceRoot);
    if (!Prefab::SyncInstance(instanceRoot)) return false;
    const nlohmann::json after = SceneSerializer::NodeToJson(*instanceRoot);
    if (before != after) {
        Undo().PushExecuted(std::make_unique<PrefabSyncCommand>(scene, uid, before, after));
    }
    ValidateSelection();
    return true;
}

bool SceneEditor::DisconnectPrefabInstance(Node* instanceRoot) {
    if (!IsEditable()) return false;
    Scene* scene = GetScene();
    if (scene == nullptr || instanceRoot == nullptr || instanceRoot->PrefabPath().empty() ||
        instanceRoot->GetScene() != scene) {
        return false;
    }
    Undo().Push(std::make_unique<SetPrefabPathCommand>(scene, instanceRoot->Id(),
                                                      instanceRoot->PrefabPath(), std::string(),
                                                      "Disconnect Prefab"));
    return true;
}

bool SceneEditor::IsPrefabInstance(const Node* node) { return Prefab::IsInstance(node); }

// ---------------------------------------------------------------------------
// Selection
// ---------------------------------------------------------------------------
void SceneEditor::SelectSingle(Node* node) {
    m_selection.clear();
    if (node != nullptr) m_selection.push_back(node->Id());
    SyncContextSelection();
}

void SceneEditor::SelectMultiple(const std::vector<Node*>& nodes) {
    m_selection.clear();
    for (Node* node : nodes) {
        if (node != nullptr) m_selection.push_back(node->Id());
    }
    SyncContextSelection();
}

void SceneEditor::AddToSelection(Node* node) {
    if (node == nullptr) return;
    const Uid uid = node->Id();
    if (std::find(m_selection.begin(), m_selection.end(), uid) == m_selection.end()) {
        m_selection.push_back(uid);
    }
    SyncContextSelection();
}

void SceneEditor::ClearSelection() {
    m_selection.clear();
    SyncContextSelection();
}

void SceneEditor::ValidateSelection() {
    Scene* scene = GetScene();
    if (scene == nullptr) {
        m_selection.clear();
    } else {
        m_selection.erase(std::remove_if(m_selection.begin(), m_selection.end(),
                                         [scene](const Uid& uid) {
                                             return scene->FindNodeByUid(uid) == nullptr;
                                         }),
                          m_selection.end());
    }
    SyncContextSelection();
}

bool SceneEditor::IsSelected(const Node* node) const {
    if (node == nullptr) return false;
    return std::find(m_selection.begin(), m_selection.end(), node->Id()) != m_selection.end();
}

Node* SceneEditor::SelectedNode() const {
    Scene* scene = GetScene();
    if (scene == nullptr || m_selection.empty()) return nullptr;
    return scene->FindNodeByUid(m_selection.back());
}

std::vector<Node*> SceneEditor::SelectedNodes() const {
    std::vector<Node*> out;
    Scene* scene = GetScene();
    if (scene == nullptr) return out;
    for (const auto& uid : m_selection) {
        if (Node* node = scene->FindNodeByUid(uid)) out.push_back(node);
    }
    return out;
}

void SceneEditor::SyncContextSelection() {
    if (m_ctx != nullptr) m_ctx->selectedNode = SelectedNode();
}

void SceneEditor::DeleteSelected() {
    if (!IsEditable()) return;
    Scene* scene = GetScene();
    if (scene == nullptr) return;
    const std::vector<Uid> uids = m_selection; // remove node-by-node; resolve fresh each time
    for (const auto& uid : uids) {
        Node* node = scene->FindNodeByUid(uid);
        if (node == nullptr || node == scene->Root()) continue;
        RemoveNode(node);
    }
    ValidateSelection();
}

void SceneEditor::OnSceneReloaded() {
    m_selection.clear();
    m_drag = DragMode::None;
    m_dragNodes.clear();
    m_dragBefore.clear();
    m_dragChanged = false;
    m_additiveBoxSelect = false;
    if (m_ctx != nullptr) m_ctx->selectedNode = nullptr;
}

// ---------------------------------------------------------------------------
// Viewport math / picking
// ---------------------------------------------------------------------------
void SceneEditor::SetZoom(float z) { m_zoom = std::max(kMinZoom, std::min(kMaxZoom, z)); }

Vec2 SceneEditor::WorldToCanvas(const Vec2& world, const ImVec2& canvasPos,
                                const ImVec2& canvasSize) const {
    const float ppu = kBasePixelsPerUnit * m_zoom;
    const float cx = canvasPos.x + canvasSize.x * 0.5f;
    const float cy = canvasPos.y + canvasSize.y * 0.5f;
    return Vec2{cx + (world.x - m_cameraPos.x) * ppu, cy - (world.y - m_cameraPos.y) * ppu};
}

Vec2 SceneEditor::CanvasToWorld(const ImVec2& screen, const ImVec2& canvasPos,
                                const ImVec2& canvasSize) const {
    const float ppu = kBasePixelsPerUnit * m_zoom;
    const float cx = canvasPos.x + canvasSize.x * 0.5f;
    const float cy = canvasPos.y + canvasSize.y * 0.5f;
    return Vec2{(screen.x - cx) / ppu + m_cameraPos.x, -(screen.y - cy) / ppu + m_cameraPos.y};
}

void SceneEditor::NodeWorldBounds2D(const Node* node, Vec2& outCenter, Vec2& outHalfExtent,
                                    bool& outIsCircle, float& outRadius) {
    outCenter = Vec2{0.0f, 0.0f};
    outHalfExtent = Vec2{0.25f, 0.25f};
    outIsCircle = false;
    outRadius = 0.25f;
    if (node == nullptr) return;
    const Vec3 wp = node->WorldPosition();
    outCenter = Vec2{wp.x, wp.y};
    const Vec3 sc = node->Scale();
    const float sx = std::max(0.0001f, std::fabs(sc.x));
    const float sy = std::max(0.0001f, std::fabs(sc.y));

    if (const auto* sprite = node->GetComponent<SpriteComponent>()) {
        float w = sprite->size.x > 0.0f ? sprite->size.x : 1.0f;
        float h = sprite->size.y > 0.0f ? sprite->size.y : 1.0f;
        outHalfExtent = Vec2{std::max(0.05f, w * 0.5f * sx), std::max(0.05f, h * 0.5f * sy)};
        return;
    }
    if (const auto* box = node->GetComponent<BoxCollider2D>()) {
        const float w = box->size.x > 0.0f ? box->size.x : 1.0f;
        const float h = box->size.y > 0.0f ? box->size.y : 1.0f;
        outCenter.x += box->offset.x;
        outCenter.y += box->offset.y;
        outHalfExtent = Vec2{std::max(0.05f, w * 0.5f * sx), std::max(0.05f, h * 0.5f * sy)};
        return;
    }
    if (const auto* circle = node->GetComponent<CircleCollider2D>()) {
        outIsCircle = true;
        outRadius = std::max(0.05f, circle->radius * std::max(sx, sy));
        outCenter.x += circle->offset.x;
        outCenter.y += circle->offset.y;
        outHalfExtent = Vec2{outRadius, outRadius};
        return;
    }
    outHalfExtent = Vec2{std::max(0.05f, 0.25f * sx), std::max(0.05f, 0.25f * sy)};
}

Node* SceneEditor::HitTestWorld(const Vec2& world) const {
    Scene* scene = GetScene();
    if (scene == nullptr || scene->Root() == nullptr) return nullptr;
    Node* hit = nullptr;
    std::vector<Node*> nodes;
    CollectNodesRecursive(scene->Root(), scene->Root(), nodes);
    // Later nodes are drawn on top, so iterate in order and keep the last match.
    for (Node* node : nodes) {
        Vec2 center;
        Vec2 half;
        bool circle = false;
        float radius = 0.0f;
        NodeWorldBounds2D(node, center, half, circle, radius);
        const float dx = world.x - center.x;
        const float dy = world.y - center.y;
        const bool inside = circle ? (dx * dx + dy * dy <= radius * radius)
                                   : (std::fabs(dx) <= half.x && std::fabs(dy) <= half.y);
        if (inside) hit = node;
    }
    return hit;
}

std::vector<Node*> SceneEditor::BoxSelectWorld(const Vec2& minIn, const Vec2& maxIn) const {
    std::vector<Node*> out;
    Scene* scene = GetScene();
    if (scene == nullptr || scene->Root() == nullptr) return out;
    const Vec2 minW{std::min(minIn.x, maxIn.x), std::min(minIn.y, maxIn.y)};
    const Vec2 maxW{std::max(minIn.x, maxIn.x), std::max(minIn.y, maxIn.y)};
    std::vector<Node*> nodes;
    CollectNodesRecursive(scene->Root(), scene->Root(), nodes);
    for (Node* node : nodes) {
        const Vec3 wp = node->WorldPosition();
        if (wp.x >= minW.x && wp.x <= maxW.x && wp.y >= minW.y && wp.y <= maxW.y) {
            out.push_back(node);
        }
    }
    return out;
}

void SceneEditor::FrameNode(const Node* node) {
    if (node == nullptr) return;
    const Vec3 wp = node->WorldPosition();
    m_cameraPos = Vec2{wp.x, wp.y};
}

void SceneEditor::FrameAll() {
    Scene* scene = GetScene();
    if (scene == nullptr || scene->Root() == nullptr) {
        ResetView();
        return;
    }
    std::vector<Node*> nodes;
    CollectNodesRecursive(scene->Root(), scene->Root(), nodes);
    if (nodes.empty()) {
        ResetView();
        return;
    }
    Vec2 minW{1e30f, 1e30f};
    Vec2 maxW{-1e30f, -1e30f};
    for (Node* node : nodes) {
        const Vec3 wp = node->WorldPosition();
        minW.x = std::min(minW.x, wp.x);
        minW.y = std::min(minW.y, wp.y);
        maxW.x = std::max(maxW.x, wp.x);
        maxW.y = std::max(maxW.y, wp.y);
    }
    m_cameraPos = Vec2{(minW.x + maxW.x) * 0.5f, (minW.y + maxW.y) * 0.5f};
    const float spanX = std::max(1.0f, maxW.x - minW.x + 2.0f);
    const float spanY = std::max(1.0f, maxW.y - minW.y + 2.0f);
    const float availW = std::max(64.0f, m_lastCanvasSize.x - 64.0f);
    const float availH = std::max(64.0f, m_lastCanvasSize.y - 64.0f);
    const float ppu = std::min(availW / spanX, availH / spanY);
    SetZoom(ppu / kBasePixelsPerUnit);
}

void SceneEditor::CancelDrag() {
    if (m_drag == DragMode::Move || m_drag == DragMode::Rotate || m_drag == DragMode::Scale) {
        for (size_t i = 0; i < m_dragNodes.size() && i < m_dragBefore.size(); ++i) {
            if (m_dragNodes[i] != nullptr) m_dragNodes[i]->SetLocalTransform(m_dragBefore[i]);
        }
    }
    m_drag = DragMode::None;
    m_dragNodes.clear();
    m_dragBefore.clear();
    m_dragChanged = false;
    m_additiveBoxSelect = false;
}

void SceneEditor::FinishDrag(EditorContext& ctx) {
    if (m_drag == DragMode::Move || m_drag == DragMode::Rotate || m_drag == DragMode::Scale) {
        if (m_dragChanged && IsEditable()) {
            const char* desc = m_drag == DragMode::Move ? "Move Node"
                                                     : (m_drag == DragMode::Rotate ? "Rotate Node"
                                                                                   : "Scale Node");
            CommitTransforms(m_dragNodes, m_dragBefore, desc);
        }
    } else if (m_drag == DragMode::BoxSelect) {
        const Vec2 worldNow = CanvasToWorld(ImGui::GetIO().MousePos, m_canvasPos, m_canvasSize);
        const std::vector<Node*> selected = BoxSelectWorld(m_dragStartWorld, worldNow);
        // Preserve Ctrl-additive selection when the additive flag was captured on press.
        if (m_additiveBoxSelect) {
            for (Node* node : selected) AddToSelection(node);
        } else {
            SelectMultiple(selected);
        }
        m_additiveBoxSelect = false;
    }
    (void)ctx;
    m_drag = DragMode::None;
    m_dragNodes.clear();
    m_dragBefore.clear();
    m_dragChanged = false;
}

} // namespace ge::editor
