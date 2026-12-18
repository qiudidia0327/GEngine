#pragma once

#include "core/IModule.h"
#include "scene/Scene.h"

#include <memory>
#include <string>

namespace ge {

class Application;
class SceneRenderer;

// Engine module that owns the active scene and drives physics, scripting hooks, audio update
// and scene lifecycle in sync with the Application main loop.
class SceneModule : public IModule {
public:
    explicit SceneModule(std::string scenePath = "");
    ~SceneModule() override;

    const char* Name() const override { return "SceneModule"; }

    bool OnInitialize(Application& app) override;
    void OnShutdown() override;
    void OnFixedUpdate(float fixedDt) override;
    void OnUpdate(float dt) override;
    void OnRender(float dt) override;

    Scene& GetScene() { return *m_scene; }
    const Scene& GetScene() const { return *m_scene; }
    void SetScene(std::unique_ptr<Scene> scene);
    const std::string& LoadedPath() const { return m_loadedPath; }

    // Editor play controls: when editorStopped the scene/physics are not simulated
    // (editing mode). Headless/runtime runs keep default SimulationEnabled=true.
    void SetSimulationEnabled(bool enabled) { m_simEnabled = enabled; }
    bool IsSimulationEnabled() const { return m_simEnabled; }
    void SetSimulationPaused(bool paused) { m_simPaused = paused; }
    bool IsSimulationPaused() const { return m_simPaused; }
    // Stops simulation, clears the scene and reloads the scene file (editor Stop button).
    void ResetScene();
    // Switches the active project in-process: sets ProjectRoot, re-initializes resources and
    // loads the project's start scene (project.geproj) into the existing Scene instance.
    bool OpenProject(const std::string& projectDir);

private:
    std::unique_ptr<Scene> m_scene;
    std::string m_requestedScenePath;
    std::string m_loadedPath;
    bool m_initialized = false;
    bool m_simEnabled = true;
    bool m_simPaused = false;
    Application* m_app = nullptr;
    bool m_runtimeRender = false;
    std::unique_ptr<SceneRenderer> m_sceneRenderer;
};

// Registers the standard engine modules (SceneModule) on an Application.
void RegisterDefaultEngineModules(Application& app);

} // namespace ge
