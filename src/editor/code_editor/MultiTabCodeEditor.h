#pragma once

#include "editor/code_editor/CodeEditor.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace ge::editor {

struct EditorContext;

// Multi-tab Lua script workspace: owns script tabs, saves with syntax validation and hot
// reload, jumps to errors from the Output panel, and routes Ctrl+Z/Y through the shared
// UndoStack using save-point merged ScriptEditCommand entries.
class MultiTabCodeEditor {
public:
    MultiTabCodeEditor();
    ~MultiTabCodeEditor();

    void SetUndoStack(UndoStack* undo) { m_undo = undo; }
    void SetSavedCallback(std::function<void(const std::string& path)> cb) {
        m_onSaved = std::move(cb);
    }

    // ---- tabs ----
    int TabCount() const { return static_cast<int>(m_tabs.size()); }
    int ActiveIndex() const { return m_active; }
    CodeEditor* EditorAt(int index);
    const CodeEditor* EditorAt(int index) const;
    CodeEditor* ActiveEditor() { return EditorAt(m_active); }
    const CodeEditor* ActiveEditor() const { return EditorAt(m_active); }

    // Opens (or focuses) a .gelua file; returns nullptr when the file cannot be read.
    CodeEditor* OpenFile(const std::string& path, bool activate = true);
    // Creates an untitled in-memory script; `name` may be empty for an auto-generated one.
    CodeEditor* NewScript(const std::string& name = "", const std::string& content = "");
    bool CloseTab(int index);
    void SetActiveTab(int index);
    void CloseAll();
    bool HasDirtyTabs() const;
    // Project .gelua files (project-relative paths, sorted) for the script side list.
    std::vector<std::string> ListProjectScripts() const;

    // ---- undo / save-point merging ----
    UndoStack& Undo();
    // Pushes one ScriptEditCommand for all text changes since the last checkpoint (if any).
    bool FlushCheckpoint(CodeEditor& editor, const std::string& description = "Edit Script");
    // Routes Ctrl+Z / Ctrl+Y; flushes pending edits into the undo stack before undoing.
    bool UndoRedo(bool redo);

    // ---- file operations ----
    bool SaveEditor(CodeEditor& editor);
    bool SaveActive();
    // Reloads an already-open tab from disk (used after AI proposals modify the file).
    bool ReloadIfOpen(const std::string& path);
    const std::string& StatusMessage() const { return m_status; }

    // ---- error navigation ----
    // Opens the path if needed, marks `line` (1-based) with `message` and moves the cursor.
    bool ShowError(const std::string& path, int line, const std::string& message = "");
    // Parses "<path>.gelua:<line>: message" from a log line and calls ShowError.
    bool JumpToLogLine(const std::string& logText);

    // ---- find / goto bar (script workspace shortcuts) ----
    void OpenFindBar() { m_findOpen = true; m_gotoOpen = false; }
    void OpenGotoBar() { m_gotoOpen = true; m_findOpen = false; }
    bool IsFindBarOpen() const { return m_findOpen; }
    bool IsGotoBarOpen() const { return m_gotoOpen; }

    // ---- ImGui workspace hook ----
    void Draw(EditorContext& ctx);

private:
    void DrawTabBar();
    void DrawToolbar(EditorContext& ctx);
    void DrawFindBar(CodeEditor& editor, float uiScale);
    void DrawGotoBar(CodeEditor& editor, float uiScale);
    void DrawScriptList(EditorContext& ctx);

    std::vector<std::unique_ptr<CodeEditor>> m_tabs;
    int m_active = -1;
    int m_pendingSelectTab = -1;
    UndoStack m_internalUndo;
    UndoStack* m_undo = nullptr;
    std::function<void(const std::string&)> m_onSaved;
    std::string m_status;

    bool m_findOpen = false;
    char m_findText[128] = "";
    char m_replaceText[128] = "";
    bool m_findCaseSensitive = false;
    bool m_gotoOpen = false;
    int m_gotoLine = 1;

    int m_untitledCounter = 0;
};

} // namespace ge::editor
