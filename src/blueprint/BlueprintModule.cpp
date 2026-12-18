#include "blueprint/BlueprintModule.h"

#include "blueprint/BlueprintLuaInterop.h"
#include "core/Application.h"
#include "core/ErrorCode.h"
#include "log/Logger.h"
#include "scripting/LuaVM.h"
#include "scripting/ScriptModule.h"

#include <memory>

namespace ge {

bool BlueprintModule::OnInitialize(Application& app) {
    ScriptModule* scripting = app.FindModule<ScriptModule>();
    if (scripting == nullptr) return true;
    LuaVM& vm = scripting->GetVM();
    if (!vm.IsInitialized()) return true;
    RegisterBlueprintLuaBindings(vm);
    BlueprintLuaRuntime::Get().SetActiveVM(&vm);
    GE_INFO("interop", ErrorCode::Ok, "Blueprint <-> Lua interop ready (lua.call / ge.run_blueprint)");
    return true;
}

void BlueprintModule::OnShutdown() {
    // Runs before ScriptModule tears down the Lua state (modules shut down in reverse order).
    BlueprintLuaRuntime::Get().Shutdown();
}

void BlueprintModule::OnUpdate(float dt) { BlueprintLuaRuntime::Get().Tick(dt); }

void RegisterBlueprintModule(Application& app) {
    app.RegisterModule(std::make_unique<BlueprintModule>());
}

} // namespace ge
