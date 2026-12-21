#pragma once

#include "editor/undo/UndoStack.h"
#include "imgui.h"
#include "math/Math.h"
#include "nlohmann/json.hpp"
#include "scene/Transform.h"
#include "scene/Uid.h"

#include <string>
#include <vector>

namespace ge {
class Component;
class Node;
class Scene;
} // namespace ge

namespace ge::editor {

struct EditorContext;

// Scene editor data layer: undoable node/component operations, selection bookkeeping and 2D
// viewport math/picking. UI drawing lives in SceneEditorDraw.cpp; the hierarchy and inspector
// panels in Panels.cpp call into this class. Selection is stored as Uids so undo/redo and scene
// reloads can never leave dangling node pointers.
class SceneEditor {
public:
    SceneEditor();

    void SetUndoStack(UndoStack* undo) { m_undo = undo; }
    UndoStack& Undo() { return m_undo != nullptr ? *m_undo : m_internalUndo; }
    void SetScene(Scene* scene) { m_scene = scene; }
    void SetContext(EditorContext* ctx) { m_ctx = ctx; }
    EditorContext* Context() const { return m_ctx; }
    Scene* GetScene() const; // SceneModule scene when attached, otherwise the SetScene target
    bool IsEditable() const; // false during Play/Pause (play mode locks editing)

    // ---- undoable operations (all return false when locked / invalid) ----
    // Creates a node under `parent` (default: scene root). Empty name picks a unique "Node" name.
    Node* AddNode(const std::string& name = "", Node* parent = nullptr);
    bool RemoveNode(Node* node); // cannot remove the scene root
    bool RenameNode(Node* node, const std::string& newName);
    bool ReparentNode(Node* node, Node* newParent, int index = -1);
    bool SetNodeActive(Node* node, bool active);
    bool SetNodeScriptPath(Node* node, const std::string& path);
    bool SetNodeTransform(Node* node, const Transform& transform,
                          const std::string& description = "Transform");
    // Commits an already-applied live edit (e.g. viewport drag) as one undoable command.
    bool CommitTransforms(const std::vector<Node*>& nodes, const std::vector<Transform>& before,
                          const std::string& description);
    bool AddComponent(Node* node, const std::string& className);
    bool RemoveComponent(Node* node, Component* component);
    // Records an already-applied component change (inspector edits fields live) with JSON
    // snapshots before/after so Undo/Redo can restore it.
    bool ApplyComponentJson(Node* node, Component* component, const nlohmann::json& before,
                            const nlohmann::json& after, const std::string& description);

    // ---- prefabs (stage 13) ----
    // Instantiates a .geprefab under `parent` (default: root) as one undoable command.
    Node* InstantiatePrefab(const std::string& path, Node* parent = nullptr);
    // Loads a .gescene file and adds its root subtree as one undoable child node under `parent`
    // (fresh Uids, named after the scene file). Returns the created node.
    Node* InstantiateSceneFile(const std::string& path, Node* parent = nullptr);
    // Duplicates every selected non-root node (fresh Uids, unique child names, small offset).
    // Each duplicate is an undoable Add Node command; the copies become the new selection.
    std::vector<Node*> DuplicateSelected();
    // Reloads the prefab source, applies template changes, keeps overrides; undoable.
    bool SyncPrefabInstance(Node* instanceRoot);
    bool DisconnectPrefabInstance(Node* instanceRoot);
    static bool IsPrefabInstance(const Node* node);

    // ---- selection (stored as Uids) ----
    void SelectSingle(Node* node);
    void SelectMultiple(const std::vector<Node*>& nodes);
    void AddToSelection(Node* node);
    void ClearSelection();
    void ValidateSelection(); // drops stale uids and syncs ctx.selectedNode
    bool IsSelected(const Node* node) const;
    Node* SelectedNode() const;
    std::vector<Node*> SelectedNodes() const;
    void DeleteSelected();
    void OnSceneReloaded(); // Play/Stop reloads the scene: clear selection and drag state
    void SyncContextSelection();

    // ---- hierarchy helpers (headless-testable) ----
    static std::string UniqueChildName(Node* parent, const std::string& base = "Node");
    static bool CanReparent(Node* node, Node* newParent);
    static void CollectSubtree(Node* node, std::vector<Node*>& out);
    // Applies side effects after component JSON changes (texture/audio reload, physics rebuild).
    static void AfterComponentJsonApplied(Component& component);

    // ---- viewport math / picking (headless-testable) ----
    static constexpr float kBasePixelsPerUnit = 48.0f;
    static constexpr float kMinZoom = 0.1f;
    static constexpr float kMaxZoom = 10.0f;
    static constexpr float kSnapPosition = 0.5f;
    static constexpr float kSnapRotationDeg = 15.0f;
    static constexpr float kSnapScale = 0.1f;

    Vec2 WorldToCanvas(const Vec2& world, const ImVec2& canvasPos,
                       const ImVec2& canvasSize) const;
    Vec2 CanvasToWorld(const ImVec2& screen, const ImVec2& canvasPos,
                       const ImVec2& canvasSize) const;
    // 2D world-space bounds derived from Sprite / BoxCollider / CircleCollider components
    // (fallback: small marker around the node origin).
    static void NodeWorldBounds2D(const Node* node, Vec2& outCenter, Vec2& outHalfExtent,
                                  bool& outIsCircle, float& outRadius);
    Node* HitTestWorld(const Vec2& world) const;
    // Nodes whose world origin lies inside the normalized world rectangle.
    std::vector<Node*> BoxSelectWorld(const Vec2& minWorld, const Vec2& maxWorld) const;

    // Camera state (2D viewport: world-space center + zoom factor).
    Vec2 CameraPos() const { return m_cameraPos; }
    void SetCameraPos(const Vec2& p) { m_cameraPos = p; }
    float Zoom() const { return m_zoom; }
    void SetZoom(float z);
    void ResetView() {
        m_cameraPos = Vec2{0.0f, 0.0f};
        m_zoom = 1.0f;
    }
    void FrameNode(const Node* node);
    void FrameAll();

    // ---- ImGui viewport (SceneEditorDraw.cpp) ----
    void DrawViewport(EditorContext& ctx);

private:
    void CancelDrag();
    void FinishDrag(EditorContext& ctx);

    UndoStack* m_undo = nullptr;
    UndoStack m_internalUndo;
    Scene* m_scene = nullptr;
    EditorContext* m_ctx = nullptr;
    std::vector<Uid> m_selection; // last entry is the primary (inspector) node
    Vec2 m_cameraPos{0.0f, 0.0f};
    float m_zoom = 1.0f;
    ImVec2 m_lastCanvasSize{960.0f, 540.0f};

    // Viewport drag state.
    enum class DragMode { None, Move, Rotate, Scale, BoxSelect };
    DragMode m_drag = DragMode::None;
    ImVec2 m_dragStartScreen{0.0f, 0.0f};
    Vec2 m_dragStartWorld{0.0f, 0.0f};
    std::vector<Node*> m_dragNodes;
    std::vector<Transform> m_dragBefore;
    bool m_dragChanged = false;
    bool m_additiveBoxSelect = false;
    ImVec2 m_canvasPos{0.0f, 0.0f};
    ImVec2 m_canvasSize{960.0f, 540.0f};
};

} // namespace ge::editor
