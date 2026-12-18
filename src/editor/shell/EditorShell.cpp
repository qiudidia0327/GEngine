#define SDL_MAIN_HANDLED
#include "editor/shell/EditorShell.h"

#include "core/Application.h"
#include "core/ErrorCode.h"
#include "core/Version.h"
#include "editor/i18n/I18n.h"
#include "editor/ai_panel/AiPanel.h"
#include "editor/onboarding/Onboarding.h"
#include "editor/panels/Panels.h"
#include "editor/theme/GodotTheme.h"
#include "editor/ui/Widgets.h"
#include "editor/welcome/WelcomeScreen.h"
#include "log/Logger.h"
#include "platform/FileSystem.h"
#include "platform/Paths.h"
#include "scene/SceneModule.h"
#include "scene/SceneSerializer.h"
#include "scripting/ScriptModule.h"

#include "nlohmann/json.hpp"
#include "imgui.h"
#include "imgui_impl_opengl3.h"
#include "imgui_impl_sdl2.h"
#include "imgui_internal.h"

#include <SDL.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <string>

namespace ge::editor {

namespace {
constexpr float kToolbarHeight = 44.0f;
constexpr float kStatusBarHeight = 24.0f;

std::string UserSettingsPath() {
    return fs::JoinPath(paths::ProjectRoot(), "user_settings.json");
}

std::string LoadLanguageSetting() {
    std::string text;
    if (!fs::ReadTextFile(UserSettingsPath(), text)) return "zh-CN";
    const nlohmann::json doc = nlohmann::json::parse(text, nullptr, false);
    if (!doc.is_discarded() && doc.is_object() && doc.contains("language") &&
        doc["language"].is_string()) {
        return doc["language"].get<std::string>();
    }
    return "zh-CN";
}

void SaveLanguageSetting(const std::string& language) {
    nlohmann::json doc = nlohmann::json::object();
    std::string existing;
    if (fs::Exists(UserSettingsPath()) && fs::ReadTextFile(UserSettingsPath(), existing)) {
        const nlohmann::json parsed = nlohmann::json::parse(existing, nullptr, false);
        if (!parsed.is_discarded() && parsed.is_object()) doc = parsed;
    }
    doc["language"] = language;
    fs::WriteTextFile(UserSettingsPath(), doc.dump(2) + "\n");
}
} // namespace

void RegisterEditorShell(Application& app) {
    app.RegisterModule(std::make_unique<EditorShell>());
}

bool EditorShell::OnInitialize(Application& app) {
    I18n::Get().Initialize(LoadLanguageSetting());

    m_ctx.app = &app;
    m_ctx.sceneModule = app.FindModule<SceneModule>();
    m_ctx.scriptModule = app.FindModule<ScriptModule>();

    if (app.IsHeadless()) {
        m_active = false;
        return true;
    }
    Window* window = app.GetWindow();
    if (window == nullptr || !window->HasGL()) {
        GE_WARN("editor", ErrorCode::WindowInitFailed,
                "EditorShell requires a window with a GL context; running without UI");
        m_active = false;
        return true;
    }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.IniFilename = "imgui.ini";

    const float uiScale = window->DpiScale() > 0.0f ? window->DpiScale() : 1.0f;
    m_ctx.uiScale = uiScale;
    theme::GodotTheme::Apply(uiScale);
    theme::GodotTheme::LoadFonts(theme::GodotTheme::kFontSize * uiScale);

    ImGui_ImplSDL2_InitForOpenGL(static_cast<SDL_Window*>(window->NativeHandle()),
                                 window->GLContext());
    ImGui_ImplOpenGL3_Init("#version 330");
    window->SetEventHook([](const SDL_Event& event) { ImGui_ImplSDL2_ProcessEvent(&event); });

    // Direct --project/--scene launches skip the start hub; plain launches show it first.
    const AppOptions& options = app.Options();
    m_showWelcome = options.projectDir.empty() && options.scenePath.empty();
    m_ctx.showOnboarding = false;

    // Editor starts in editing mode: simulation is stopped until the user presses Play.
    if (m_ctx.sceneModule != nullptr) m_ctx.sceneModule->SetSimulationEnabled(false);
    m_ctx.playState = PlayState::Stopped;

    RegisterShortcuts();
    m_ctx.shortcuts.LoadFromFile(fs::JoinPath(paths::ProjectRoot(), "user_settings.json"));
    Onboarding::Get().LoadFromFile(UserSettingsPath());
    if (!m_showWelcome) m_ctx.showOnboarding = Onboarding::Get().ShouldShowOnFirstRun();

    log::Logger::Get().SetOutputSink([this](log::Level level, int code, const std::string& module,
                                            const std::string& message, const std::string& raw) {
        m_ctx.AddLog(level, code, module, message, raw);
    });

    m_active = true;
    GE_INFO("editor", ErrorCode::Ok, "EditorShell initialized (Godot-style docking layout)");
    return true;
}

void EditorShell::OnShutdown() {
    if (!m_active) {
        log::Logger::Get().SetOutputSink(nullptr);
        return;
    }
    log::Logger::Get().SetOutputSink(nullptr);
    m_ctx.shortcuts.SaveToFile(fs::JoinPath(paths::ProjectRoot(), "user_settings.json"));
    if (Window* window = m_ctx.app != nullptr ? m_ctx.app->GetWindow() : nullptr) {
        window->SetEventHook(nullptr);
    }
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplSDL2_Shutdown();
    ImGui::DestroyContext();
    m_active = false;
}

void EditorShell::RegisterShortcuts() {
    ShortcutManager& sm = m_ctx.shortcuts;
    sm.RegisterDefaults();
    sm.SetAction("save", [this]() { RequestSave(false); });
    sm.SetAction("save_as", [this]() { RequestSave(true); });
    sm.SetAction("undo", [this]() {
        if (m_ctx.undoHandler && m_ctx.undoHandler(false)) return;
        if (m_ctx.undo.Undo()) m_ctx.statusMessage = std::string("Undo: ") + m_ctx.undo.RedoName();
    });
    sm.SetAction("redo", [this]() {
        if (m_ctx.undoHandler && m_ctx.undoHandler(true)) return;
        if (m_ctx.undo.Redo()) m_ctx.statusMessage = std::string("Redo: ") + m_ctx.undo.UndoName();
    });
    sm.SetAction("new", [this]() { m_ctx.showProjectWizard = true; });
    sm.SetAction("play", [this]() { m_ctx.Play(); });
    sm.SetAction("pause", [this]() { m_ctx.PauseResume(); });
    sm.SetAction("stop", [this]() { m_ctx.Stop(); });
    for (int i = 0; i < static_cast<int>(Workspace::Count); ++i) {
        const std::string id = "workspace_" + std::to_string(i + 1);
        sm.SetAction(id, [this, i]() { m_ctx.SetWorkspace(static_cast<Workspace>(i)); });
    }
}

bool EditorShell::RequestSave(bool saveAs) {
    // Give specialized editors (blueprint / script / scene) the first chance to consume the save.
    for (auto& handler : m_saveHandlers) {
        if (handler && handler(m_ctx, saveAs)) return true;
    }
    if (m_ctx.sceneModule != nullptr) {
        const std::string path = m_ctx.sceneModule->LoadedPath().empty()
                                     ? fs::JoinPath(paths::ProjectRoot(), "assets/scenes/smoke.gescene")
                                     : m_ctx.sceneModule->LoadedPath();
        if (SceneSerializer::SaveToFile(m_ctx.sceneModule->GetScene(), path)) {
            m_ctx.statusMessage = tr("menu.file.save");
            return true;
        }
    }
    return false;
}

void EditorShell::BuildDefaultLayout(unsigned int dockId, const ImGuiViewport* viewport) {
    ImGui::DockBuilderRemoveNode(dockId);
    ImGui::DockBuilderAddNode(dockId, ImGuiDockNodeFlags_DockSpace);
    ImGui::DockBuilderSetNodeSize(dockId, viewport->WorkSize);
    (void)viewport;
    ImGuiID centerId = dockId;
    // Columns: left (scene tree + files) 22%, right (inspector + AI) 27%, bottom output 27%.
    const ImGuiID leftCol = ImGui::DockBuilderSplitNode(centerId, ImGuiDir_Left, 0.22f, nullptr, &centerId);
    const ImGuiID rightCol = ImGui::DockBuilderSplitNode(centerId, ImGuiDir_Right, 0.27f, nullptr, &centerId);
    const ImGuiID bottomRow = ImGui::DockBuilderSplitNode(centerId, ImGuiDir_Down, 0.27f, nullptr, &centerId);
    ImGuiID leftTop = leftCol;
    const ImGuiID leftBottom = ImGui::DockBuilderSplitNode(leftTop, ImGuiDir_Down, 0.42f, nullptr, &leftTop);
    ImGui::DockBuilderDockWindow(tr("panel.scene_tree").c_str(), leftTop);
    ImGui::DockBuilderDockWindow(tr("panel.file_system").c_str(), leftBottom);
    ImGui::DockBuilderDockWindow(tr("panel.inspector").c_str(), rightCol);
    ImGui::DockBuilderDockWindow(tr("panel.ai").c_str(), rightCol);
    ImGui::DockBuilderDockWindow(tr("panel.output").c_str(), bottomRow);
    ImGui::DockBuilderDockWindow(tr("panel.file_manager").c_str(), bottomRow);
    ImGui::DockBuilderDockWindow(tr("panel.debugger").c_str(), bottomRow);
    ImGui::DockBuilderDockWindow(tr("panel.resources").c_str(), bottomRow);
    ImGui::DockBuilderDockWindow(tr("panel.search").c_str(), bottomRow);
    ImGui::DockBuilderDockWindow(tr("panel.workspace").c_str(), centerId);
    ImGui::DockBuilderFinish(dockId);
}

void EditorShell::DrawMainMenuBar() {
    if (!ImGui::BeginMainMenuBar()) return;
    if (ImGui::BeginMenu(tr("menu.file").c_str())) {
        if (ImGui::MenuItem(tr("menu.file.new").c_str(), "Ctrl+N")) m_ctx.showProjectWizard = true;
        if (ImGui::MenuItem(tr("menu.file.import").c_str())) {
            m_ctx.importAssetPath = m_ctx.selectedAssetPath;
            m_ctx.showImportWizard = true;
        }
        if (ImGui::MenuItem(tr("menu.file.open").c_str(), "Ctrl+O")) m_ctx.statusMessage = tr("menu.file.open");
        ImGui::Separator();
        if (ImGui::MenuItem(tr("menu.file.save").c_str(), "Ctrl+S")) m_ctx.shortcuts.Trigger("save");
        if (ImGui::MenuItem(tr("menu.file.save_as").c_str(), "Ctrl+Shift+S")) {
            m_ctx.shortcuts.Trigger("save_as");
        }
        ImGui::Separator();
        if (ImGui::MenuItem(tr("menu.file.exit").c_str(), "Alt+F4")) {
            if (m_ctx.app != nullptr) m_ctx.app->Quit(0);
        }
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu(tr("menu.edit").c_str())) {
        const bool scriptOwnsUndo =
            m_ctx.undoHandler != nullptr && m_ctx.workspace == Workspace::Script;
        if (ImGui::MenuItem(tr("menu.edit.undo").c_str(), "Ctrl+Z", false,
                            m_ctx.undo.CanUndo() || scriptOwnsUndo)) {
            m_ctx.shortcuts.Trigger("undo");
        }
        if (ImGui::MenuItem(tr("menu.edit.redo").c_str(), "Ctrl+Y", false,
                            m_ctx.undo.CanRedo() || scriptOwnsUndo)) {
            m_ctx.shortcuts.Trigger("redo");
        }
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu(tr("menu.scene").c_str())) {
        if (ImGui::MenuItem(tr("play.run").c_str(), "F5")) m_ctx.Play();
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu(tr("menu.project").c_str())) {
        if (ImGui::MenuItem(tr("menu.project.export").c_str())) m_ctx.showExportDialog = true;
        if (ImGui::MenuItem(tr("menu.file.open").c_str(), "Ctrl+O")) m_ctx.statusMessage = tr("menu.file.open");
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu(tr("menu.debug").c_str())) {
        if (ImGui::MenuItem(tr("play.run").c_str(), "F5")) m_ctx.Play();
        if (ImGui::MenuItem(tr("play.pause").c_str(), "F7")) m_ctx.PauseResume();
        if (ImGui::MenuItem(tr("play.stop").c_str(), "F6")) m_ctx.Stop();
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu(tr("menu.editor").c_str())) {
        if (ImGui::BeginMenu(tr("menu.editor.language").c_str())) {
            const std::string& lang = I18n::Get().Language();
            if (ImGui::MenuItem(tr("menu.editor.lang_zh").c_str(), nullptr, lang == "zh-CN")) {
                I18n::Get().SetLanguage("zh-CN");
                SaveLanguageSetting("zh-CN");
            }
            if (ImGui::MenuItem(tr("menu.editor.lang_en").c_str(), nullptr, lang == "en-US")) {
                I18n::Get().SetLanguage("en-US");
                SaveLanguageSetting("en-US");
            }
            ImGui::EndMenu();
        }
        ImGui::MenuItem("ImGui Metrics", nullptr, &m_ctx.showImGuiMetrics);
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu(tr("menu.ai").c_str())) {
        if (ImGui::MenuItem(tr("menu.ai.open_panel").c_str())) m_ctx.SetWorkspace(Workspace::AI);
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu(tr("menu.help").c_str())) {
        if (ImGui::MenuItem(tr("menu.help.guide").c_str())) {
            Onboarding::Get().ResetForReplay();
            m_ctx.showOnboarding = true;
        }
        if (ImGui::MenuItem(tr("menu.help.check_updates").c_str())) RunUpdateCheckAction(m_ctx);
        if (ImGui::MenuItem(tr("menu.help.shortcuts").c_str())) m_ctx.showShortcutsWindow = true;
        if (ImGui::MenuItem(tr("menu.help.about").c_str())) m_ctx.showAboutWindow = true;
        ImGui::EndMenu();
    }
    ImGui::EndMainMenuBar();
}

void EditorShell::DrawToolbar(const ImGuiViewport* viewport, float topOffset, float height) {
    const float s = m_ctx.uiScale > 0.0f ? m_ctx.uiScale : 1.0f;
    ImGui::SetNextWindowPos(ImVec2(viewport->Pos.x, viewport->Pos.y + topOffset));
    ImGui::SetNextWindowSize(ImVec2(viewport->Size.x, height));
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                                   ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar |
                                   ImGuiWindowFlags_NoSavedSettings |
                                   ImGuiWindowFlags_NoDocking |
                                   ImGuiWindowFlags_NoBringToFrontOnFocus;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f * s, 5.0f * s));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 8.0f * s);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8.0f * s, 4.0f * s));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, theme::GodotTheme::BaseColor());
    if (ImGui::Begin("##GodotToolbar", nullptr, flags)) {
        const float buttonH = height - 12.0f * s;
        const float iconBtn = 32.0f * s;
        // ---- gizmo tool buttons (left) ----
        struct ToolDef {
            ui::Icon icon;
            const char* tooltipKey;
        };
        const ToolDef tools[4] = {
            {ui::Icon::Cursor, "tool.select"},
            {ui::Icon::Move, "tool.move"},
            {ui::Icon::Rotate, "tool.rotate"},
            {ui::Icon::Scale, "tool.scale"},
        };
        for (int i = 0; i < 4; ++i) {
            if (i > 0) ImGui::SameLine();
            if (ui::IconOnlyButton((std::string("gizmo_") + std::to_string(i)).c_str(), tools[i].icon,
                                   ImVec2(iconBtn, buttonH), m_ctx.gizmoMode == i,
                                   tr(tools[i].tooltipKey).c_str())) {
                m_ctx.gizmoMode = i;
            }
        }
        ImGui::SameLine();
        ImGui::Checkbox(tr("tool.snap").c_str(), &m_ctx.gizmoSnap);

        // ---- workspace pill tabs (center) ----
        ImGui::SameLine();
        ImGui::SetCursorPosX(viewport->Size.x * 0.30f);
        const ui::Icon workspaceIcons[] = {ui::Icon::Scene, ui::Icon::Image, ui::Icon::Cube,
                                           ui::Icon::Blueprint, ui::Icon::Script,
                                           ui::Icon::Sparkle};
        for (int i = 0; i < static_cast<int>(Workspace::Count); ++i) {
            const Workspace ws = static_cast<Workspace>(i);
            if (i > 0) ImGui::SameLine();
            const std::string label = tr(WorkspaceKey(ws));
            const float tabW = ImGui::CalcTextSize(label.c_str()).x + ImGui::GetFontSize() * 0.95f +
                               28.0f * s;
            if (ui::IconTextButton((std::string("ws_tab_") + std::to_string(i)).c_str(),
                                   workspaceIcons[i % 6], label.c_str(), ImVec2(tabW, buttonH),
                                   m_ctx.workspace == ws, false, false)) {
                m_ctx.SetWorkspace(ws);
            }
        }

        // ---- play controls (right) ----
        const float playW = 78.0f * s;
        const float gap = 8.0f * s;
        const float controlsWidth = playW * 3.0f + gap * 2.0f;
        ImGui::SameLine();
        ImGui::SetCursorPosX(std::max(0.0f, viewport->Size.x - controlsWidth - 10.0f * s));
        if (ui::IconTextButton("toolbar_play", ui::Icon::Play, tr("play.run").c_str(),
                               ImVec2(playW, buttonH), false, true)) {
            m_ctx.Play();
        }
        ImGui::SameLine();
        const bool paused = m_ctx.playState == PlayState::Paused;
        if (ui::IconTextButton("toolbar_pause", paused ? ui::Icon::Play : ui::Icon::Pause,
                               paused ? tr("play.resume").c_str() : tr("play.pause").c_str(),
                               ImVec2(playW, buttonH))) {
            m_ctx.PauseResume();
        }
        ImGui::SameLine();
        if (ui::IconTextButton("toolbar_stop", ui::Icon::Stop, tr("play.stop").c_str(),
                               ImVec2(playW, buttonH), false, false, true)) {
            m_ctx.Stop();
        }
    }
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(3);
}

