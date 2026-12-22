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

// GEngine 4.1 optional module: thread-trace / sampling profiler panel (enabled when the
// module is present in the source tree).
#if __has_include("editor/panels/ProfilerPanel.h")
#include "editor/panels/ProfilerPanel.h"
#define GE_HAS_PROFILER_PANEL 1
#endif

#include "nlohmann/json.hpp"
#include "imgui.h"
#include "imgui_impl_opengl3.h"
#include "imgui_impl_sdl2.h"
#if defined(GE_HAVE_VULKAN) && GE_HAVE_VULKAN
#ifndef IMGUI_IMPL_VULKAN_NO_PROTOTYPES
#define IMGUI_IMPL_VULKAN_NO_PROTOTYPES
#endif
#include "imgui_impl_vulkan.h"
#include "render/VulkanContext.h"
#endif
#include "imgui_internal.h"

#include <SDL.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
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

nlohmann::json LoadUserSettingsDoc() {
    std::string existing;
    if (fs::Exists(UserSettingsPath()) && fs::ReadTextFile(UserSettingsPath(), existing)) {
        const nlohmann::json parsed = nlohmann::json::parse(existing, nullptr, false);
        if (!parsed.is_discarded() && parsed.is_object()) return parsed;
    }
    return nlohmann::json::object();
}

void SaveUserSetting(const char* key, const nlohmann::json& value) {
    nlohmann::json doc = LoadUserSettingsDoc();
    doc[key] = value;
    fs::WriteTextFile(UserSettingsPath(), doc.dump(2) + "\n");
}

// Crash recovery: the snapshot manifest written by EditorModules::WriteAutosave carries
// "cleanExit": false; a normal shutdown flips it to true so the next launch only offers recovery
// after a real crash/kill.
void MarkAutosaveCleanExit(const std::string& autosaveDir) {
    const std::string manifestPath = fs::JoinPath(autosaveDir, "manifest.json");
    std::string text;
    if (!fs::Exists(manifestPath) || !fs::ReadTextFile(manifestPath, text)) return;
    nlohmann::json doc = nlohmann::json::parse(text, nullptr, false);
    if (doc.is_discarded() || !doc.is_object()) return;
    doc["cleanExit"] = true;
    fs::WriteTextFile(manifestPath, doc.dump(2) + "\n");
}

bool HasUncleanAutosave(const std::string& autosaveDir) {
    const std::string manifestPath = fs::JoinPath(autosaveDir, "manifest.json");
    std::string text;
    if (!fs::Exists(manifestPath) || !fs::ReadTextFile(manifestPath, text)) return false;
    const nlohmann::json doc = nlohmann::json::parse(text, nullptr, false);
    if (doc.is_discarded() || !doc.is_object()) return false;
    return !doc.value("cleanExit", true);
}
} // namespace

void RegisterEditorShell(Application& app) {
    app.RegisterModule(std::make_unique<EditorShell>());
}

