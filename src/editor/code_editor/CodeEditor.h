#pragma once

#include <cstdint> // TextEditor.h uses uint8_t/uint64_t without including <cstdint>

#include "TextEditor.h"
#include "editor/code_editor/CodeEditorBuffer.h"
#include "editor/code_editor/LuaCompletion.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace ge::editor {

struct EditorContext;
class InlineAiSession;

// One tab of the built-in Lua code editor: ImGuiColorTextEdit widget bound to a
// CodeEditorBuffer with Godot theme palette, Lua syntax highlighting, completion popup and
// error line markers. Everything except DrawContent() is UI-free (headless-testable).
class CodeEditor {
public:
    explicit CodeEditor(std::string path = "");
    ~CodeEditor();

    CodeEditorBuffer& Buffer() { return m_buffer; }
    const CodeEditorBuffer& Buffer() const { return m_buffer; }
    TextEditor& Widget() { return m_editor; }
    const TextEditor& Widget() const { return m_editor; }

    // ---- document ----
    void SetText(const std::string& text);
    bool LoadFromFile(const std::string& path);
    // Writes the buffer to disk and validates Lua syntax; updates error markers and logs
    // "path:line: message" on syntax errors. Returns true when the file was written.
    bool SaveToFile(const std::string& path = "");
    bool HasSyntaxError() const { return m_syntaxError; }
    const std::string& LastError() const { return m_lastError; }
    int LastErrorLine() const { return m_lastErrorLine; } // 1-based, 0 = none

    // ---- error markers (1-based line numbers) ----
    void AddErrorMarker(int line1Based, const std::string& message);
    void ClearErrorMarkers();

    // ---- cursor ----
    void GoToLine(int line1Based);
    int CursorLine() const;   // 0-based
    int CursorColumn() const; // 0-based

    // ---- find / replace / comment (headless-testable) ----
    struct FindMatch {
        int line = 0; // 0-based
        int column = 0;
        int length = 0;
    };
    static bool FindNextMatch(const std::string& text, const std::string& needle, int fromLine,
                              int fromColumn, bool caseSensitive, bool wrap, FindMatch& out);
    static int ReplaceAllInText(std::string& text, const std::string& needle,
                                const std::string& replacement, bool caseSensitive);
    // Toggles a leading "-- " Lua comment on one line, keeping indentation.
    static std::string ToggleCommentLines(const std::string& text, int line);
    bool FindNext(const std::string& needle, bool caseSensitive);
    bool ReplaceCurrent(const std::string& needle, const std::string& replacement,
                        bool caseSensitive);
    int ReplaceAll(const std::string& needle, const std::string& replacement, bool caseSensitive);
    void ToggleLineComment();

    // ---- completion ----
    LuaCompletionResult ComputeCompletion(bool explicitTrigger);
    void OpenCompletion(bool explicitTrigger);
    void CloseCompletion();
    bool IsCompletionOpen() const { return m_completionOpen; }
    const LuaCompletionResult& Completion() const { return m_completion; }
    const std::vector<LuaCompletionItem>& CompletionItems() const { return m_completion.items; }
    int CompletionSelection() const { return m_completionSelection; }
    void MoveCompletionSelection(int delta);
    bool ApplyCompletion(int itemIndex);
    bool ApplySelectedCompletion() { return ApplyCompletion(m_completionSelection); }

    // ---- widget <-> buffer sync ----
    // Canonical text of the widget (TextEditor::GetText() adds a trailing newline quirk).
    std::string WidgetText() const;
    // Pulls widget edits into the buffer; returns true when the text changed.
    bool SyncFromWidget();
    void SyncWidgetFromBuffer();
    const std::string& CheckpointText() const { return m_checkpointText; }
    void SetCheckpointText(const std::string& text) { m_checkpointText = text; }

    // Swallows widget keyboard input for the current frame (shortcut actions such as Ctrl+/).
    void SuppressInputThisFrame();

    // ---- inline AI (Ctrl+K) ----
    // Captures the current line/selection and opens the inline instruction overlay.
    void OpenInlineAi(bool demo = false);
    // Applies an AI-generated full-document replacement through the undo-aware buffer path.
    void ApplyAiReplacement(const std::string& newText);
    InlineAiSession* InlineAi() { return m_inlineAi.get(); }

    // Called after programmatic edits (completion, comment toggle, replace all).
    std::function<void(CodeEditor&, const std::string& description)> onProgrammaticEdit;

    // ---- ImGui content (inside the workspace window) ----
    void DrawContent(EditorContext& ctx);

private:
    void ApplyPalette();
    void ApplyErrorMarkersToWidget();
    void ReplaceBufferText(const std::string& newText, const std::string& description);
    void UpdateCompletionFromCursor(bool explicitTrigger);
    void DrawCompletionPopup(const ImVec2& editorOrigin);

    CodeEditorBuffer m_buffer;
    TextEditor m_editor;
    std::string m_checkpointText;
    std::string m_childId;
    bool m_syntaxError = false;
    std::string m_lastError;
    int m_lastErrorLine = 0;

    bool m_completionOpen = false;
    LuaCompletionResult m_completion;
    int m_completionSelection = 0;
    bool m_suppressAutoComplete = false;
    int m_suppressInputFrame = -1;
    std::unique_ptr<InlineAiSession> m_inlineAi;
};

} // namespace ge::editor
