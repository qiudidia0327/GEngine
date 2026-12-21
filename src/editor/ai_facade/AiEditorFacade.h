#pragma once

#if defined(GE_ENABLE_AI) && GE_ENABLE_AI

#include "ai/EditorFacade.h"

#include <functional>
#include <string>
#include <vector>

namespace ge::editor {

struct EditorContext;
class SceneEditor;

// Editor-side implementation of ai::EditorFacade:
//  - inspects the current selection/active script for AI context
//  - applies approved AI proposals on the main thread through the scene editor commands
//    and a file-write ICommand on the shared UndoStack (so Ctrl+Z reverts AI edits too)
class AiEditorFacade : public ge::ai::EditorFacade {
public:
    AiEditorFacade(EditorContext* ctx, SceneEditor* sceneEditor,
                   std::function<std::string()> activeScriptProvider = {},
                   std::function<void(const std::string&)> onScriptApplied = {});
    ~AiEditorFacade() override = default;

    std::string DescribeSelection() const override;
    std::vector<std::string> SelectedNodeUids() const override;
    std::string ActiveScriptPath() const override;

    bool ApplyProposal(const ge::ai::AiProposal& proposal, std::string* outMessage) override;
    bool RejectProposal(const ge::ai::AiProposal& proposal, std::string* outMessage) override;
    void OpenScript(const std::string& path) override;
    bool ExecuteEditorAction(const std::string& action, std::string* outMessage) override;
    bool RunHeadlessTests(std::string* outOutput) override;

private:
    bool ApplyScriptWrite(const ge::ai::AiProposal& proposal, std::string* outMessage);
    bool ApplyCreateNode(const ge::ai::AiProposal& proposal, std::string* outMessage);
    bool ApplySetProperty(const ge::ai::AiProposal& proposal, std::string* outMessage);
    bool ApplyAddComponent(const ge::ai::AiProposal& proposal, std::string* outMessage);
    bool ApplyDeleteNode(const ge::ai::AiProposal& proposal, std::string* outMessage);
    bool ApplyRemoveComponent(const ge::ai::AiProposal& proposal, std::string* outMessage);

    EditorContext* m_ctx = nullptr;
    SceneEditor* m_sceneEditor = nullptr;
    std::function<std::string()> m_activeScriptProvider;
    std::function<void(const std::string&)> m_onScriptApplied;
};

} // namespace ge::editor

#endif