void RegisterWorkspaceSwitchShortcuts(ShortcutManager& sm) {
    // ShortcutManager::RegisterDefaults already binds workspace_1..6 to Ctrl+1..6
    // (Scene/2D/3D/Blueprint/Script/AI). The 4.0 workspaces Sheet/Animation/AudioLab/TileMap
    // get Ctrl+7/8/9/0 here; the matching actions are installed by EditorShell::RegisterShortcuts.
    struct WsBinding {
        Workspace ws;
        const char* id;
        ImGuiKey key;
    };
    const WsBinding bindings[] = {
        {Workspace::Sheet, "workspace_7", ImGuiKey_7},
        {Workspace::Animation, "workspace_8", ImGuiKey_8},
        {Workspace::AudioLab, "workspace_9", ImGuiKey_9},
        {Workspace::TileMap, "workspace_10", ImGuiKey_0},
    };
    for (const WsBinding& b : bindings) {
        ShortcutDef def;
        def.id = b.id;
        def.name = std::string("切换到工作区：") + tr(WorkspaceKey(b.ws));
        def.panel = "global";
        def.defaultBinding.key = b.key;
        def.defaultBinding.ctrl = true;
        sm.Register(def);
    }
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
    if (window == nullptr) {
        GE_WARN("editor", ErrorCode::WindowInitFailed,
                "EditorShell requires a window with a GL or Vulkan context; running without UI");
        m_active = false;
        return true;
    }
    const bool haveGL = window->HasGL();
    bool haveVulkan = false;
#if defined(GE_HAVE_VULKAN) && GE_HAVE_VULKAN
    haveVulkan = window->HasVulkan() && VulkanContext::Get().IsActive();
#endif
    if (!haveGL && !haveVulkan) {
        GE_WARN("editor", ErrorCode::WindowInitFailed,
                "EditorShell requires a window with a GL or Vulkan context; running without UI");
        m_active = false;
        return true;
    }
    m_useVulkan = haveVulkan;

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    // Persist the docking layout next to the engine instead of the process working directory so
    // launching GEEditor.exe from Explorer / a shortcut still restores the user's layout.
    static std::string s_layoutIniPath = fs::JoinPath(paths::EngineRoot(), "editor_layout.ini");
    // 4.2.0 and older stored dock windows under their localized titles, so changing language broke
    // the saved tree. Panels now use language-independent "###panel_*" IDs; migrate legacy INI files
    // once by keeping a backup and letting the default layout be rebuilt.
    constexpr int kLayoutVersion = 2; // 4.2 UI polish: balanced dock ratios + calmer chrome
    // The dock INI lives in EngineRoot, so its layout version must live in the engine-root
    // settings too (not the per-project settings used by SaveUserSetting).
    const std::string rootSettingsPath = fs::JoinPath(paths::EngineRoot(), "user_settings.json");
    nlohmann::json rootSettings = nlohmann::json::object();
    {
        std::string text;
        if (fs::ReadTextFile(rootSettingsPath, text)) {
            const nlohmann::json parsed = nlohmann::json::parse(text, nullptr, false);
            if (!parsed.is_discarded() && parsed.is_object()) rootSettings = parsed;
        }
    }
    int savedLayoutVersion = 0;
    if (rootSettings.contains("layout_version") && rootSettings["layout_version"].is_number_integer()) {
        savedLayoutVersion = rootSettings["layout_version"].get<int>();
    }
    if (fs::Exists(s_layoutIniPath)) {
        std::string layoutText;
        bool needsMigration = savedLayoutVersion < kLayoutVersion;
        if (!needsMigration && fs::ReadTextFile(s_layoutIniPath, layoutText) &&
            layoutText.find("###panel_workspace") == std::string::npos) {
            needsMigration = true;
        }
        if (needsMigration) {
            const std::string backupPath = s_layoutIniPath + ".legacy.bak";
            fs::RemoveFile(backupPath);
            fs::RenameFile(s_layoutIniPath, backupPath);
        }
    }
    if (savedLayoutVersion < kLayoutVersion) {
        rootSettings["layout_version"] = kLayoutVersion;
        fs::WriteTextFile(rootSettingsPath, rootSettings.dump(2) + "\n");
    }
    io.IniFilename = s_layoutIniPath.c_str();

    // Saved appearance settings: light theme + accent color + manual UI scale (GE_UI_SCALE wins).
    {
        const nlohmann::json doc = LoadUserSettingsDoc();
        const bool light = doc.value("theme", std::string("dark")) == "light";
        theme::GodotTheme::SetLightTheme(light);
        if (doc.contains("accent_color") && doc["accent_color"].is_string()) {
            std::string accent = doc["accent_color"].get<std::string>();
            // 4.0 installs persisted the old rose accent (e05a6a) without a style marker.
            // Migrate that legacy default to the new Fusion-inspired cyan palette used by 4.1.
            if (!doc.contains("ui_style_version") && (accent == "e05a6a" || accent == "#e05a6a")) {
                theme::GodotTheme::ClearAccentColor();
            } else {
                theme::GodotTheme::SetAccentColorHex(accent);
            }
        }
    }
    float uiScale = window->DpiScale() > 0.0f ? window->DpiScale() : 1.0f;
    {
        const nlohmann::json doc = LoadUserSettingsDoc();
        if (doc.contains("ui_scale") && doc["ui_scale"].is_number()) {
            const float v = doc["ui_scale"].get<float>();
            if (v >= 0.75f && v <= 3.0f) uiScale = v;
        }
    }
    // Optional manual override (0.75 .. 3.0) for unusual DPI setups and UI layout checks.
    if (const char* envScale = std::getenv("GE_UI_SCALE")) {
        const float v = static_cast<float>(std::atof(envScale));
        if (v >= 0.75f && v <= 3.0f) uiScale = v;
    }
    m_ctx.uiScale = uiScale;
    theme::GodotTheme::Apply(uiScale);
    theme::GodotTheme::LoadFonts(theme::GodotTheme::kFontSize * uiScale);
    m_ctx.applyUiScale = [this](float scale) {
        ApplyUiScale(scale);
        SaveUserSetting("ui_scale", scale);
    };
    m_ctx.applyTheme = [this]() {
        theme::GodotTheme::Apply(m_ctx.uiScale);
        // Fade from the previously rendered base colour into the newly applied theme instead of
        // hard-cutting every panel colour in one frame.
        StartViewFade(m_lastBase[0], m_lastBase[1], m_lastBase[2], 0.22f);
        SaveUserSetting("theme", theme::GodotTheme::IsLightTheme() ? std::string("light")
                                                                   : std::string("dark"));
        SaveUserSetting("accent_color", theme::GodotTheme::AccentColorHex());
    };

    if (m_useVulkan) {
#if defined(GE_HAVE_VULKAN) && GE_HAVE_VULKAN
        VulkanContext& vk = VulkanContext::Get();
        ImGui_ImplSDL2_InitForVulkan(static_cast<SDL_Window*>(window->NativeHandle()));
        if (!ImGui_ImplVulkan_LoadFunctions(vk.GetApiVersion(),
                                            &VulkanContext::ResolveFunctionThunk,
                                            reinterpret_cast<void*>(vk.GetInstance()))) {
            GE_ERROR("editor", ErrorCode::GLContextFailed,
                     "ImGui Vulkan backend: failed to load Vulkan entry points");
            ImGui_ImplSDL2_Shutdown();
            ImGui::DestroyContext();
            m_useVulkan = false;
            m_active = false;
            return true;
        }
        ImGui_ImplVulkan_InitInfo info{};
        info.ApiVersion = vk.GetApiVersion();
        info.Instance = vk.GetInstance();
        info.PhysicalDevice = vk.GetPhysicalDevice();
        info.Device = vk.GetDevice();
        info.QueueFamily = vk.GetQueueFamily();
        info.Queue = vk.GetQueue();
        info.DescriptorPool = VK_NULL_HANDLE; // let the backend create its own resizable pool
        info.DescriptorPoolSize = 64;
        const uint32_t imageCount = vk.GetSwapchainImageCount();
        info.MinImageCount = imageCount >= 2 ? imageCount : 2;
        info.ImageCount = imageCount >= info.MinImageCount ? imageCount : info.MinImageCount;
        info.MSAASamples = VK_SAMPLE_COUNT_1_BIT;
        info.RenderPass = vk.GetRenderPass();
        info.Subpass = 0;
        if (!ImGui_ImplVulkan_Init(&info)) {
            GE_ERROR("editor", ErrorCode::GLContextFailed, "ImGui_ImplVulkan_Init failed");
            ImGui_ImplSDL2_Shutdown();
            ImGui::DestroyContext();
            m_useVulkan = false;
            m_active = false;
            return true;
        }
        // Preview textures (editor 3D viewport) are registered through these hooks so ge_scene
        // never has to link against Dear ImGui.
        vk.SetTextureHooks(
            [](void* imageView, void* sampler, int imageLayout) -> unsigned long long {
                VkDescriptorSet set = ImGui_ImplVulkan_AddTexture(
                    static_cast<VkSampler>(sampler), static_cast<VkImageView>(imageView),
                    static_cast<VkImageLayout>(imageLayout));
                return static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(set));
            },
            [](unsigned long long handle) {
                ImGui_ImplVulkan_RemoveTexture(
                    reinterpret_cast<VkDescriptorSet>(static_cast<uintptr_t>(handle)));
            });
        GE_INFO("editor", ErrorCode::Ok, "ImGui renderer backend: Vulkan (imgui_impl_vulkan)");
#endif
    } else {
        ImGui_ImplSDL2_InitForOpenGL(static_cast<SDL_Window*>(window->NativeHandle()),
                                     window->GLContext());
        ImGui_ImplOpenGL3_Init("#version 330");
    }
    window->SetEventHook([](const SDL_Event& event) { ImGui_ImplSDL2_ProcessEvent(&event); });

    // Direct --project/--scene launches skip the start hub; plain launches show it first.
    const AppOptions& options = app.Options();
    m_showWelcome = options.projectDir.empty() && options.scenePath.empty();
    m_ctx.showOnboarding = false;
    // Optional startup workspace override (0..5) used when previewing/capturing the editor.
    if (!m_showWelcome) {
        if (const char* envWs = std::getenv("GE_EDITOR_WORKSPACE")) {
            const int ws = std::atoi(envWs);
            if (ws >= 0 && ws < static_cast<int>(Workspace::Count)) {
                m_ctx.workspace = static_cast<Workspace>(ws);
            }
        }
    }

    // Editor starts in editing mode: simulation is stopped until the user presses Play.
    if (m_ctx.sceneModule != nullptr) m_ctx.sceneModule->SetSimulationEnabled(false);
    m_ctx.playState = PlayState::Stopped;

    RegisterShortcuts();
    m_ctx.shortcuts.LoadFromFile(fs::JoinPath(paths::ProjectRoot(), "user_settings.json"));
    Onboarding::Get().LoadFromFile(UserSettingsPath());
    if (!m_showWelcome) m_ctx.showOnboarding = Onboarding::Get().ShouldShowOnFirstRun() && std::getenv("GE_HIDE_ONBOARDING") == nullptr;

    // Offer crash recovery when the previous session ended without a clean shutdown.
    if (!m_showWelcome && m_ctx.sceneModule != nullptr) {
        const std::string autosaveDir = fs::JoinPath(paths::ProjectRoot(), ".autosave");
        if (HasUncleanAutosave(autosaveDir)) {
            m_ctx.recoveryAutosaveDir = autosaveDir;
            m_ctx.showRecoveryDialog = true;
        }
    }
    // Preview/diagnostic hooks (used by the hidden-window UI smoke test).
    if (std::getenv("GE_SHOW_SETTINGS") != nullptr && !m_showWelcome) m_ctx.showEditorSettings = true;
    if (std::getenv("GE_SHOW_RECOVERY") != nullptr && !m_showWelcome) m_ctx.showRecoveryDialog = true;
    if (std::getenv("GE_LIGHT_THEME") != nullptr) {
        theme::GodotTheme::SetLightTheme(true);
        theme::GodotTheme::Apply(m_ctx.uiScale);
    }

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
    MarkAutosaveCleanExit(fs::JoinPath(paths::ProjectRoot(), ".autosave"));
    if (Window* window = m_ctx.app != nullptr ? m_ctx.app->GetWindow() : nullptr) {
        window->SetEventHook(nullptr);
    }
    if (m_useVulkan) {
#if defined(GE_HAVE_VULKAN) && GE_HAVE_VULKAN
        VulkanContext::Get().SetTextureHooks(nullptr, nullptr);
        ImGui_ImplVulkan_Shutdown();
#endif
    } else {
        ImGui_ImplOpenGL3_Shutdown();
    }
    ImGui_ImplSDL2_Shutdown();
    ImGui::DestroyContext();
    m_useVulkan = false;
    m_active = false;
}

