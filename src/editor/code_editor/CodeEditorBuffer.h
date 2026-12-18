#pragma once

#include "editor/undo/UndoStack.h"

#include <functional>
#include <map>
#include <string>

namespace ge::editor {

// Location of a Lua compile/runtime error extracted from a log line
// ("assets/scripts/foo.gelua:12: attempt to call a nil value").
struct ScriptErrorLocation {
    std::string path;
    int line = 0; // 1-based
    std::string message;
};

// Finds the first "<file>.gelua:<line>:" occurrence inside `text` (a log line or compiler
// output). Returns false when no location is present.
bool ParseScriptErrorLocation(const std::string& text, ScriptErrorLocation& out);

// Pure-data document for one script tab (testable without an ImGui context).
struct CodeEditorBuffer {
    std::string path;      // canonical identity: project-relative or absolute path
    std::string text;      // live contents
    std::string savedText; // contents at last load/save
    bool isNew = false;    // created in the editor, never written to disk yet
    bool isLua = true;
    std::map<int, std::string> errorMarkers; // 1-based line -> message

    bool IsDirty() const { return text != savedText; }
    std::string DisplayName() const; // "smoke_rotator.gelua" / "untitled.gelua"

    void SetErrorMarker(int line, const std::string& message);
    void ClearErrorMarkers();
    bool HasErrorAt(int line) const;

    // Relative paths are resolved against the project root; absolute paths pass through.
    static bool IsAbsolutePath(const std::string& p);
    static std::string ResolvePath(const std::string& p);

    bool LoadFromFile(const std::string& filePath);
    // Writes `text` to `filePath` (or the buffer path when empty); updates savedText.
    bool SaveToFile(const std::string& filePath = "");
};

// Undoable full-text replacement for script buffers. MultiTabCodeEditor pushes one command per
// edit burst / save point (never one command per keystroke).
class ScriptEditCommand : public ICommand {
public:
    using SyncCallback = std::function<void()>;

    ScriptEditCommand(CodeEditorBuffer* buffer, std::string oldText, std::string newText,
                      std::string name, SyncCallback onSync = {});
    void Execute() override;
    void Undo() override;
    std::string Name() const override { return m_name; }

    CodeEditorBuffer* Buffer() const { return m_buffer; }
    const std::string& OldText() const { return m_oldText; }
    const std::string& NewText() const { return m_newText; }

private:
    CodeEditorBuffer* m_buffer = nullptr;
    std::string m_oldText;
    std::string m_newText;
    std::string m_name;
    SyncCallback m_onSync;
};

} // namespace ge::editor
