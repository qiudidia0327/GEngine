#pragma once

// Inline AI (Ctrl+K) for the built-in code editor.
//
// The session state machine (Idle/Input/Generating/Preview/Error) and the pure
// replacement/diff helpers are UI-free and unit-testable. The ImGui overlay is
// drawn by Draw() inside CodeEditor::DrawContent.

#include "ai/AiRuntime.h"

#include <functional>
#include <string>

struct ImVec2;

namespace ge::editor {

class CodeEditor;
struct EditorContext;

enum class InlineAiState { Idle, Input, Generating, Preview, Error };

// Snapshot of the editor region captured when the user opens the inline box.
struct InlineAiRequest {
    std::string file;
    std::string language;
    int targetLine = 0; // 0-based
    std::string lineText;
    std::string selectionText;
    size_t selectionOffset = static_cast<size_t>(-1); // best-effort 0-based offset
    std::string beforeLines;
    std::string afterLines;
    std::string originalText;
    bool hasSelection = false;
    std::string instruction;
};

// Async request sink wired by CodeEditor to AiRuntime::RequestInlineEdit.
using InlineRequester =
    std::function<void(const std::string& instruction, const ai::InlineEditContext& context,
                       std::function<void(const ai::InlineEditResult&)> done)>;
using InlineCanceller = std::function<void()>;

class InlineAiSession {
public:
    InlineAiSession() = default;

    void SetRequester(InlineRequester requester) { m_requester = std::move(requester); }
    void SetCanceller(InlineCanceller canceller) { m_canceller = std::move(canceller); }

    // Opens the single-line instruction box (state -> Input).
    void Open(const InlineAiRequest& request);
    // Screenshot/demo path: jumps straight to a canned preview without network.
    void OpenDemo(const InlineAiRequest& request);

    void Submit(const std::string& instruction);
    void HandleResult(const ai::InlineEditResult& result);
    void Accept(CodeEditor& editor);
    void Reject();
    void Regenerate();
    void Cancel();
    void Close();

    void Draw(CodeEditor& editor, EditorContext& ctx, const ImVec2& editorOrigin);

    InlineAiState State() const { return m_state; }
    const InlineAiRequest& Request() const { return m_request; }
    const std::string& Diff() const { return m_diff; }
    const std::string& NewText() const { return m_newText; }
    const std::string& ErrorMessage() const { return m_error; }
    const std::string& Instruction() const { return m_instruction; }
    bool IsDemo() const { return m_demo; }

private:
    void StartGeneration();
    void BuildContext(ai::InlineEditContext& out) const;
    void EnterPreview(const std::string& reply);

    InlineAiState m_state = InlineAiState::Idle;
    InlineAiRequest m_request;
    InlineRequester m_requester;
    InlineCanceller m_canceller;

    char m_instructionBuf[1024] = "";
    std::string m_instruction;
    std::string m_reply;
    std::string m_newText;
    std::string m_diff;
    std::string m_error;
    bool m_demo = false;
    bool m_needFocus = false;
    bool m_popupOpen = false;
};

// Extracts code from a model reply: fenced ```lang block preferred, otherwise trimmed text.
std::string ExtractCodeBlock(const std::string& reply);

// Builds the full replacement document + unified diff for a line/selection edit.
// Returns false when the target cannot be located or the replacement is empty.
bool BuildInlineReplacement(const std::string& originalText, const InlineAiRequest& request,
                             const std::string& reply, std::string* outNewText,
                             std::string* outDiff);

// Collects `count` lines before (before=true) or after targetLine (0-based).
std::string ExtractContextLines(const std::string& text, int targetLine, int count, bool before);

} // namespace ge::editor