void EditorShell::ApplyUiScale(float scale) {
    if (scale < 0.75f) scale = 0.75f;
    if (scale > 3.0f) scale = 3.0f;
    if (std::fabs(scale - m_ctx.uiScale) < 0.001f) return;
    m_ctx.uiScale = scale;
    theme::GodotTheme::Apply(scale);
    ImGuiIO& io = ImGui::GetIO();
    if (io.Fonts != nullptr) {
        theme::GodotTheme::LoadFonts(theme::GodotTheme::kFontSize * scale);
        io.Fonts->Build();
        if (m_useVulkan) {
#if defined(GE_HAVE_VULKAN) && GE_HAVE_VULKAN
            ImGui_ImplVulkan_DestroyFontsTexture();
#endif
        } else {
            ImGui_ImplOpenGL3_DestroyFontsTexture();
        }
    }
}

void EditorShell::RegisterShortcuts() {
    ShortcutManager& sm = m_ctx.shortcuts;
    sm.RegisterDefaults();
    RegisterWorkspaceSwitchShortcuts(sm);
    sm.SetAction("duplicate", [this]() {
        if (m_ctx.duplicateSelection) m_ctx.duplicateSelection();
    });
    sm.SetAction("rename_node", [this]() {
        if (m_ctx.renameSelection) m_ctx.renameSelection();
    });
    sm.SetAction("search_global", [this]() { m_ctx.focusSearchPanel = true; });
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
    sm.SetAction("open", [this]() {
        // Leaving for the start hub: stop any running play session first so it never keeps
        // simulating invisibly behind the welcome screen.
        if (m_ctx.playState != PlayState::Stopped) m_ctx.Stop();
        m_showWelcome = true;
        StartViewFade(m_lastBase[0], m_lastBase[1], m_lastBase[2], 0.22f);
        ResetWelcomeTypewriter();
    });
    sm.SetAction("play", [this]() { m_ctx.Play(); });
    sm.SetAction("pause", [this]() { m_ctx.PauseResume(); });
    sm.SetAction("stop", [this]() { m_ctx.Stop(); });
    // Gizmo tool hotkeys advertised in the toolbar tooltips / shortcut list (Q / W / E / R).
    sm.SetAction("gizmo_select", [this]() { m_ctx.gizmoMode = 0; });
    sm.SetAction("gizmo_move", [this]() { m_ctx.gizmoMode = 1; });
    sm.SetAction("gizmo_rotate", [this]() { m_ctx.gizmoMode = 2; });
    sm.SetAction("gizmo_scale", [this]() { m_ctx.gizmoMode = 3; });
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
    // Columns: left (scene tree + files), right (inspector + AI), bottom output.
    // Leaves the central workspace noticeably larger than the old 22/27/27 split.
    // On narrow windows (1280/1366) the side columns are trimmed so the central workspace keeps
    // enough width; users can still drag the splitters and the layout is persisted afterwards.
    // 4.2 UI polish: give the central workspace a clear majority, keep the inspector usable
    // (~280 px at 1440p), and shrink the default bottom dock from 24% to 19% so the console no
    // longer eats a third of the viewport. Left column is 58% scene tree / 42% file system.
    const bool narrow = viewport->Size.x < 1366.0f;
    const float leftRatio = narrow ? 0.19f : 0.20f;
    const float rightRatio = narrow ? 0.26f : 0.24f;
    const ImGuiID leftCol = ImGui::DockBuilderSplitNode(centerId, ImGuiDir_Left, leftRatio, nullptr, &centerId);
    const ImGuiID rightCol = ImGui::DockBuilderSplitNode(centerId, ImGuiDir_Right, rightRatio, nullptr, &centerId);
    const ImGuiID bottomRow = ImGui::DockBuilderSplitNode(centerId, ImGuiDir_Down, 0.19f, nullptr, &centerId);
    ImGuiID leftTop = leftCol;
    const ImGuiID leftBottom = ImGui::DockBuilderSplitNode(leftTop, ImGuiDir_Down, 0.42f, nullptr, &leftTop);
    ImGui::DockBuilderDockWindow(
        ui::StableWindowTitle(tr("panel.scene_tree"), "panel_scene_tree").c_str(), leftTop);
    ImGui::DockBuilderDockWindow(
        ui::StableWindowTitle(tr("panel.file_system"), "panel_file_system").c_str(), leftBottom);
    ImGui::DockBuilderDockWindow(
        ui::StableWindowTitle(tr("panel.inspector"), "panel_inspector").c_str(), rightCol);
    ImGui::DockBuilderDockWindow(ui::StableWindowTitle(tr("panel.ai"), "panel_ai").c_str(), rightCol);
    ImGui::DockBuilderDockWindow(ui::StableWindowTitle(tr("panel.output"), "panel_output").c_str(),
                                 bottomRow);
    ImGui::DockBuilderDockWindow(
        ui::StableWindowTitle(tr("panel.file_manager"), "panel_file_manager").c_str(), bottomRow);
    ImGui::DockBuilderDockWindow(
        ui::StableWindowTitle(tr("panel.debugger"), "panel_debugger").c_str(), bottomRow);
    ImGui::DockBuilderDockWindow(
        ui::StableWindowTitle(tr("panel.resources"), "panel_resources").c_str(), bottomRow);
    ImGui::DockBuilderDockWindow(ui::StableWindowTitle(tr("panel.search"), "panel_search").c_str(),
                                 bottomRow);
#if defined(GE_HAS_PROFILER_PANEL) && GE_HAS_PROFILER_PANEL
    ImGui::DockBuilderDockWindow(
        ui::StableWindowTitle(tr("panel.profiler"), "panel_profiler").c_str(), bottomRow);
#endif
    ImGui::DockBuilderDockWindow(
        ui::StableWindowTitle(tr("panel.workspace"), "panel_workspace").c_str(), centerId);
    ImGui::DockBuilderFinish(dockId);
}

