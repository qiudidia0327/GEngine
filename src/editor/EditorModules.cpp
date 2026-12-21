#include "editor/EditorModules.h"

#include "core/Application.h"
#include "core/ErrorCode.h"
#include "components/CameraComponent.h"
#include "components/LightComponent.h"
#include "components/MeshComponent.h"
#include "editor/blueprint_editor/BlueprintEditor.h"
#include "editor/i18n/I18n.h"
#include "editor/panels/Panels.h"
#include "editor/panels/SheetWorkspace.h"
#include "editor/scene_editor/SceneEditor.h"
#include "editor/shell/EditorShell.h"
#include "log/Logger.h"
#include "platform/FileSystem.h"
#include "platform/Paths.h"
#include "platform/Process.h"
#include "scene/Node.h"
#include "scene/Scene.h"
#include "scene/SceneModule.h"
#include "scene/SceneSerializer.h"
#include "scripting/ScriptModule.h"
#include "nlohmann/json.hpp"

#include <cctype>
#include <cstdlib>
#include <ctime>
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

// GEngine 4.0 workspace modules. Each module exposes RegisterXxxWorkspace(EditorShell&),
// installs its own workspaceContent slot / save handler / shortcuts, and is linked in via
// its cmake/modules/<module>.cmake fragment. Missing headers simply disable the workspace.
#if __has_include("editor/anim_editor/AnimationEditor.h")
#include "editor/anim_editor/AnimationEditor.h"
#define GE_HAS_ANIM_EDITOR 1
#endif
#if __has_include("editor/audio_editor/AudioEditor.h")
#include "editor/audio_editor/AudioEditor.h"
#define GE_HAS_AUDIO_EDITOR 1
#endif
#if __has_include("editor/tilemap_editor/TileMapEditor.h")
#include "editor/tilemap_editor/TileMapEditor.h"
#define GE_HAS_TILEMAP_EDITOR 1
#endif
#if __has_include("physics/Physics3DEditor.h")
#include "physics/Physics3DEditor.h"
#define GE_HAS_PHYSICS3D_EDITOR 1
#endif
#if __has_include("editor/lighting/LightingPanel.h")
#include "editor/lighting/LightingPanel.h"
#define GE_HAS_LIGHTING_PANEL 1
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
        m_shell = shell;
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
        // GESheet 事件表 workspace: "当…就…" form logic for users who don't use blueprints yet.
        ctx.workspaceContent[static_cast<int>(Workspace::Sheet)] = [](EditorContext& c) {
            DrawSheetWorkspace(c);
        };
        ctx.shortcuts.SetAction("delete_selection", [this, &ctx]() {
            if (ctx.workspace != Workspace::Scene && ctx.workspace != Workspace::Scene2D) return;
            if (m_sceneEditor.IsEditable()) m_sceneEditor.DeleteSelected();
        });
        // Ctrl+D / F2 route to the active workspace (scene tree/viewport or blueprint canvas).
        ctx.duplicateSelection = [this, &ctx]() {
            if (ctx.workspace == Workspace::Blueprint) {
                m_blueprintEditor.DuplicateSelected();
                return;
            }
            if (ctx.workspace == Workspace::Scene || ctx.workspace == Workspace::Scene2D ||
                ctx.workspace == Workspace::Scene3D) {
                if (m_sceneEditor.IsEditable()) m_sceneEditor.DuplicateSelected();
            }
        };
        ctx.renameSelection = [this, &ctx]() {
            if (ctx.workspace == Workspace::Scene || ctx.workspace == Workspace::Scene2D ||
                ctx.workspace == Workspace::Scene3D) {
                BeginSceneTreeRename(ctx);
            }
        };
        // Autosave snapshot + crash recovery (scene + dirty script tabs).
        ctx.writeAutosave = [this, &ctx](const std::string& dir) {
            nlohmann::json manifest = nlohmann::json::object();
            manifest["cleanExit"] = false;
            manifest["time"] = static_cast<long long>(std::time(nullptr));
            if (ctx.sceneModule != nullptr &&
                ctx.sceneModule->GetScene().Root() != nullptr) {
                const std::string snap = fs::JoinPath(dir, "scene.gescene");
                if (SceneSerializer::SaveToFile(ctx.sceneModule->GetScene(), snap)) {
                    manifest["scene"] = "scene.gescene";
                    manifest["sceneSource"] = ctx.sceneModule->LoadedPath();
                }
            }
#if defined(GE_BUILD_CODE_EDITOR) && GE_BUILD_CODE_EDITOR
            nlohmann::json scripts = nlohmann::json::array();
            fs::CreateDirectories(fs::JoinPath(dir, "scripts"));
            for (int i = 0; i < m_codeEditor.TabCount(); ++i) {
                const CodeEditor* ed = m_codeEditor.EditorAt(i);
                if (ed == nullptr || !ed->Buffer().IsDirty() || ed->Buffer().path.empty()) continue;
                const std::string& path = ed->Buffer().path;
                std::string safeName;
                for (char ch : path) {
                    const unsigned char uc = static_cast<unsigned char>(ch);
                    safeName += (std::isalnum(uc) || ch == '.' || ch == '-' || ch == '_')
                                    ? ch
                                    : '_';
                }
                const std::string rel = "scripts/" + safeName;
                if (!fs::WriteTextFile(fs::JoinPath(dir, rel), ed->Buffer().text)) continue;
                nlohmann::json entry = nlohmann::json::object();
                entry["path"] = path;
                entry["file"] = rel;
                scripts.push_back(std::move(entry));
            }
            manifest["scripts"] = std::move(scripts);
#endif
            fs::WriteTextFile(fs::JoinPath(dir, "manifest.json"), manifest.dump(2) + "\n");
        };
        ctx.recoverAutosave = [this, &ctx](const std::string& dir) -> bool {
            std::string text;
            if (!fs::ReadTextFile(fs::JoinPath(dir, "manifest.json"), text)) return false;
            const nlohmann::json manifest = nlohmann::json::parse(text, nullptr, false);
            if (manifest.is_discarded() || !manifest.is_object()) return false;
            bool any = false;
            if (ctx.sceneModule != nullptr && manifest.contains("scene") &&
                manifest["scene"].is_string()) {
                const std::string snap = fs::JoinPath(dir, manifest["scene"].get<std::string>());
                if (fs::IsRegularFile(snap) &&
                    SceneSerializer::LoadFromFile(ctx.sceneModule->GetScene(), snap)) {
                    if (ctx.onSceneReset) ctx.onSceneReset();
                    any = true;
                }
            }
#if defined(GE_BUILD_CODE_EDITOR) && GE_BUILD_CODE_EDITOR
            if (manifest.contains("scripts") && manifest["scripts"].is_array()) {
                for (const auto& s : manifest["scripts"]) {
                    if (!s.is_object()) continue;
                    const std::string path = s.value("path", std::string());
                    const std::string file = s.value("file", std::string());
                    std::string content;
                    if (path.empty() || file.empty() ||
                        !fs::ReadTextFile(fs::JoinPath(dir, file), content)) {
                        continue;
                    }
                    if (CodeEditor* ed = m_codeEditor.OpenFile(path, false)) {
                        ed->SetText(content);
                        any = true;
                    }
                }
            }
#endif
            return any;
        };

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

        // ---- Godot-style separate game window (Play opens the real game in its own OS window) ----
        // The editor viewport only draws its own scene preview (SceneModule drops Lua
        // WorldDrawList/HUD commands when the editor is up), so Lua-drawn games such as
        // templates/zombie_rogue would run invisibly in-editor. Play therefore launches the
        // standalone GERuntime (sitting next to the editor binary) against the current project;
        // Stop / project switch / editor exit terminates it (Job Object kill-on-close).
        {
            std::string runtimeExe = fs::JoinPath(paths::ExecutableDir(), "GERuntime.exe");
            if (!fs::IsRegularFile(runtimeExe)) {
                const std::string alt = fs::JoinPath(paths::ExecutableDir(), "GERuntime");
                if (fs::IsRegularFile(alt)) runtimeExe = alt;
            }
            // Never spawn a visible window from headless / automated (agent) editor runs.
            if (app.IsHeadless()) {
                // leave hooks unset: headless callers use in-editor simulation
            } else if (fs::IsRegularFile(runtimeExe)) {
                ctx.launchGameWindow = [this, runtimeExe, &ctx]() -> bool {
                    if (m_gameWindow != 0 && platform::IsVisibleProcessRunning(m_gameWindow)) {
                        return true;
                    }
                    // Escape hatch for automated UI tests / debugging: keep in-editor simulation.
                    if (const char* embed = std::getenv("GE_EMBED_PLAY");
                        embed != nullptr && std::string(embed) == "1") {
                        return false;
                    }
                    std::vector<std::string> args = {"--no-agent", "--project", paths::ProjectRoot()};
                    std::string scenePath;
                    if (ctx.sceneModule != nullptr) {
                        const std::string& loaded = ctx.sceneModule->LoadedPath();
                        if (!loaded.empty() && fs::IsRegularFile(loaded)) {
                            scenePath = loaded;
                            args.push_back("--scene");
                            args.push_back(scenePath);
                        }
                    }
                    std::string error;
                    m_gameWindow = platform::LaunchVisibleProcess(runtimeExe, args,
                                                                  paths::ProjectRoot(), &error);
                    if (m_gameWindow == 0) {
                        GE_WARNF("editor", ErrorCode::Ok,
                                 "Game window launch failed (%s); falling back to in-editor play",
                                 error.c_str());
                        return false;
                    }
                    GE_INFOF("editor", ErrorCode::Ok,
                             "Game window launched: %s --project %s (scene='%s', pid-window handle=%llu)",
                             runtimeExe.c_str(), paths::ProjectRoot().c_str(), scenePath.c_str(),
                             static_cast<unsigned long long>(m_gameWindow));
                    return true;
                };
                ctx.isGameWindowRunning = [this]() -> bool {
                    return m_gameWindow != 0 && platform::IsVisibleProcessRunning(m_gameWindow);
                };
                ctx.closeGameWindow = [this]() {
                    if (m_gameWindow == 0) return;
                    platform::TerminateVisibleProcess(m_gameWindow);
                    m_gameWindow = 0;
                    GE_INFOF("editor", ErrorCode::Ok, "Game window closed");
                };
            } else {
                GE_WARNF("editor", ErrorCode::Ok,
                         "GERuntime not found next to the editor (%s); Play will simulate in-editor",
                         runtimeExe.c_str());
            }
        }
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
        // ---- GEngine 4.0 workspace modules (animation / audio lab / tile map) ----
