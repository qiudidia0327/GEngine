#include "editor/EditorModules.h"

#include "core/Application.h"
#include "components/CameraComponent.h"
#include "components/LightComponent.h"
#include "components/MeshComponent.h"
#include "editor/blueprint_editor/BlueprintEditor.h"
#include "editor/i18n/I18n.h"
#include "editor/panels/Panels.h"
#include "editor/scene_editor/SceneEditor.h"
#include "editor/shell/EditorShell.h"
#include "platform/FileSystem.h"
#include "platform/Paths.h"
#include "scene/Node.h"
#include "scene/Scene.h"
#include "scene/SceneModule.h"
#include "scripting/ScriptModule.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

#if defined(GE_ENABLE_AI) && GE_ENABLE_AI
#include "ai/AiRuntime.h"
#include "editor/ai_facade/AiEditorFacade.h"
#include "editor/ai_panel/AiPanel.h"
#endif

#if defined(GE_BUILD_CODE_EDITOR) && GE_BUILD_CODE_EDITOR
#include "editor/code_editor/MultiTabCodeEditor.h"
#endif

namespace ge::editor {

namespace {

// Owns the workspace editors (blueprint canvas, Lua code editor; later scene editor / AI
// panel) and installs them into the EditorShell workspace hooks.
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
        ctx.openBlueprintFile = [this, &ctx](const std::string& path) -> bool {
            const std::string abs = fs::IsRegularFile(path) ? path : fs::JoinPath(paths::ProjectRoot(), path);
            if (!m_blueprintEditor.LoadFromFile(abs)) return false;
            ctx.SetWorkspace(Workspace::Blueprint);
            ctx.statusMessage = std::string(tr("fm.opened_blueprint")) + ": " + path;
            return true;
        };
        shell->AddSaveHandler([this](EditorContext& c, bool saveAs) -> bool {
            if (c.workspace == Workspace::Blueprint) {
                const bool ok = m_blueprintEditor.SaveToFile(saveAs ? "" : m_blueprintEditor.FilePath());
                c.statusMessage = ok ? "Blueprint saved" : "Blueprint save failed";
                return true;
            }
            return false;
        });

