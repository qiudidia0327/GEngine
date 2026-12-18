#pragma once

#include "core/IModule.h"

namespace ge {

class Application;

// Wires the blueprint <-> Lua interop runtime to the application's ScriptModule: registers the
// ge.run_blueprint bindings on the LuaVM, points lua.call nodes at it and advances delayed
// blueprint flows started from Lua. Register after ScriptModule and before the editor modules.
class BlueprintModule : public IModule {
public:
    const char* Name() const override { return "BlueprintModule"; }

    bool OnInitialize(Application& app) override;
    void OnShutdown() override;
    void OnUpdate(float dt) override;
};

void RegisterBlueprintModule(Application& app);

} // namespace ge
