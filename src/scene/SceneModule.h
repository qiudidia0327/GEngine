#pragma once

#include "core/IModule.h"
#include "scene/Scene.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

namespace ge {

class Application;
class SceneRenderer;
class SpriteBatchRenderer;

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
    // Replaces the active scene with the given scene file (relative paths resolve against the
    // project root). Increments SceneGeneration() so scripting can restart its scene state.
    bool LoadSceneFile(const std::string& scenePath);
    // Deferred scene switch (safe to call from inside a Lua callback): the load is applied at
    // the start of the next SceneModule::OnUpdate. Returns false if the file cannot be found.
    bool RequestSceneLoad(const std::string& scenePath);
    // Bumped whenever the active scene is replaced/reloaded (SetScene/ResetScene/OpenProject/
    // LoadSceneFile).
    uint64_t SceneGeneration() const { return m_sceneGeneration; }
    // Runs inside SceneModule::OnRender before the queued world/HUD draw lists are flushed.
    // ScriptModule installs the Lua OnRender pass here so script draw calls are submitted and
    // rendered in the same frame (instead of one frame late as a later module's OnRender would).
    void SetPreRenderHook(std::function<void(Scene&)> hook) { m_preRenderHook = std::move(hook); }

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
    std::unique_ptr<SpriteBatchRenderer> m_spriteBatch;
    std::string m_pendingScenePath;
    std::function<void(Scene&)> m_preRenderHook;
    uint64_t m_sceneGeneration = 0;
};

// Registers the standard engine modules (SceneModule) on an Application.
void RegisterDefaultEngineModules(Application& app);

} // namespace ge