#if defined(GE_HAS_ANIM_EDITOR) && GE_HAS_ANIM_EDITOR
        RegisterAnimationWorkspace(*m_shell);
#endif
#if defined(GE_HAS_AUDIO_EDITOR) && GE_HAS_AUDIO_EDITOR
        RegisterAudioWorkspace(*m_shell);
#endif
#if defined(GE_HAS_TILEMAP_EDITOR) && GE_HAS_TILEMAP_EDITOR
        RegisterTileMapWorkspace(*m_shell);
#endif
#if defined(GE_HAS_PHYSICS3D_EDITOR) && GE_HAS_PHYSICS3D_EDITOR
        RegisterPhysics3DEditorHooks(*m_shell);
#endif
#if defined(GE_HAS_LIGHTING_PANEL) && GE_HAS_LIGHTING_PANEL
        RegisterLightingInspector();
#endif
        return true;
    }

    void OnUpdate(float dt) override {
        (void)dt;
        // Detect a game window closed by the user (Alt+F4 / title-bar X) and reset PlayState.
        if (m_shell != nullptr) m_shell->Context().PollPlayState();
#if defined(GE_ENABLE_AI) && GE_ENABLE_AI
        if (m_aiRuntime) m_aiRuntime->Update();
#endif
    }

    void OnShutdown() override {
        // Kill-on-close job also covers a crash; this handles the normal editor exit path.
        if (m_gameWindow != 0) {
            platform::TerminateVisibleProcess(m_gameWindow);
            m_gameWindow = 0;
        }
    }

    BlueprintEditor& Blueprint() { return m_blueprintEditor; }
    SceneEditor& Scene() { return m_sceneEditor; }

#if defined(GE_BUILD_CODE_EDITOR) && GE_BUILD_CODE_EDITOR
    MultiTabCodeEditor& Code() { return m_codeEditor; }
#endif

private:
    EditorShell* m_shell = nullptr;
    platform::VisibleProcessHandle m_gameWindow = 0;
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