void EditorShell::DrawDockHost(const ImGuiViewport* viewport, float topOffset,
                               float statusHeight) {
    ImGui::SetNextWindowPos(ImVec2(viewport->Pos.x, viewport->Pos.y + topOffset));
    ImGui::SetNextWindowSize(
        ImVec2(viewport->Size.x, viewport->Size.y - topOffset - statusHeight));
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                                   ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse |
                                   ImGuiWindowFlags_NoSavedSettings |
                                   ImGuiWindowFlags_NoBringToFrontOnFocus |
                                   ImGuiWindowFlags_NoDocking;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, theme::GodotTheme::BaseColor());
    ImGui::Begin("##GodotDockHost", nullptr, flags);
    const ImGuiID dockId = ImGui::GetID("GodotMainDockSpace");
    if (!m_layoutBuilt) {
        BuildDefaultLayout(dockId, viewport);
        m_layoutBuilt = true;
    }
    ImGui::DockSpace(dockId, ImVec2(0.0f, 0.0f), ImGuiDockNodeFlags_PassthruCentralNode);
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
}

void EditorShell::DrawWorkspace() {
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    const bool open = ImGui::Begin(tr("panel.workspace").c_str(), nullptr,
                                   ImGuiWindowFlags_NoScrollbar);
    ImGui::PopStyleVar();
    if (open) {
        // Shortcut focus context follows the active workspace.
        if (m_ctx.workspace == Workspace::Script) m_ctx.shortcuts.SetFocusedPanel("script");
        else if (m_ctx.workspace == Workspace::Blueprint) m_ctx.shortcuts.SetFocusedPanel("blueprint");
        else m_ctx.shortcuts.SetFocusedPanel("scene");
        const int idx = static_cast<int>(m_ctx.workspace);
        if (idx >= 0 && idx < static_cast<int>(Workspace::Count) &&
            m_ctx.workspaceContent[idx]) {
            m_ctx.workspaceContent[idx](m_ctx);
        } else {
            // Stage 8: placeholder content per workspace (replaced by editors in later stages).
            static const char* kPlaceholderKeys[] = {
                "placeholder.scene2d", "placeholder.scene2d", "placeholder.scene3d",
                "placeholder.blueprint", "placeholder.script", "placeholder.ai"};
            const char* key = "placeholder.scene2d";
            if (idx >= 0 && idx < 6) key = kPlaceholderKeys[idx];
            const ImVec2 avail = ImGui::GetContentRegionAvail();
            const std::string text = tr(key);
            const ImVec2 textSize = ImGui::CalcTextSize(text.c_str());
            ImGui::SetCursorPos(ImVec2((avail.x - textSize.x) * 0.5f, (avail.y - textSize.y) * 0.5f));
            ImGui::TextUnformatted(text.c_str());
            if (m_ctx.workspace == Workspace::Scene && m_ctx.sceneModule != nullptr) {
                ImGui::SetCursorPos(ImVec2(16.0f, 16.0f));
                ImGui::Text("Scene: %s  (%d nodes)", m_ctx.sceneModule->GetScene().Name().c_str(),
                            static_cast<int>(m_ctx.sceneModule->GetScene().NodeCount()));
            }
        }
    }
    ImGui::End();
}