void EditorShell::DrawMainMenuBar() {
    const float s = m_ctx.uiScale > 0.0f ? m_ctx.uiScale : 1.0f;
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(11.0f * s, 5.0f * s));
    if (!ImGui::BeginMainMenuBar()) {
        ImGui::PopStyleVar();
        return;
    }
    if (ImGui::BeginMenu(tr("menu.file").c_str())) {
        if (ImGui::MenuItem(tr("menu.file.new").c_str(), "Ctrl+N")) m_ctx.showProjectWizard = true;
        if (ImGui::MenuItem(tr("menu.file.import").c_str())) {
            m_ctx.importAssetPath = m_ctx.selectedAssetPath;
            m_ctx.showImportWizard = true;
        }
        if (ImGui::MenuItem(tr("menu.file.open").c_str(), "Ctrl+O")) {
            m_ctx.shortcuts.Trigger("open");
        }
        if (ImGui::MenuItem(tr("menu.file.home").c_str())) m_ctx.shortcuts.Trigger("open");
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
        ImGui::Separator();
        if (ImGui::MenuItem(tr("menu.edit.duplicate").c_str(), "Ctrl+D")) {
            m_ctx.shortcuts.Trigger("duplicate");
        }
        if (ImGui::MenuItem(tr("menu.edit.rename").c_str(), "F2")) {
            m_ctx.shortcuts.Trigger("rename_node");
        }
        if (ImGui::MenuItem(tr("menu.edit.delete").c_str(), "Del")) {
            m_ctx.shortcuts.Trigger("delete_selection");
        }
        ImGui::Separator();
        if (ImGui::MenuItem(tr("menu.edit.search_global").c_str(), "Ctrl+Shift+F")) {
            m_ctx.shortcuts.Trigger("search_global");
        }
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu(tr("menu.scene").c_str())) {
        if (ImGui::MenuItem(tr("play.run").c_str(), "F5")) m_ctx.Play();
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu(tr("menu.project").c_str())) {
        if (ImGui::MenuItem(tr("menu.project.export").c_str())) m_ctx.showExportDialog = true;
        if (ImGui::MenuItem(tr("menu.file.open").c_str(), "Ctrl+O")) m_ctx.shortcuts.Trigger("open");
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu(tr("menu.debug").c_str())) {
        if (ImGui::MenuItem(tr("play.run").c_str(), "F5")) m_ctx.Play();
        if (ImGui::MenuItem(tr("play.pause").c_str(), "F7")) m_ctx.PauseResume();
        if (ImGui::MenuItem(tr("play.stop").c_str(), "F6")) m_ctx.Stop();
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu(tr("ui.menu.workspace").c_str())) {
        for (int i = 0; i < static_cast<int>(Workspace::Count); ++i) {
            const Workspace ws = static_cast<Workspace>(i);
            const std::string label = tr(WorkspaceKey(ws));
            const std::string shortcut = WorkspaceShortcutText(ws);
            if (ImGui::MenuItem(label.c_str(), shortcut.c_str(), m_ctx.workspace == ws)) {
                m_ctx.SetWorkspace(ws);
            }
        }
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
        ImGui::Separator();
        if (ImGui::MenuItem(tr("menu.editor.settings").c_str())) {
            m_ctx.showEditorSettings = true;
        }
        if (ImGui::MenuItem(tr("menu.editor.reset_layout").c_str())) {
            // Ask before discarding the user's arranged docking layout.
            m_showResetLayoutConfirm = true;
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
        if (ImGui::MenuItem(tr("ui.dev.register").c_str())) {
                RequestOpenDeveloperRegistration();
                m_showWelcome = true;
            }
            if (ImGui::MenuItem(tr("menu.help.shortcuts").c_str())) m_ctx.showShortcutsWindow = true;
        if (ImGui::MenuItem(tr("menu.help.about").c_str())) m_ctx.showAboutWindow = true;
        ImGui::EndMenu();
    }
    ImGui::EndMainMenuBar();
    ImGui::PopStyleVar();
}

