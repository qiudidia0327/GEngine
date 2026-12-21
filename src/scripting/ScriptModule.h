#pragma once

#include "core/IModule.h"
#include "scripting/LuaVM.h"

#include <memory>

namespace ge {

class Application;
class SceneModule;

// Application module that owns the LuaVM and drives per-node Lua script hooks
// in sync with the SceneModule (Awake/Start/FixedUpdate/Update/Render/Destroy).
class ScriptModule : public IModule {
public:
    ScriptModule();
    ~ScriptModule() override;

    const char* Name() const override { return "ScriptModule"; }

    bool OnInitialize(Application& app) override;
    void OnShutdown() override;
    void OnFixedUpdate(float fixedDt) override;
    void OnUpdate(float dt) override;
    void OnRender(float dt) override;
    bool IsSceneScriptsStarted() const { return m_sceneStarted; }

    LuaVM& GetVM() { return m_vm; }
    const LuaVM& GetVM() const { return m_vm; }

    // Editor stop button: fires OnDestroy for running scripts and allows a fresh start.
    void StopScripts();

private:
    LuaVM m_vm;
    SceneModule* m_sceneModule = nullptr;
    bool m_sceneStarted = false;
    uint64_t m_lastSceneGeneration = 0;
};

// Registers the scripting module on an Application (call after SceneModule is registered).
void RegisterScriptingModule(Application& app);

} // namespace ge