void EditorShell::DrawStatusBar(const ImGuiViewport* viewport, float statusHeight) {
    ImGui::SetNextWindowPos(ImVec2(viewport->Pos.x, viewport->Pos.y + viewport->Size.y - statusHeight));
    ImGui::SetNextWindowSize(ImVec2(viewport->Size.x, statusHeight));
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                                   ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar |
                                   ImGuiWindowFlags_NoSavedSettings |
                                   ImGuiWindowFlags_NoDocking |
                                   ImGuiWindowFlags_NoBringToFrontOnFocus;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f, 3.0f));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, theme::GodotTheme::PanelHeaderColor());
    if (ImGui::Begin("##GodotStatusBar", nullptr, flags)) {
        ImVec4 stateColor = theme::GodotTheme::TextDimColor();
        if (m_ctx.playState == PlayState::Playing) stateColor = theme::GodotTheme::SuccessColor();
        else if (m_ctx.playState == PlayState::Paused) stateColor = theme::GodotTheme::WarnColor();
        ImGui::TextColored(stateColor, "%s", tr(PlayStateKey(m_ctx.playState)).c_str());
        ImGui::SameLine();
        const float fps = (m_ctx.app != nullptr) ? m_ctx.app->GetTime().FPS() : 0.0f;
        ImGui::Text("| %s: %.0f", tr("status.fps").c_str(), fps);
        ImGui::SameLine();
        const int nodes = m_ctx.sceneModule != nullptr
                              ? static_cast<int>(m_ctx.sceneModule->GetScene().NodeCount())
                              : 0;
        ImGui::Text("| %s: %d", tr("status.nodes").c_str(), nodes);
        ImGui::SameLine();
        ImGui::Text("| %s: %s", tr("status.selected").c_str(),
                    m_ctx.selectedNode != nullptr ? m_ctx.selectedNode->Name().c_str() : "-");
        const size_t errors = m_ctx.RecentErrorCount();
        if (errors > 0) {
            ImGui::SameLine();
            ImGui::TextColored(theme::GodotTheme::ErrorColor(), "| Errors: %d",
                               static_cast<int>(errors));
        }
        ImGui::SameLine();
        ImGui::TextDisabled("| GEngine v%s", kEngineVersion);
        if (!m_ctx.statusMessage.empty()) {
            ImGui::SameLine();
            ImGui::TextDisabled("| %s", m_ctx.statusMessage.c_str());
        }
    }
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
}