void EditorShell::DrawToolbar(const ImGuiViewport* viewport, float topOffset, float height) {
    const float s = m_ctx.uiScale > 0.0f ? m_ctx.uiScale : 1.0f;
    const ImVec2 winPos(viewport->Pos.x, viewport->Pos.y + topOffset);
    const ImVec2 winSize(viewport->Size.x, height);
    ImGui::SetNextWindowPos(winPos);
    ImGui::SetNextWindowSize(winSize);
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                                   ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar |
                                   ImGuiWindowFlags_NoSavedSettings |
                                   ImGuiWindowFlags_NoDocking |
                                   ImGuiWindowFlags_NoBringToFrontOnFocus;
    const float padX = 10.0f * s;
    const float padY = 6.0f * s;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(padX, padY));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 8.0f * s);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(6.0f * s, 4.0f * s));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, theme::GodotTheme::BaseColor());
    if (ImGui::Begin("##GodotToolbar", nullptr, flags)) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        // Hairline separating the toolbar from the dock area below.
        dl->AddLine(ImVec2(winPos.x, winPos.y + height - 1.0f),
                    ImVec2(winPos.x + winSize.x, winPos.y + height - 1.0f),
                    ui::ColorU32(theme::GodotTheme::SeparatorColor(), 0.75f), 1.0f);

        const float buttonH = height - 12.0f * s;
        const float iconBtn = 34.0f * s;
        const float trackPad = 3.0f * s;
        const float trackY = (height - (buttonH + trackPad * 2.0f)) * 0.5f;
        auto drawTrack = [&](float x0, float w, float y0, float h, float rounding) {
            const ImVec2 a(winPos.x + x0, winPos.y + y0);
            const ImVec2 b(winPos.x + x0 + w, winPos.y + y0 + h);
            dl->AddRectFilled(a, b, ui::ColorU32(theme::GodotTheme::PanelColor(), 0.78f), rounding);
            dl->AddRect(a, b, ui::ColorU32(theme::GodotTheme::SeparatorColor(), 0.72f), rounding, 0, 1.0f);
        };

        // ---- left: gizmo tool cluster inside a segmented pill track ----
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
        const float toolGap = 3.0f * s;
        const float toolsTrackW = iconBtn * 4.0f + toolGap * 3.0f + trackPad * 2.0f;
        drawTrack(padX, toolsTrackW, trackY, buttonH + trackPad * 2.0f,
                  (buttonH + trackPad * 2.0f) * 0.28f);
        for (int i = 0; i < 4; ++i) {
            ImGui::SetCursorPos(
                ImVec2(padX + trackPad + static_cast<float>(i) * (iconBtn + toolGap), padY));
            if (ui::IconOnlyButton((std::string("gizmo_") + std::to_string(i)).c_str(), tools[i].icon,
                                   ImVec2(iconBtn, buttonH), m_ctx.gizmoMode == i,
                                   tr(tools[i].tooltipKey).c_str(), false, true)) {
                m_ctx.gizmoMode = i;
            }
        }
        // Vertical hairline between the tool cluster and the snap toggle.
        const float divX = padX + toolsTrackW + 9.0f * s;
        dl->AddLine(ImVec2(winPos.x + divX, winPos.y + 11.0f * s),
                    ImVec2(winPos.x + divX, winPos.y + height - 11.0f * s),
                    ui::ColorU32(theme::GodotTheme::SeparatorColor(), 0.9f), 1.0f);
        const std::string snapLabel = tr("tool.snap");
        ImGui::SetCursorPos(ImVec2(divX + 10.0f * s, padY));
        ui::ToggleSwitch("toolbar_snap", snapLabel.c_str(), &m_ctx.gizmoSnap,
                         tr("tool.snap_tip").c_str());
        const float leftEndX =
            divX + 10.0f * s + 34.0f * s + 8.0f * s + ImGui::CalcTextSize(snapLabel.c_str()).x;

        // ---- right: play controls (anchored to the right edge) ----
        const float playW = 80.0f * s;
        const float ctrlGap = 8.0f * s;
        const float controlsWidth = playW * 3.0f + ctrlGap * 2.0f;
        const float rightStart = winSize.x - controlsWidth - 12.0f * s;

        // ---- center: workspace tabs in a pill track, responsive to narrow widths ----
        const int wsCount = static_cast<int>(Workspace::Count);
        float tabFullW[static_cast<int>(Workspace::Count)] = {};
        const float tabGap = 4.0f * s;
        for (int i = 0; i < wsCount; ++i) {
            const std::string label = tr(WorkspaceKey(static_cast<Workspace>(i)));
            tabFullW[i] = ImGui::CalcTextSize(label.c_str()).x + ImGui::GetFontSize() * 0.95f +
                          28.0f * s;
        }
        const float tabsPad = 4.0f * s;
        const float compactTabW = iconBtn + 8.0f * s;
        const float moreBtnW = iconBtn + 4.0f * s;
        const float minStart = leftEndX + 14.0f * s;
        const float rightLimit = rightStart - 12.0f * s;
        const float availCenter = std::max(120.0f * s, rightLimit - minStart);
        const ui::TabBarLayout tabLayout = ui::ComputeTabBarLayout(
            availCenter, wsCount, tabFullW, compactTabW, tabGap, tabsPad, moreBtnW);
        const float tabsBlockW = tabLayout.blockW;
        float tabsStart = minStart;
        if (tabLayout.mode != ui::TabBarMode::Overflow) {
            tabsStart = std::clamp((winSize.x - tabsBlockW) * 0.5f, minStart,
                                   std::max(minStart, rightLimit - tabsBlockW));
        }
        drawTrack(tabsStart, tabsBlockW, trackY, buttonH + trackPad * 2.0f,
                  (buttonH + trackPad * 2.0f) * 0.30f);

        // Workspace tabs use flat buttons + a smoothly sliding active pill behind them. The
        // indicator glides to the newly selected tab instead of snapping, which makes workspace
        // switching (click / Ctrl+1..0 / menu) feel deliberate without adding visual noise.
        struct WsTabRect { int index; float x; float w; bool iconOnly; };
        std::vector<WsTabRect> wsRects;
        wsRects.reserve(wsCount + 1);
        float layoutX = tabsStart + tabsPad;
        if (tabLayout.mode == ui::TabBarMode::FullLabels) {
            for (int i = 0; i < wsCount; ++i) {
                wsRects.push_back({i, layoutX, tabFullW[i], false});
                layoutX += tabFullW[i] + tabGap;
            }
        } else if (tabLayout.mode == ui::TabBarMode::CompactIcons) {
            for (int i = 0; i < wsCount; ++i) {
                wsRects.push_back({i, layoutX, compactTabW, true});
                layoutX += compactTabW + tabGap;
            }
        } else {
            for (int i = 0; i < tabLayout.visibleCount; ++i) {
                wsRects.push_back({i, layoutX, compactTabW, true});
                layoutX += compactTabW + tabGap;
            }
        }
        const int activeIdx = static_cast<int>(m_ctx.workspace);
        float targetIndX = tabsStart + tabsPad;
        float targetIndW = compactTabW;
        bool activeVisible = false;
        for (const WsTabRect& r : wsRects) {
            if (r.index == activeIdx) {
                targetIndX = r.x;
                targetIndW = r.w;
                activeVisible = true;
                break;
            }
        }
        static float s_indX = 0.0f;
        static float s_indW = 0.0f;
        static double s_indLastTime = 0.0;
        static int s_indMode = -1;
        static bool s_indInit = false;
        const double indNow = ImGui::GetTime();
        const int modeInt = static_cast<int>(tabLayout.mode);
        if (!s_indInit || s_indMode != modeInt || !activeVisible) {
            s_indX = targetIndX;
            s_indW = targetIndW;
            s_indInit = activeVisible;
            s_indMode = modeInt;
        } else {
            const float dt = s_indLastTime > 0.0
                                 ? static_cast<float>(std::clamp(indNow - s_indLastTime, 0.0, 0.05))
                                 : 0.016f;
            const float k = 1.0f - std::exp(-dt * 22.0f);
            s_indX += (targetIndX - s_indX) * k;
            s_indW += (targetIndW - s_indW) * k;
            if (std::fabs(targetIndX - s_indX) < 0.05f) s_indX = targetIndX;
            if (std::fabs(targetIndW - s_indW) < 0.05f) s_indW = targetIndW;
        }
        s_indLastTime = indNow;
        if (activeVisible) {
            const float pillPad = 2.0f * s;
            const ImVec2 ia(winPos.x + s_indX, winPos.y + trackY + pillPad);
            const ImVec2 ib(winPos.x + s_indX + s_indW,
                            winPos.y + trackY + buttonH + trackPad * 2.0f - pillPad);
            const float indRound = (buttonH + trackPad * 2.0f - pillPad * 2.0f) * 0.30f;
            const ImVec4 ac = theme::GodotTheme::AccentColor();
            dl->AddRectFilled(ia, ib, ui::ColorU32(ac, 0.15f), indRound);
            dl->AddRect(ia, ib, ui::ColorU32(ac, 0.42f), indRound, 0, 1.0f);
            const float underlineW = std::min(s_indW * 0.40f, 34.0f * s);
            const float ux = ia.x + (s_indW - underlineW) * 0.5f;
            const float uy = ib.y - 4.0f * s;
            dl->AddRectFilled(ImVec2(ux, uy), ImVec2(ux + underlineW, uy + 2.0f * s),
                              ui::ColorU32(ac, 0.95f), 1.0f * s);
        }
        for (const WsTabRect& r : wsRects) {
            const Workspace ws = static_cast<Workspace>(r.index);
            const std::string label = tr(WorkspaceKey(ws));
            const std::string tip = label + " (" + WorkspaceShortcutText(ws) + ")";
            const std::string tabId = "ws_tab_" + std::to_string(r.index);
            ImGui::SetCursorPos(ImVec2(r.x, padY));
            const bool isActive = m_ctx.workspace == ws;
            if (ui::TabButton(tabId.c_str(), ui::WorkspaceIcon(r.index),
                              r.iconOnly ? nullptr : label.c_str(), ImVec2(r.w, buttonH), isActive,
                              tip.c_str())) {
                m_ctx.SetWorkspace(ws);
            }
        }
        if (tabLayout.mode == ui::TabBarMode::Overflow) {
            // Very narrow window: show the first icon tabs and put the rest behind "More".
            ImGui::SetCursorPos(ImVec2(layoutX, padY));
            const bool moreClicked = ui::IconOnlyButton(
                "ws_tabs_more", ui::Icon::More, ImVec2(moreBtnW, buttonH), false,
                tr("ui.toolbar.more").c_str(), false, true);
            if (moreClicked) ImGui::OpenPopup("##ws_tabs_more_menu");
            if (ImGui::BeginPopup("##ws_tabs_more_menu")) {
                for (int i = 0; i < wsCount; ++i) {
                    const Workspace ws = static_cast<Workspace>(i);
                    const std::string label = tr(WorkspaceKey(ws));
                    if (ImGui::MenuItem(label.c_str(), WorkspaceShortcutText(ws).c_str(),
                                        m_ctx.workspace == ws)) {
                        m_ctx.SetWorkspace(ws);
                    }
                }
                ImGui::EndPopup();
            }
        }

        // ---- right: play / pause / stop with shortcut tooltips ----
        const bool paused = m_ctx.playState == PlayState::Paused;
        const std::string playTip = std::string(tr("play.run")) + " (F5)";
        ImGui::SetCursorPos(ImVec2(rightStart, padY));
        if (ui::IconTextButton("toolbar_play", ui::Icon::Play, tr("play.run").c_str(),
                               ImVec2(playW, buttonH), false, true, false, playTip.c_str())) {
            m_ctx.Play();
        }
        ImGui::SameLine(0.0f, ctrlGap);
        const std::string pauseLabel = paused ? tr("play.resume") : tr("play.pause");
        const std::string pauseTip = pauseLabel + " (F7)";
        if (ui::IconTextButton("toolbar_pause", paused ? ui::Icon::Play : ui::Icon::Pause,
                               pauseLabel.c_str(), ImVec2(playW, buttonH), paused, false, false,
                               pauseTip.c_str(), true)) {
            m_ctx.PauseResume();
        }
        ImGui::SameLine(0.0f, ctrlGap);
        const std::string stopTip = std::string(tr("play.stop")) + " (F6)";
        if (ui::IconTextButton("toolbar_stop", ui::Icon::Stop, tr("play.stop").c_str(),
                               ImVec2(playW, buttonH), false, false, true, stopTip.c_str(), true)) {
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
        m_layoutBuilt = true;
        // Restore the layout saved in editor_layout.ini when one exists; only first launches
        // (or the explicit "Reset Layout" menu command) build the default dock tree, so a
        // layout the user arranged is never silently overwritten on startup.
        ImGuiDockNode* existing = ImGui::DockBuilderGetNode(dockId);
        if (m_forceDefaultLayout || existing == nullptr || existing->IsLeafNode()) {
            BuildDefaultLayout(dockId, viewport);
        }
        m_forceDefaultLayout = false;
    }
    ImGui::DockSpace(dockId, ImVec2(0.0f, 0.0f), ImGuiDockNodeFlags_PassthruCentralNode);
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
}

