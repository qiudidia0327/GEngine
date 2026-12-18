#pragma once

#include "blueprint/BlueprintGraph.h"
#include "blueprint/BlueprintTypes.h"
#include "blueprint/BlueprintVM.h"

#include <memory>
#include <string>
#include <utility>
#include <vector>

struct lua_State;

namespace ge {

class LuaVM;

// ---- Blueprint <-> Lua value conversion ----
// Vec2/Vec3 map to Lua tables {x=, y=, (z=)}; array-style tables {x, y, z} are accepted too.
void PushBlueprintValue(lua_State* L, const BlueprintValue& value);
// Reads the Lua value at stack `index` into a BlueprintValue. A concrete `preferred` pin type
// coerces the result (e.g. number -> Int, Int -> Float, Bool -> Int).
BlueprintValue ReadLuaValue(lua_State* L, int index, PinType preferred = PinType::Any);

// Runtime bridge for both directions of the stage 11 interop module:
//  - blueprint -> Lua (`lua.call` node): calls functions from Lua script files loaded into
//    cached isolated module environments (fallback globals like node scripts).
//  - Lua -> blueprint (`ge.run_blueprint`): loads .gebp files, applies variable overrides,
//    starts the flow; delayed continuations are advanced by Tick().
class BlueprintLuaRuntime {
public:
    static BlueprintLuaRuntime& Get();

    // The LuaVM used by lua.call nodes (set by BlueprintModule / tests).
    void SetActiveVM(LuaVM* vm) { m_activeVm = vm; }
    LuaVM* ActiveVM() const { return m_activeVm; }

    // Blueprint -> Lua. Calls `functionName` defined in `scriptPath` with converted arguments.
    bool CallLuaFunction(LuaVM& vm, const std::string& scriptPath, const std::string& functionName,
                         const std::vector<BlueprintValue>& args,
                         std::vector<BlueprintValue>& outResults, std::string* outError = nullptr);

    using VariableOverrides = std::vector<std::pair<std::string, BlueprintValue>>;
    // Lua -> blueprint. Loads `path` (.gebp), applies variable overrides (coerced to the
    // declared variable types), starts the flow and keeps delayed runs alive for Tick().
    bool RunBlueprint(LuaVM* vm, const std::string& path, const VariableOverrides& overrides = {},
                      std::string* outError = nullptr);

    // Advances delayed blueprint flows started via RunBlueprint.
    void Tick(float dt);
    int ActiveRunCount() const { return static_cast<int>(m_runs.size()); }
    void StopAll();
    // Drops cached Lua module environments (next CallLua re-reads script files).
    void ClearLuaModuleCache(LuaVM& vm);
    // Clears the pointers when the owning LuaVM is going away.
    void Shutdown();

    // Diagnostics / tests: print output captured from the most recent RunBlueprint/Tick calls.
    const std::vector<std::string>& LastPrintLog() const { return m_printLog; }
    void ClearPrintLog() { m_printLog.clear(); }

private:
    BlueprintLuaRuntime() = default;

    struct Run {
        BlueprintGraph graph;
        BlueprintVM vm;
        size_t printedLogs = 0;
    };

    LuaVM* m_activeVm = nullptr;
    std::vector<std::unique_ptr<Run>> m_runs;
    std::vector<std::string> m_printLog;
};

// Registers blueprint -> Lua bindings (ge.run_blueprint) on `vm` and publishes API metadata to
// LuaApiRegistry (single source of truth for docs/autocomplete/AI). Idempotent.
void RegisterBlueprintLuaBindings(LuaVM& vm);

} // namespace ge
