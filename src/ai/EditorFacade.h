#pragma once

#include "ai/AiTypes.h"

#include <string>
#include <vector>

namespace ge::ai {

// Bridge between the AI core (ge_ai, no ImGui/editor dependency) and the editor.
// The editor implements this interface; AgentCore uses it to inspect the current selection
// and to apply/reject approved proposals on the main thread (through UndoStack).
class EditorFacade {
public:
    virtual ~EditorFacade() = default;

    // ---- read-only context ----
    virtual std::string DescribeSelection() const { return std::string(); }
    virtual std::vector<std::string> SelectedNodeUids() const { return {}; }
    virtual std::string ActiveScriptPath() const { return std::string(); }

    // ---- proposals (main thread, undoable) ----
    // Applies an approved proposal via the editor's UndoStack. Returns false and fills
    // outMessage when the proposal cannot be applied (e.g. stale uid, locked Play mode).
    virtual bool ApplyProposal(const AiProposal& proposal, std::string* outMessage) = 0;
    virtual bool RejectProposal(const AiProposal& proposal, std::string* outMessage) {
        if (outMessage != nullptr) *outMessage = "rejected";
        (void)proposal;
        return true;
    }

    // ---- editor actions ----
    virtual void OpenScript(const std::string& path) { (void)path; }
    // "play" | "stop" | other editor actions requested by execute-class tools.
    virtual bool ExecuteEditorAction(const std::string& action, std::string* outMessage) {
        (void)action;
        if (outMessage != nullptr) *outMessage = "editor action not available";
        return false;
    }
    virtual bool RunHeadlessTests(std::string* outOutput) {
        if (outOutput != nullptr) *outOutput = "headless tests not available";
        return false;
    }
};

} // namespace ge::ai