void EditorShell::DrawWorkspace() {
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    const bool open = ImGui::Begin(
        ui::StableWindowTitle(tr("panel.workspace"), "panel_workspace").c_str(), nullptr,
        ImGuiWindowFlags_NoScrollbar);
    ImGui::PopStyleVar();
    if (open) {
        // Shortcut focus context follows the active workspace.
        if (m_ctx.workspace == Workspace::Script) m_ctx.shortcuts.SetFocusedPanel("script");
        else if (m_ctx.workspace == Workspace::Blueprint) m_ctx.shortcuts.SetFocusedPanel("blueprint");
        else m_ctx.shortcuts.SetFocusedPanel("scene");
        const int idx = static_cast<int>(m_ctx.workspace);
        // Workspace switch transition: record the change time, then veil the freshly drawn
        // workspace with its base colour and fade the veil out over ~170 ms (ease-out-cubic).
        static int s_lastWsIndex = -1;
        static double s_wsSwitchTime = -10.0;
        const double wsNow = ImGui::GetTime();
        if (s_lastWsIndex != idx) {
            s_lastWsIndex = idx;
            s_wsSwitchTime = wsNow;
        }
        const float wsT = std::getenv("GE_REDUCED_MOTION") != nullptr
                              ? 1.0f
                              : static_cast<float>(std::clamp((wsNow - s_wsSwitchTime) / 0.17, 0.0, 1.0));
        if (idx >= 0 && idx < static_cast<int>(Workspace::Count) &&
            m_ctx.workspaceContent[idx]) {
            m_ctx.workspaceContent[idx](m_ctx);
        } else {
            // Defensive fallback when a workspace editor module is absent (e.g. its cmake
            // fragment was disabled). All 10 slots normally install a content hook.
            static const char* kPlaceholderKeys[static_cast<int>(Workspace::Count)] = {
                "placeholder.scene2d", "placeholder.scene2d", "placeholder.scene3d",
                "placeholder.blueprint", "placeholder.script", "placeholder.ai",
                "ui.placeholder.sheet", "ui.placeholder.animation", "ui.placeholder.audio",
                "ui.placeholder.tilemap"};
            const char* key = "placeholder.scene2d";
            if (idx >= 0 && idx < static_cast<int>(Workspace::Count)) key = kPlaceholderKeys[idx];
            ui::EmptyState(ui::WorkspaceIcon(idx), tr(key).c_str(),
                           tr("ui.placeholder.hint").c_str(), nullptr, "##ws_placeholder");
            if (m_ctx.workspace == Workspace::Scene && m_ctx.sceneModule != nullptr) {
                ImGui::SetCursorPos(ImVec2(16.0f, 16.0f));
                ImGui::Text("Scene: %s  (%d nodes)", m_ctx.sceneModule->GetScene().Name().c_str(),
                            static_cast<int>(m_ctx.sceneModule->GetScene().NodeCount()));
            }
        }
        if (wsT < 1.0f) {
            const float veil = (1.0f - ui::EaseOutCubic(wsT)) * 0.82f;
            ImDrawList* wdl = ImGui::GetWindowDrawList();
            const ImVec2 wp = ImGui::GetWindowPos();
            const ImVec2 ws = ImGui::GetWindowSize();
            wdl->AddRectFilled(wp, ImVec2(wp.x + ws.x, wp.y + ws.y),
                               ui::ColorU32(theme::GodotTheme::BaseColor(), veil));
            // Thin accent glint sweeping across the top edge reinforces the switch direction.
            const float sx = wp.x + ws.x * ui::EaseOutCubic(wsT);
            const float glintW = 120.0f * (m_ctx.uiScale > 0.0f ? m_ctx.uiScale : 1.0f);
            wdl->AddRectFilled(ImVec2(std::max(wp.x, sx - glintW), wp.y),
                               ImVec2(std::min(wp.x + ws.x, sx), wp.y + 2.0f),
                               ui::ColorU32(theme::GodotTheme::AccentColor(), (1.0f - wsT) * 0.55f));
        }
    }
    ImGui::End();
}

