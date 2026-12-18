#include "scripting/ScriptModule.h"

#include "core/Application.h"
#include "core/ErrorCode.h"
#include "log/Logger.h"
#include "scene/SceneModule.h"

namespace ge {

ScriptModule::ScriptModule() = default;
ScriptModule::~ScriptModule() = default;

bool ScriptModule::OnInitialize(Application& app) {
    m_sceneModule = app.FindModule<SceneModule>();
    if (!m_vm.Initialize()) {
        GE_ERROR("lua", ErrorCode::ScriptBindFailed, "Failed to initialize LuaVM");
        return false;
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
    m_sceneModule = nullptr;
}

void ScriptModule::OnFixedUpdate(float fixedDt) {
    if (m_sceneModule == nullptr || !m_vm.IsInitialized()) return;
    SceneModule* sm = m_sceneModule;
    if (!sm->IsSimulationEnabled() || sm->IsSimulationPaused()) return;
    m_vm.FixedUpdateScene(sm->GetScene(), fixedDt);
}

void ScriptModule::OnUpdate(float dt) {
    if (m_sceneModule == nullptr || !m_vm.IsInitialized()) return;
    if (!m_sceneModule->IsSimulationEnabled() || m_sceneModule->IsSimulationPaused()) return;
    Scene& scene = m_sceneModule->GetScene();
    if (!m_sceneStarted && scene.IsStarted()) {
        m_vm.SetScene(&scene);
        m_vm.StartScene(scene);
        m_sceneStarted = true;
    }
    m_vm.UpdateScene(scene, dt);
}

void ScriptModule::OnRender(float dt) {
    (void)dt;
    if (m_sceneModule == nullptr || !m_vm.IsInitialized()) return;
    m_vm.RenderScene(m_sceneModule->GetScene());
}

void RegisterScriptingModule(Application& app) {
    app.RegisterModule(std::make_unique<ScriptModule>());
}

} // namespace ge
