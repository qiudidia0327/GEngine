#include "scene/SceneModule.h"

#include "audio/AudioSystem.h"
#include "core/Application.h"
#include "core/ErrorCode.h"
#include "log/Logger.h"
#include "physics/Physics2D.h"
#include "platform/FileSystem.h"
#include "platform/Paths.h"
#include "platform/Window.h"
#include "render/SceneRenderer.h"
#include "resource/ResourceManager.h"
#include "scene/SceneSerializer.h"

#include "nlohmann/json.hpp"

namespace ge {

SceneModule::SceneModule(std::string scenePath) : m_requestedScenePath(std::move(scenePath)) {}

SceneModule::~SceneModule() = default;

bool SceneModule::OnInitialize(Application& app) {
    const bool headless = app.IsHeadless();
    m_app = &app;

    ResourceManager& resources = ResourceManager::Get();
    resources.Initialize(paths::ProjectRoot());
    // Hot reload is an editor-only feature: enabled for interactive editor runs, disabled in
    // headless/agent/benchmark runs.
    resources.SetHotReloadEnabled(!headless && !app.IsAgentMode());

    Physics2D::Get().Initialize(Vec2{0.0f, -9.81f});
    AudioSystem::Get().Initialize(!headless);

    // Determine scene to load: explicit --scene, else the project's start_scene from
    // project.geproj (templates/new projects), else the default example scene if present.
    std::string scenePath = m_requestedScenePath;
    if (scenePath.empty()) {
        const std::string projectFile = fs::JoinPath(paths::ProjectRoot(), "project.geproj");
        if (fs::Exists(projectFile)) {
            std::string text;
            if (fs::ReadTextFile(projectFile, text)) {
                const nlohmann::json doc = nlohmann::json::parse(text, nullptr, false);
                if (!doc.is_discarded() && doc.is_object() && doc.contains("start_scene") &&
                    doc["start_scene"].is_string()) {
                    const std::string rel = doc["start_scene"].get<std::string>();
                    if (!rel.empty()) scenePath = fs::JoinPath(paths::ProjectRoot(), rel);
                }
            }
        }
    }
    if (scenePath.empty()) {
        const std::string example = fs::JoinPath(paths::AssetsDir(), "scenes/smoke.gescene");
        if (fs::Exists(example)) scenePath = example;
    }

    m_scene = std::make_unique<Scene>("Main");
    if (!scenePath.empty()) {
        std::string resolved = scenePath;
        if (!fs::Exists(resolved)) {
            // Try relative to project root.
            resolved = fs::JoinPath(paths::ProjectRoot(), scenePath);
        }
        if (fs::Exists(resolved)) {
            ErrorCode err = ErrorCode::Ok;
            if (SceneSerializer::LoadFromFile(*m_scene, resolved, &err)) {
                m_loadedPath = resolved;
            } else {
                GE_WARNF("scene", ErrorCode::SceneParseFailed,
                         "Failed to load scene '%s' (code %d); using empty scene", resolved.c_str(),
                         ToInt(err));
            }
        } else {
            GE_WARNF("scene", ErrorCode::SceneFileNotFound,
                     "Scene file '%s' not found; using empty scene", resolved.c_str());
        }
    }

    m_initialized = true;
    // Standalone runtime (GERuntime / --runtime): draw the 3D scene into the window each frame.
    // The editor renders 3D through the orbit Scene3D viewport FBO instead.
    m_runtimeRender = !headless && app.Options().noEditor;
    if (m_runtimeRender) {
        m_sceneRenderer = std::make_unique<SceneRenderer>();
        if (!m_sceneRenderer->Initialize()) {
            GE_WARN("render", ErrorCode::GLContextFailed,
                    "3D runtime renderer init failed; scene will not be drawn");
            m_sceneRenderer.reset();
        }
    }
    GE_INFOF("scene", ErrorCode::Ok, "SceneModule ready (scene='%s', nodes=%llu, headless=%d)",
             m_scene->Name().c_str(), static_cast<unsigned long long>(m_scene->NodeCount()),
             headless ? 1 : 0);
    return true;
}

void SceneModule::OnShutdown() {
    if (!m_initialized) return;
    if (m_sceneRenderer) {
        m_sceneRenderer->Shutdown();
        m_sceneRenderer.reset();
    }
    m_app = nullptr;
    if (m_scene) m_scene->Clear();
    AudioSystem::Get().Shutdown();
    Physics2D::Get().Shutdown();
    ResourceManager::Get().Shutdown();
    m_initialized = false;
}

void SceneModule::SetScene(std::unique_ptr<Scene> scene) {
    if (m_scene) m_scene->Clear();
    Physics2D::Get().Clear();
    m_scene = std::move(scene);
    if (!m_scene) m_scene = std::make_unique<Scene>("Main");
}

void SceneModule::OnFixedUpdate(float fixedDt) {
    if (!m_initialized || !m_scene || !m_simEnabled || m_simPaused) return;
    // Physics advances on the fixed timestep, independent from frame rate.
    Physics2D::Get().Step(fixedDt);
    m_scene->FixedUpdate(fixedDt);
}

void SceneModule::OnUpdate(float dt) {
    if (!m_initialized || !m_scene || !m_simEnabled || m_simPaused) return;
    m_scene->Update(dt);
    AudioSystem::Get().Update();
}

void SceneModule::OnRender(float dt) {
    (void)dt;
    if (!m_initialized || !m_scene) return;
    m_scene->Render();
    if (!m_runtimeRender || !m_sceneRenderer || m_app == nullptr) return;
    Window* window = m_app->GetWindow();
    if (window == nullptr) return;
    const int w = window->Width();
    const int h = window->Height();
    if (w <= 0 || h <= 0) return;
    const float aspect = static_cast<float>(w) / static_cast<float>(h);
    Mat4 view;
    Mat4 proj;
    Vec4 clear{0.045f, 0.055f, 0.075f, 1.0f};
    if (!SceneRenderer::ComputeSceneCamera(*m_scene, aspect, view, proj, clear)) {
        view = SceneRenderer::BuildOrbitView(Vec3{0.0f, 1.5f, 0.0f}, 35.0f, -20.0f, 11.0f);
        proj = SceneRenderer::BuildPerspective(60.0f, aspect, 0.1f, 300.0f);
    }
    m_sceneRenderer->RenderScene(*m_scene, view, proj, w, h, false, nullptr, &clear);
}

void SceneModule::ResetScene() {
    if (!m_scene) return;
    m_simPaused = false;
    Physics2D::Get().Clear();
    m_scene->Clear();
    if (!m_loadedPath.empty() && fs::Exists(m_loadedPath)) {
        ErrorCode err = ErrorCode::Ok;
        if (!SceneSerializer::LoadFromFile(*m_scene, m_loadedPath, &err)) {
            GE_WARNF("scene", ErrorCode::SceneParseFailed,
                     "Failed to reload scene '%s' on reset (code %d)", m_loadedPath.c_str(),
                     ToInt(err));
        }
    }
}

bool SceneModule::OpenProject(const std::string& projectDir) {
    const std::string root = fs::Normalize(fs::Absolute(projectDir));
    const std::string projectFile = fs::JoinPath(root, "project.geproj");
    if (root.empty() || !fs::IsRegularFile(projectFile)) {
        GE_WARNF("scene", ErrorCode::SceneFileNotFound, "Project file not found: '%s'",
                 projectFile.c_str());
        return false;
    }
    std::string startRel = "assets/scenes/main.gescene";
    std::string text;
    if (fs::ReadTextFile(projectFile, text)) {
        const nlohmann::json doc = nlohmann::json::parse(text, nullptr, false);
        if (!doc.is_discarded() && doc.is_object() && doc.contains("start_scene") &&
            doc["start_scene"].is_string()) {
            const std::string rel = doc["start_scene"].get<std::string>();
            if (!rel.empty()) startRel = rel;
        }
    }
    std::string scenePath = fs::JoinPath(root, startRel);
    if (!fs::IsRegularFile(scenePath)) {
        scenePath = fs::JoinPath(root, "assets/scenes/main.gescene");
    }
    if (!fs::IsRegularFile(scenePath)) {
        GE_WARNF("scene", ErrorCode::SceneFileNotFound,
                 "Start scene not found in project '%s' (tried '%s')", root.c_str(), startRel.c_str());
        return false;
    }
    paths::SetProjectRoot(root);
    ResourceManager& resources = ResourceManager::Get();
    resources.Initialize(root);
    resources.Clear();
    Physics2D::Get().Clear();
    m_simPaused = false;
    ErrorCode err = ErrorCode::Ok;
    if (!SceneSerializer::LoadFromFile(*m_scene, scenePath, &err)) {
        GE_WARNF("scene", ErrorCode::SceneParseFailed, "Failed to load scene '%s' (code %d)",
                 scenePath.c_str(), ToInt(err));
        return false;
    }
    m_loadedPath = scenePath;
    m_requestedScenePath = scenePath;
    GE_INFOF("scene", ErrorCode::Ok, "Opened project '%s' (scene='%s')", root.c_str(),
             scenePath.c_str());
    return true;
}

void RegisterDefaultEngineModules(Application& app) {
    app.RegisterModule(std::make_unique<SceneModule>(app.Options().scenePath));
}

} // namespace ge