void EditorShell::StartViewFade(float r, float g, float b, float duration) {
    if (std::getenv("GE_REDUCED_MOTION") != nullptr) {
        m_viewFadeStart = -1.0;
        return;
    }
    m_viewFadeColor[0] = r;
    m_viewFadeColor[1] = g;
    m_viewFadeColor[2] = b;
    m_viewFadeDuration = std::max(0.05f, duration);
    m_viewFadeStart = ImGui::GetCurrentContext() != nullptr ? ImGui::GetTime() : -1.0;
}

void EditorShell::DrawViewFade() {
    if (m_viewFadeStart < 0.0 || ImGui::GetCurrentContext() == nullptr) return;
    const float t = static_cast<float>((ImGui::GetTime() - m_viewFadeStart) / m_viewFadeDuration);
    if (t >= 1.0f) {
        m_viewFadeStart = -1.0;
        return;
    }
    const float alpha = (1.0f - ui::EaseOutCubic(std::max(0.0f, t))) * 0.92f;
    if (alpha <= 0.002f) return;
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::GetForegroundDrawList()->AddRectFilled(
        vp->Pos, ImVec2(vp->Pos.x + vp->Size.x, vp->Pos.y + vp->Size.y),
        ui::ColorU32(ImVec4(m_viewFadeColor[0], m_viewFadeColor[1], m_viewFadeColor[2], alpha)));
}

