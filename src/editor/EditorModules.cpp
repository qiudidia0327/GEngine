#include "editor/EditorModules.h"

#include "core/Application.h"
#include "editor/blueprint_editor/BlueprintEditor.h"
#include "editor/shell/EditorShell.h"

namespace ge::editor {

namespace {

// Owns the workspace editors (blueprint canvas, later code editor / scene editor / AI panel)
// and installs them into the EditorShell workspace hooks.
class EditorWorkspaceModule : public IModule {
public:
    const char* Name() const override { return "EditorWorkspaceModule"; }

    bool OnInitialize(Application& app) override {
        EditorShell* shell = app.FindModule<EditorShell>();
        if (shell == nullptr) return true;
        EditorContext& ctx = shell->Context();

        // ---- Blueprint editor (stage 9) ----
        m_blueprintEditor.SetUndoStack(&ctx.undo);
        m_blueprintEditor.NewGraph("Blueprint");
        BlueprintEditor* bp = &m_blueprintEditor;
        ctx.workspaceContent[static_cast<int>(Workspace::Blueprint)] = [bp](EditorContext& c) {
            bp->Draw(c);
        };
        shell->AddSaveHandler([this](EditorContext& c, bool saveAs) -> bool {
            if (c.workspace == Workspace::Blueprint) {
                const bool ok = m_blueprintEditor.SaveToFile(saveAs ? "" : m_blueprintEditor.FilePath());
                c.statusMessage = ok ? "Blueprint saved" : "Blueprint save failed";
                return true;
            }
            return false;
        });

        return true;
    }

    BlueprintEditor& Blueprint() { return m_blueprintEditor; }

private:
    BlueprintEditor m_blueprintEditor;
};

} // namespace

void RegisterEditorModules(Application& app) {
    app.RegisterModule(std::make_unique<EditorWorkspaceModule>());
}

} // namespace ge::editor
