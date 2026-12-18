#pragma once

#include "blueprint/BlueprintGraph.h"
#include "editor/undo/UndoStack.h"

#include <optional>
#include <string>
#include <vector>

namespace ge {

namespace editor {
struct EditorContext;
}

// Visual blueprint editor state and undoable editing operations. UI drawing lives in
// BlueprintEditorDraw.cpp; everything below is testable without an ImGui context.
class BlueprintEditor {
public:
    BlueprintEditor();

    // Uses the shared editor undo stack when attached to the shell, otherwise an internal one.
    void SetUndoStack(UndoStack* undo) { m_undo = undo; }
    UndoStack& Undo() { return m_undo != nullptr ? *m_undo : m_internalUndo; }

    BlueprintGraph& Graph() { return m_graph; }
    const BlueprintGraph& Graph() const { return m_graph; }
    const std::string& FilePath() const { return m_filePath; }
    bool IsDirty() const { return m_dirty; }
    const std::string& SelectedNodeId() const { return m_selectedId; }
    void SetGraph(BlueprintGraph graph);

    // ---- file operations ----
    void NewGraph(const std::string& name = "Blueprint");
    bool LoadFromFile(const std::string& path);
    // Saves to `path`, or to the loaded path / assets/blueprints/<name>.gebp when empty.
    bool SaveToFile(const std::string& path = "");

    // ---- undoable editing operations ----
    BlueprintNode* AddNode(const std::string& type, float x, float y);
    bool RemoveNode(const std::string& id);
    bool AddLink(const BlueprintLink& link);
    bool RemoveLink(const BlueprintLink& link);
    bool SetNodePosition(const std::string& id, float x, float y);
    bool SetPinValue(const std::string& nodeId, const std::string& pinName,
                     const BlueprintValue& value);
    bool AddVariable(const std::string& name, PinType type, const BlueprintValue& defaultValue);
    bool RemoveVariable(const std::string& name);
    void SelectNode(const std::string& id) { m_selectedId = id; }

    // ---- clipboard / snap ----
    static constexpr float kGridSize = 16.0f;
    static void SnapPosition(float& x, float& y);
    bool CopySelected();
    bool Paste(float offsetX = 32.0f, float offsetY = 32.0f);
    bool CanPaste() const { return m_clipboard.has_value(); }

    // ---- preview execution ----
    void RunPreview();
    const std::vector<std::string>& PreviewLog() const { return m_previewLog; }

    // ---- ImGui canvas (stage 9) ----
    void Draw(editor::EditorContext& ctx);

private:
    BlueprintGraph m_graph;
    std::string m_filePath;
    bool m_dirty = false;
    std::string m_selectedId;
    UndoStack* m_undo = nullptr;
    UndoStack m_internalUndo;
    std::optional<BlueprintNode> m_clipboard;
    std::vector<std::string> m_previewLog;

    // Canvas interaction state (world coordinates for pan; zoom factor).
    float m_panX = 0.0f;
    float m_panY = 0.0f;
    float m_zoom = 1.0f;
    int m_spawnCounter = 0;
    std::string m_linkFromNode;
    std::string m_linkFromPin;
    bool m_linkDragging = false;

    friend class BlueprintEditorDraw;
};

} // namespace ge