void EditorShell::DrawStatusBar(const ImGuiViewport* viewport, float statusHeight) {
    const float s = m_ctx.uiScale > 0.0f ? m_ctx.uiScale : 1.0f;
    const float barTop = viewport->Pos.y + viewport->Size.y - statusHeight;
    ImGui::SetNextWindowPos(ImVec2(viewport->Pos.x, barTop));
    ImGui::SetNextWindowSize(ImVec2(viewport->Size.x, statusHeight));
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                                   ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar |
                                   ImGuiWindowFlags_NoSavedSettings |
                                   ImGuiWindowFlags_NoDocking |
                                   ImGuiWindowFlags_NoBringToFrontOnFocus;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f * s, 3.0f * s));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8.0f * s, 0.0f));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, theme::GodotTheme::PanelHeaderColor());
    if (ImGui::Begin("##GodotStatusBar", nullptr, flags)) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddLine(ImVec2(viewport->Pos.x, barTop), ImVec2(viewport->Pos.x + viewport->Size.x, barTop),
                    ui::ColorU32(theme::GodotTheme::BorderColor()), 1.0f);
        const float lineH = ImGui::GetTextLineHeight();

        // ---- play state: pulsing status dot + label ----
        ImVec4 stateColor = theme::GodotTheme::TextDimColor();
        if (m_ctx.playState == PlayState::Playing) stateColor = theme::GodotTheme::SuccessColor();
        else if (m_ctx.playState == PlayState::Paused) stateColor = theme::GodotTheme::WarnColor();
        float dotAlpha = 0.9f;
        if (m_ctx.playState == PlayState::Playing) {
            dotAlpha = 0.55f + 0.45f * static_cast<float>(std::sin(ImGui::GetTime() * 4.0f) * 0.5 + 0.5);
        }
        const ImVec2 dotP = ImGui::GetCursorScreenPos();
        dl->AddCircleFilled(ImVec2(dotP.x + 4.0f * s, dotP.y + lineH * 0.5f), 4.0f * s,
                            ui::ColorU32(stateColor, dotAlpha), 20);
        ImGui::Dummy(ImVec2(8.0f * s, lineH));
        ImGui::SameLine(0.0f, 6.0f * s);
        ImGui::TextColored(stateColor, "%s", tr(PlayStateKey(m_ctx.playState)).c_str());

        auto sep = [&]() {
            ImGui::SameLine();
            ImGui::TextDisabled("·");
            ImGui::SameLine();
        };
        auto labelValue = [&](const char* label, const std::string& value, const ImVec4* color) {
            ImGui::TextDisabled("%s", label);
            ImGui::SameLine(0.0f, 4.0f * s);
            if (color != nullptr) ImGui::TextColored(*color, "%s", value.c_str());
            else ImGui::TextUnformatted(value.c_str());
        };

        const float verTextW =
            ImGui::CalcTextSize((std::string("GEngine v") + kEngineVersion).c_str()).x;
        const float rightReserve = verTextW + 18.0f * s;
        const float contentRight = viewport->Size.x - 10.0f * s - rightReserve;

        sep();
        const float fps = (m_ctx.app != nullptr) ? m_ctx.app->GetTime().FPS() : 0.0f;
        char fpsBuf[32];
        std::snprintf(fpsBuf, sizeof(fpsBuf), "%.0f", fps);
        labelValue(tr("status.fps").c_str(), fpsBuf, nullptr);

        sep();
        const int nodes = m_ctx.sceneModule != nullptr
                              ? static_cast<int>(m_ctx.sceneModule->GetScene().NodeCount())
                              : 0;
        labelValue(tr("status.nodes").c_str(), std::to_string(nodes), nullptr);

        sep();
        const std::string selName = m_ctx.selectedNode != nullptr
                                        ? ui::EllipsizeText(m_ctx.selectedNode->Name(), 200.0f * s)
                                        : std::string("-");
        labelValue(tr("status.selected").c_str(), selName, nullptr);

        const size_t errors = m_ctx.RecentErrorCount();
        if (errors > 0) {
            ImGui::SameLine(0.0f, 8.0f * s);
            // Red-tinted pill so errors stand out at a glance without shouting.
            const std::string errText =
                std::string(tr("status.errors")) + " " + std::to_string(errors);
            const ImVec2 ts = ImGui::CalcTextSize(errText.c_str());
            const ImVec2 p = ImGui::GetCursorScreenPos();
            const ImVec2 p2(p.x + ts.x + 14.0f * s, p.y + lineH);
            const ImVec4 ec = theme::GodotTheme::ErrorColor();
            dl->AddRectFilled(p, p2, ui::ColorU32(ec, 0.16f), lineH * 0.5f);
            dl->AddRect(p, p2, ui::ColorU32(ec, 0.55f), lineH * 0.5f, 0, 1.0f);
            dl->AddText(ImVec2(p.x + 7.0f * s, p.y), ui::ColorU32(ec), errText.c_str());
            ImGui::Dummy(ImVec2(ts.x + 14.0f * s, lineH));
        }

        if (!m_ctx.statusMessage.empty()) {
            const float used = ImGui::GetCursorPosX();
            const float room = contentRight - used - 16.0f * s;
            if (room > 40.0f * s) {
                sep();
                const std::string msg = ui::EllipsizeText(m_ctx.statusMessage, room);
                ImGui::TextColored(theme::GodotTheme::AccentTextColor(), "%s", msg.c_str());
            }
        }

        // ---- engine version pinned to the right edge ----
        const std::string ver = std::string("GEngine v") + kEngineVersion;
        ImGui::SameLine();
        const float verX = viewport->Size.x - verTextW - 12.0f * s;
        if (verX > ImGui::GetCursorPosX()) ImGui::SetCursorPosX(verX);
        ImGui::TextDisabled("%s", ver.c_str());
    }
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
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
    if (m_useVulkan) {
#if defined(GE_HAVE_VULKAN) && GE_HAVE_VULKAN
        ImGui_ImplVulkan_NewFrame();
#endif
    } else {
        ImGui_ImplOpenGL3_NewFrame();
    }
    ImGui_ImplSDL2_NewFrame();
    ImGui::NewFrame();
    {
        const ImVec4 base = theme::GodotTheme::BaseColor();
        m_lastBase[0] = base.x;
        m_lastBase[1] = base.y;
        m_lastBase[2] = base.z;
    }

    if (m_showWelcome) {
        const bool wasWelcome = m_showWelcome;
        DrawWelcomeScreen(m_ctx, m_showWelcome);
        if (wasWelcome && !m_showWelcome) {
            Onboarding::Get().LoadFromFile(UserSettingsPath());
            m_ctx.showOnboarding = Onboarding::Get().ShouldShowOnFirstRun();
            StartViewFade(m_lastBase[0], m_lastBase[1], m_lastBase[2], 0.22f);
        }
        DrawViewFade();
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
#if defined(GE_HAS_PROFILER_PANEL) && GE_HAS_PROFILER_PANEL
    DrawProfilerPanel(m_ctx);
#endif
    DrawAiPanel(m_ctx);
    DrawAiConnectWindow(m_ctx);
    DrawWorkspace();
    DrawShortcutsWindow(m_ctx);
    DrawEditorSettingsWindow(m_ctx);
    DrawRecoveryDialog(m_ctx);
    if (m_showResetLayoutConfirm) {
        ImGui::OpenPopup("##reset_layout_confirm");
        if (ui::ConfirmModal("##reset_layout_confirm", tr("menu.editor.reset_layout").c_str(),
                             tr("ui.reset_layout_confirm").c_str(),
                             tr("ui.common.confirm").c_str(), tr("ui.common.cancel").c_str())) {
            m_layoutBuilt = false;
            m_forceDefaultLayout = true;
            m_showResetLayoutConfirm = false;
        }
        if (!ImGui::IsPopupOpen("##reset_layout_confirm")) m_showResetLayoutConfirm = false;
    }
    DrawAboutWindow(m_ctx);
    DrawProjectWizard(m_ctx);
    DrawImportWizard(m_ctx);
    DrawExportDialog(m_ctx);
    DrawOnboardingWindow(m_ctx);
    DrawUpdateDialog(m_ctx);
    if (m_ctx.showImGuiMetrics) ImGui::ShowMetricsWindow(&m_ctx.showImGuiMetrics);
    DrawStatusBar(viewport, statusH);
    DrawViewFade();

    // Periodic autosave snapshot (scene + open scripts) every 20 s while editing.
    if (m_ctx.playState == PlayState::Stopped && m_ctx.writeAutosave && m_ctx.sceneModule != nullptr) {
        static double s_lastAutosave = 0.0;
        const double now = ImGui::GetTime();
        if (s_lastAutosave <= 0.0) s_lastAutosave = now;
        if (now - s_lastAutosave >= 20.0) {
            s_lastAutosave = now;
            const std::string autosaveDir = fs::JoinPath(paths::ProjectRoot(), ".autosave");
            if (fs::IsDirectory(autosaveDir) || fs::CreateDirectories(autosaveDir)) {
                m_ctx.writeAutosave(autosaveDir);
            }
        }
    }

    ImGui::Render();
    logFirstFrame();
}

void EditorShell::OnRender(float dt) {
    (void)dt;
    if (!m_active) return;
    if (m_useVulkan) {
#if defined(GE_HAVE_VULKAN) && GE_HAVE_VULKAN
        VulkanContext& vk = VulkanContext::Get();
        if (!vk.IsActive() || !vk.IsInFrame()) return;
        if (!vk.IsInMainPass() && !vk.BeginMainPass()) return;
        ImGui_ImplVulkan_RenderDrawData(ImGui::GetDrawData(), vk.GetCommandBuffer());
        vk.EndMainPass();
#endif
        return;
    }
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
}

} // namespace ge::editor