        // ---- Scene editor (stage 12) ----
        m_sceneEditor.SetUndoStack(&ctx.undo);
        m_sceneEditor.SetContext(&ctx);
        ctx.sceneEditor = &m_sceneEditor;
        ctx.onSceneReset = [this]() { m_sceneEditor.OnSceneReloaded(); };
        SceneEditor* sceneEditor = &m_sceneEditor;
        auto drawSceneWorkspace = [sceneEditor](EditorContext& c) {
            sceneEditor->DrawViewport(c);
        };
        // The main "Scene" workspace picks the 3D viewport automatically when the scene has
        // 3D content (mesh/light/perspective camera), otherwise stays on the 2D editor.
        ctx.workspaceContent[static_cast<int>(Workspace::Scene)] = [sceneEditor](EditorContext& c) {
            bool has3D = false;
            ge::Scene* scene = c.sceneModule != nullptr ? &c.sceneModule->GetScene()
                                                         : (c.sceneEditor != nullptr ? c.sceneEditor->GetScene() : nullptr);
            if (scene != nullptr && scene->Root() != nullptr) {
                std::function<void(const Node*)> visit = [&](const Node* n) {
                    if (n == nullptr || has3D) return;
                    if (n->GetComponent<MeshComponent>() != nullptr ||
                        n->GetComponent<LightComponent>() != nullptr) {
                        has3D = true;
                        return;
                    }
                    if (const CameraComponent* cam = n->GetComponent<CameraComponent>()) {
                        if (!cam->orthographic) {
                            has3D = true;
                            return;
                        }
                    }
                    for (const auto& child : n->Children()) visit(child.get());
                };
                visit(scene->Root());
            }
            if (has3D) DrawScene3DViewport(c);
            else sceneEditor->DrawViewport(c);
        };
        ctx.workspaceContent[static_cast<int>(Workspace::Scene2D)] = drawSceneWorkspace;
        ctx.workspaceContent[static_cast<int>(Workspace::Scene3D)] = [](EditorContext& c) {
            DrawScene3DViewport(c);
        };
        ctx.shortcuts.SetAction("delete_selection", [this, &ctx]() {
            if (ctx.workspace != Workspace::Scene && ctx.workspace != Workspace::Scene2D) return;
            if (m_sceneEditor.IsEditable()) m_sceneEditor.DeleteSelected();
        });

#if defined(GE_BUILD_CODE_EDITOR) && GE_BUILD_CODE_EDITOR
        // ---- Lua code editor (stage 10) ----
        m_codeEditor.SetUndoStack(&ctx.undo);
        m_codeEditor.SetSavedCallback([&ctx](const std::string& path) {
            int reloaded = 0;
            if (ctx.scriptModule != nullptr) {
                reloaded = ctx.scriptModule->GetVM().ReloadScript(path);
            }
            if (ctx.playState != PlayState::Stopped) {
                ctx.statusMessage =
                    reloaded > 0
                        ? "Script saved - reloaded and re-running (" + std::to_string(reloaded) + " node(s))"
                        : "Script saved - press Play to re-run";
            } else if (reloaded > 0) {
                ctx.statusMessage =
                    "Script saved - hot reloaded on " + std::to_string(reloaded) + " node(s)";
            }
        });
        if (fs::Exists(fs::JoinPath(paths::ProjectRoot(), "assets/scripts/smoke_rotator.gelua"))) {
            m_codeEditor.OpenFile("assets/scripts/smoke_rotator.gelua", true);
        }
        MultiTabCodeEditor* code = &m_codeEditor;
        ctx.workspaceContent[static_cast<int>(Workspace::Script)] = [code](EditorContext& c) {
            code->Draw(c);
        };
        shell->AddSaveHandler([this](EditorContext& c, bool saveAs) -> bool {
            if (c.workspace == Workspace::Script) {
                if (m_codeEditor.TabCount() == 0) return false;
                (void)saveAs; // script tabs save in place
                m_codeEditor.SaveActive();
                c.statusMessage = m_codeEditor.StatusMessage();
                return true;
            }
            return false;
        });
        ctx.undoHandler = [this, &ctx](bool redo) -> bool {
            if (ctx.workspace != Workspace::Script) return false;
            if (m_codeEditor.TabCount() == 0) return false;
            return m_codeEditor.UndoRedo(redo);
        };
        ctx.openScriptFile = [this, &ctx](const std::string& path) -> bool {
            if (m_codeEditor.OpenFile(path, true) == nullptr) return false;
            ctx.SetWorkspace(Workspace::Script);
            return true;
        };
        ctx.jumpToScriptLocation = [this, &ctx](const std::string& path, int line,
                                                const std::string& message) -> bool {
            if (!m_codeEditor.ShowError(path, line, message)) return false;
            ctx.SetWorkspace(Workspace::Script);
            return true;
        };
        // Script-context shortcuts (only fire while the Script workspace is focused).
        ShortcutManager& sm = ctx.shortcuts;
        sm.SetAction("find", [this, &ctx]() {
            if (ctx.workspace != Workspace::Script) return;
            if (CodeEditor* ed = m_codeEditor.ActiveEditor()) ed->SuppressInputThisFrame();
            m_codeEditor.OpenFindBar();
        });
        sm.SetAction("goto_line", [this, &ctx]() {
            if (ctx.workspace != Workspace::Script) return;
            if (CodeEditor* ed = m_codeEditor.ActiveEditor()) ed->SuppressInputThisFrame();
            m_codeEditor.OpenGotoBar();
        });
        sm.SetAction("toggle_comment", [this, &ctx]() {
            if (ctx.workspace != Workspace::Script) return;
            CodeEditor* ed = m_codeEditor.ActiveEditor();
            if (ed == nullptr) return;
            ed->SuppressInputThisFrame();
            ed->ToggleLineComment();
        });
        sm.SetAction("autocomplete", [this, &ctx]() {
            if (ctx.workspace != Workspace::Script) return;
            CodeEditor* ed = m_codeEditor.ActiveEditor();
            if (ed == nullptr) return;
            ed->SuppressInputThisFrame();
            ed->OpenCompletion(true);
        });
#endif
        // ---- project switching from the start hub / open project flow ----
        ctx.openProject = [this, &ctx](const std::string& projectDir) -> bool {
            if (ctx.sceneModule == nullptr) return false;
            if (ctx.playState != PlayState::Stopped) ctx.Stop();
            if (ctx.scriptModule != nullptr) ctx.scriptModule->StopScripts();
            if (!ctx.sceneModule->OpenProject(projectDir)) return false;
            if (ctx.onSceneReset) ctx.onSceneReset();
#if defined(GE_BUILD_CODE_EDITOR) && GE_BUILD_CODE_EDITOR
            m_codeEditor.CloseAll();
            const std::vector<std::string> scripts = m_codeEditor.ListProjectScripts();
            if (!scripts.empty()) m_codeEditor.OpenFile(scripts.front(), true);
#endif
            m_blueprintEditor.NewGraph("Blueprint");
            ctx.selectedAssetPath.clear();
            ctx.selectedNode = nullptr;
            ctx.statusMessage = tr("welcome.opened") + ": " + paths::ProjectRoot();
#if defined(GE_ENABLE_AI) && GE_ENABLE_AI
            if (m_aiRuntime) {
                m_aiRuntime->SetScene(ctx.sceneModule != nullptr ? &ctx.sceneModule->GetScene()
                                                                : nullptr);
            }
#endif
            return true;
        };
#if defined(GE_ENABLE_AI) && GE_ENABLE_AI
        // ---- AI assistant runtime (stage 15): agent core, tool registry, bridge server ----
        {
            m_aiRuntime = std::make_unique<ai::AiRuntime>();
            std::function<std::string()> activeScript;
#if defined(GE_BUILD_CODE_EDITOR) && GE_BUILD_CODE_EDITOR
            activeScript = [this]() -> std::string {
                if (CodeEditor* ed = m_codeEditor.ActiveEditor()) return ed->Buffer().path;
                return std::string();
            };
#endif
            std::function<void(const std::string&)> onScriptApplied = [this, &ctx](
                                                                        const std::string& path) {
#if defined(GE_BUILD_CODE_EDITOR) && GE_BUILD_CODE_EDITOR
                m_codeEditor.ReloadIfOpen(path);
#endif
                if (ctx.scriptModule != nullptr) {
                    ctx.scriptModule->GetVM().ReloadScript(path);
                }
                ctx.statusMessage = "AI applied script change: " + path;
            };
            m_aiFacade = std::make_unique<AiEditorFacade>(&ctx, &m_sceneEditor,
                                                          std::move(activeScript),
                                                          std::move(onScriptApplied));
            m_aiRuntime->Initialize(m_sceneEditor.GetScene(), m_aiFacade.get());
            ctx.aiRuntime = m_aiRuntime.get();
            ctx.workspaceContent[static_cast<int>(Workspace::AI)] = [](EditorContext& c) {
                DrawAiWorkspace(c);
            };
        }
#endif
        return true;
    }

    void OnUpdate(float dt) override {
        (void)dt;
#if defined(GE_ENABLE_AI) && GE_ENABLE_AI
        if (m_aiRuntime) m_aiRuntime->Update();
#endif
    }

    BlueprintEditor& Blueprint() { return m_blueprintEditor; }
    SceneEditor& Scene() { return m_sceneEditor; }

#if defined(GE_BUILD_CODE_EDITOR) && GE_BUILD_CODE_EDITOR
    MultiTabCodeEditor& Code() { return m_codeEditor; }
#endif

private:
    BlueprintEditor m_blueprintEditor;
    SceneEditor m_sceneEditor;
#if defined(GE_BUILD_CODE_EDITOR) && GE_BUILD_CODE_EDITOR
    MultiTabCodeEditor m_codeEditor;
#endif
#if defined(GE_ENABLE_AI) && GE_ENABLE_AI
    std::unique_ptr<ai::AiRuntime> m_aiRuntime;
    std::unique_ptr<AiEditorFacade> m_aiFacade;
#endif
};

} // namespace

void RegisterEditorModules(Application& app) {
    app.RegisterModule(std::make_unique<EditorWorkspaceModule>());
}

} // namespace ge::editor