void EditorShell::OnUpdate(float dt) {
    (void)dt;
    if (!m_active) return;
    static bool s_loggedFirstFrame = false;
    const auto frameStart = std::chrono::steady_clock::now();
    auto logFirstFrame = [&]() {
        if (s_loggedFirstFrame) return;
        s_loggedFirstFrame = true;
        const double ms = std::chrono::duration<double, std::milli>(
                              std::chrono::steady_clock::now() - frameStart)
                              .count();
        GE_INFOF("editor", ErrorCode::Ok, "First UI frame rendered in %.1f ms", ms);
    };
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplSDL2_NewFrame();
    ImGui::NewFrame();

    if (m_showWelcome) {
        const bool wasWelcome = m_showWelcome;
        DrawWelcomeScreen(m_ctx, m_showWelcome);
        if (wasWelcome && !m_showWelcome) {
            Onboarding::Get().LoadFromFile(UserSettingsPath());
            m_ctx.showOnboarding = Onboarding::Get().ShouldShowOnFirstRun();
        }
        ImGui::Render();
        logFirstFrame();
        return;
    }

    m_ctx.shortcuts.Process();

    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    const float s = m_ctx.uiScale > 0.0f ? m_ctx.uiScale : 1.0f;
    const float toolbarH = kToolbarHeight * s;
    const float statusH = kStatusBarHeight * s;
    DrawMainMenuBar();
    const float menuHeight = ImGui::GetFrameHeight();
    DrawToolbar(viewport, menuHeight, toolbarH);
    DrawDockHost(viewport, menuHeight + toolbarH, statusH);

    DrawSceneTreePanel(m_ctx);
    DrawFileSystemPanel(m_ctx);
    DrawInspectorPanel(m_ctx);
    DrawOutputPanel(m_ctx);
    DrawFileManagerPanel(m_ctx);
    DrawDebuggerPanel(m_ctx);
    DrawResourcePanel(m_ctx);
    DrawSearchPanel(m_ctx);
    DrawAiPanel(m_ctx);
    DrawAiConnectWindow(m_ctx);
    DrawWorkspace();
    DrawShortcutsWindow(m_ctx);
    DrawAboutWindow(m_ctx);
    DrawProjectWizard(m_ctx);
    DrawImportWizard(m_ctx);
    DrawExportDialog(m_ctx);
    DrawOnboardingWindow(m_ctx);
    if (m_ctx.showImGuiMetrics) ImGui::ShowMetricsWindow(&m_ctx.showImGuiMetrics);
    DrawStatusBar(viewport, statusH);

    ImGui::Render();
    logFirstFrame();
}

void EditorShell::OnRender(float dt) {
    (void)dt;
    if (!m_active) return;
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
}

} // namespace ge::editor
