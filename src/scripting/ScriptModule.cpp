#include "scripting/ScriptModule.h"

#include "core/Application.h"
#include "core/ErrorCode.h"
#include "log/Logger.h"
#include "profiler/Profiler.h"
#include "scene/SceneModule.h"

namespace ge {

ScriptModule::ScriptModule() = default;
ScriptModule::~ScriptModule() = default;

bool ScriptModule::OnInitialize(Application& app) {
    GE_PROFILE_SCOPE_CAT("script.init", "script");
    m_sceneModule = app.FindModule<SceneModule>();
    if (!m_vm.Initialize()) {
        GE_ERROR("lua", ErrorCode::ScriptBindFailed, "Failed to initialize LuaVM");
        return false;
    }
    if (Profiler::Get().IsEnabled()) m_vm.SetProfilerHook(true);
    if (m_sceneModule != nullptr) {
        m_lastSceneGeneration = m_sceneModule->SceneGeneration();
        // ge.load_scene(path): deferred to the start of the next SceneModule::OnUpdate.
        m_vm.SetSceneLoader([this](const std::string& path) {
            return m_sceneModule != nullptr && m_sceneModule->RequestSceneLoad(path);
        });
        // Submit Lua OnRender draw commands inside SceneModule::OnRender, before it flushes the
        // sprite batch and HUD lists (otherwise they would only appear one frame later).
        m_sceneModule->SetPreRenderHook([this](Scene& scene) {
            GE_PROFILE_SCOPE_CAT("script.pre_render", "script");
            if (m_vm.IsInitialized()) m_vm.RenderScene(scene);
        });
    }
    GE_INFO("lua", ErrorCode::Ok, "ScriptModule ready");
    return true;
}

void ScriptModule::StopScripts() {
    if (m_sceneStarted && m_sceneModule != nullptr && m_vm.IsInitialized()) {
        m_vm.StopScene(m_sceneModule->GetScene());
    }
    m_sceneStarted = false;
}

void ScriptModule::OnShutdown() {
    if (m_vm.IsInitialized()) {
        if (m_sceneStarted && m_sceneModule != nullptr) {
            m_vm.StopScene(m_sceneModule->GetScene());
            m_sceneStarted = false;
        }
        m_vm.Shutdown();
    }
    if (m_sceneModule != nullptr) m_sceneModule->SetPreRenderHook(nullptr);
    m_sceneModule = nullptr;
}

void ScriptModule::OnFixedUpdate(float fixedDt) {
    GE_PROFILE_SCOPE_CAT("script.fixed_update", "script");
    if (m_sceneModule == nullptr || !m_vm.IsInitialized()) return;
    SceneModule* sm = m_sceneModule;
    if (!sm->IsSimulationEnabled() || sm->IsSimulationPaused()) return;
    m_vm.FixedUpdateScene(sm->GetScene(), fixedDt);
}

void ScriptModule::OnUpdate(float dt) {
    GE_PROFILE_SCOPE_CAT("script.update", "script");
    if (m_sceneModule == nullptr || !m_vm.IsInitialized()) return;
    if (!m_sceneModule->IsSimulationEnabled() || m_sceneModule->IsSimulationPaused()) return;
    Scene& scene = m_sceneModule->GetScene();
    // The active scene was replaced/reloaded (ge.load_scene, ResetScene, SetScene, OpenProject):
    // drop stale per-node script state and let the new scene start fresh.
    const uint64_t generation = m_sceneModule->SceneGeneration();
    if (generation != m_lastSceneGeneration) {
        m_lastSceneGeneration = generation;
        m_sceneStarted = false;
        m_vm.ResetSceneState();
    }
    if (!m_sceneStarted && scene.IsStarted()) {
        m_vm.SetScene(&scene);
        m_vm.StartScene(scene);
        m_sceneStarted = true;
    }
    m_vm.UpdateScene(scene, dt);
}

void ScriptModule::OnRender(float dt) {
    (void)dt;
    // Lua OnRender is invoked through SceneModule::SetPreRenderHook so draw commands flush in
    // the same frame; nothing to do here.
}

void RegisterScriptingModule(Application& app) {
    app.RegisterModule(std::make_unique<ScriptModule>());
}

} // namespace ge
