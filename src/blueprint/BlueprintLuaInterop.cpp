#include "blueprint/BlueprintLuaInterop.h"

#include "blueprint/BlueprintSerializer.h"
#include "core/ErrorCode.h"
#include "log/Logger.h"
#include "platform/FileSystem.h"
#include "platform/Paths.h"
#include "scripting/LuaApiRegistry.h"
#include "scripting/LuaVMInternal.h"

extern "C" {
#include "lua.h"
#include "lauxlib.h"
}

#include <algorithm>
#include <map>

namespace ge {

namespace {

std::string ResolveScriptFile(const std::string& path) {
    if (fs::Exists(path)) return fs::Normalize(path);
    const std::string byProject = fs::JoinPath(paths::ProjectRoot(), path);
    if (fs::Exists(byProject)) return fs::Normalize(byProject);
    return fs::Normalize(byProject);
}

std::string ResolveBlueprintFile(const std::string& path) {
    if (fs::Exists(path)) return fs::Normalize(path);
    return fs::JoinPath(paths::ProjectRoot(), path);
}

std::string LuaStackToString(lua_State* L, int index) {
    size_t len = 0;
    const char* s = luaL_tolstring(L, index, &len);
    std::string out = s != nullptr ? std::string(s, len) : std::string();
    lua_pop(L, 1); // luaL_tolstring pushes the string
    return out;
}

bool ReadNumberField(lua_State* L, int tableIndex, const char* key, double& out) {
    lua_getfield(L, tableIndex, key);
    const bool ok = lua_type(L, -1) == LUA_TNUMBER;
    if (ok) out = static_cast<double>(lua_tonumber(L, -1));
    lua_pop(L, 1);
    return ok;
}

bool ReadNumberIndex(lua_State* L, int tableIndex, lua_Integer key, double& out) {
    lua_rawgeti(L, tableIndex, key);
    const bool ok = lua_type(L, -1) == LUA_TNUMBER;
    if (ok) out = static_cast<double>(lua_tonumber(L, -1));
    lua_pop(L, 1);
    return ok;
}

} // namespace

// ---------------------------------------------------------------------------
// Type conversion
// ---------------------------------------------------------------------------
void PushBlueprintValue(lua_State* L, const BlueprintValue& value) {
    switch (value.type) {
        case PinType::Bool:
            lua_pushboolean(L, value.boolValue ? 1 : 0);
            break;
        case PinType::Int:
            lua_pushinteger(L, static_cast<lua_Integer>(value.intValue));
            break;
        case PinType::Float:
            lua_pushnumber(L, static_cast<lua_Number>(value.floatValue));
            break;
        case PinType::String:
            lua_pushlstring(L, value.stringValue.data(), value.stringValue.size());
            break;
        case PinType::Vec2:
            lua_createtable(L, 0, 2);
            lua_pushnumber(L, static_cast<lua_Number>(value.vec2Value.x));
            lua_setfield(L, -2, "x");
            lua_pushnumber(L, static_cast<lua_Number>(value.vec2Value.y));
            lua_setfield(L, -2, "y");
            break;
        case PinType::Vec3:
            lua_createtable(L, 0, 3);
            lua_pushnumber(L, static_cast<lua_Number>(value.vec3Value.x));
            lua_setfield(L, -2, "x");
            lua_pushnumber(L, static_cast<lua_Number>(value.vec3Value.y));
            lua_setfield(L, -2, "y");
            lua_pushnumber(L, static_cast<lua_Number>(value.vec3Value.z));
            lua_setfield(L, -2, "z");
            break;
        default:
            lua_pushnil(L);
            break;
    }
}

BlueprintValue ReadLuaValue(lua_State* L, int index, PinType preferred) {
    const int top = lua_gettop(L);
    if (index < 0) index = top + index + 1;
    BlueprintValue out = BlueprintValue::Float(0.0);
    if (index < 1 || index > top) {
        out = BlueprintValue::Float(0.0);
    } else {
        switch (lua_type(L, index)) {
            case LUA_TBOOLEAN:
                out = BlueprintValue::Bool(lua_toboolean(L, index) != 0);
                break;
            case LUA_TNUMBER:
                if (lua_isinteger(L, index)) {
                    out = BlueprintValue::Int(static_cast<int64_t>(lua_tointeger(L, index)));
                } else {
                    out = BlueprintValue::Float(static_cast<double>(lua_tonumber(L, index)));
                }
                break;
            case LUA_TSTRING: {
                size_t len = 0;
                const char* s = lua_tolstring(L, index, &len);
                out = BlueprintValue::String(s != nullptr ? std::string(s, len) : std::string());
                break;
            }
            case LUA_TTABLE: {
                double x = 0.0, y = 0.0, z = 0.0;
                const bool namedXY = ReadNumberField(L, index, "x", x) &&
                                     ReadNumberField(L, index, "y", y);
                const bool namedZ = namedXY && ReadNumberField(L, index, "z", z);
                if (namedXY) {
                    out = namedZ ? BlueprintValue::Vec3Value(
                                       {static_cast<float>(x), static_cast<float>(y),
                                        static_cast<float>(z)})
                                 : BlueprintValue::Vec2Value(
                                       {static_cast<float>(x), static_cast<float>(y)});
                } else {
                    double ax = 0.0, ay = 0.0, az = 0.0;
                    const bool arrXY = ReadNumberIndex(L, index, 1, ax) &&
                                       ReadNumberIndex(L, index, 2, ay);
                    const bool arrZ = arrXY && ReadNumberIndex(L, index, 3, az);
                    if (arrXY) {
                        out = arrZ ? BlueprintValue::Vec3Value(
                                         {static_cast<float>(ax), static_cast<float>(ay),
                                          static_cast<float>(az)})
                                   : BlueprintValue::Vec2Value(
                                         {static_cast<float>(ax), static_cast<float>(ay)});
                    } else {
                        out = BlueprintValue::String(LuaStackToString(L, index));
                    }
                }
                break;
            }
            case LUA_TNIL:
            case LUA_TNONE:
                out = BlueprintValue::Float(0.0);
                break;
            default:
                out = BlueprintValue::String(LuaStackToString(L, index));
                break;
        }
    }
    lua_settop(L, top); // defensive: keep the stack balanced
    if (preferred == PinType::Vec2 && out.type == PinType::Vec3) {
        // CoerceValue does not project Vec3 -> Vec2, so project the x/y components here.
        out = BlueprintValue::Vec2Value({out.vec3Value.x, out.vec3Value.y});
    } else if (preferred == PinType::Vec3 && out.type == PinType::Vec2) {
        out = BlueprintValue::Vec3Value({out.vec2Value.x, out.vec2Value.y, 0.0f});
    } else if (preferred != PinType::Any && preferred != PinType::Exec) {
        out = CoerceValue(out, preferred);
    }
    return out;
}

// ---------------------------------------------------------------------------
// BlueprintLuaRuntime
// ---------------------------------------------------------------------------
BlueprintLuaRuntime& BlueprintLuaRuntime::Get() {
    static BlueprintLuaRuntime instance;
    return instance;
}

bool BlueprintLuaRuntime::CallLuaFunction(LuaVM& vm, const std::string& scriptPath,
                                          const std::string& functionName,
                                          const std::vector<BlueprintValue>& args,
                                          std::vector<BlueprintValue>& outResults,
                                          std::string* outError) {
    outResults.clear();
    auto fail = [&](const std::string& message) {
        if (outError != nullptr) *outError = message;
        GE_WARNF("interop", ErrorCode::ScriptRuntimeError, "%s", message.c_str());
        return false;
    };
    if (!vm.IsInitialized() || vm.LuaState() == nullptr) {
        return fail("lua.call: LuaVM is not initialized");
    }
    if (scriptPath.empty()) return fail("lua.call: script path is empty");
    if (functionName.empty()) return fail("lua.call: function name is empty");

    const std::string abs = ResolveScriptFile(scriptPath);
    if (!fs::Exists(abs)) return fail("lua.call: script file not found: '" + scriptPath + "'");

    lua_State* L = vm.LuaState();
    const int startTop = lua_gettop(L);

    // Module environments are cached inside the Lua registry so their lifetime is bound to the
    // Lua state (closing the state GCs them safely).
    luaL_getsubtable(L, LUA_REGISTRYINDEX, "ge_bp_lua_modules");
    const int modsIdx = lua_gettop(L);
    const std::string key = fs::Normalize(scriptPath);
    lua_getfield(L, modsIdx, key.c_str());
    int envIdx = -1;
    if (lua_istable(L, -1)) {
        envIdx = lua_gettop(L);
    } else {
        lua_pop(L, 1);
        // New environment with __index = globals (scripts see `ge` and standard libs).
        lua_newtable(L);
        lua_newtable(L);
        lua_pushglobaltable(L);
        lua_setfield(L, -2, "__index");
        lua_setmetatable(L, -2);
        envIdx = lua_gettop(L);

        std::string content;
        if (!fs::ReadTextFile(abs, content)) {
            lua_settop(L, startTop);
            return fail("lua.call: failed to read script '" + scriptPath + "'");
        }
        const std::string chunkName = "@" + fs::Normalize(scriptPath);
        if (luaL_loadbufferx(L, content.data(), content.size(), chunkName.c_str(), "t") !=
            LUA_OK) {
            const char* msg = lua_tostring(L, -1);
            const std::string err = msg != nullptr ? msg : "syntax error";
            lua_settop(L, startTop);
            return fail("lua.call: compile failed in '" + scriptPath + "': " + err);
        }
        lua_pushvalue(L, envIdx);
        lua_setupvalue(L, -2, 1); // bind _ENV upvalue to the isolated environment
        if (lua_pcall(L, 0, 0, 0) != LUA_OK) {
            const char* msg = lua_tostring(L, -1);
            const std::string err = msg != nullptr ? msg : "runtime error";
            lua_settop(L, startTop);
            return fail("lua.call: error loading '" + scriptPath + "': " + err);
        }
        lua_pushvalue(L, envIdx);
        lua_setfield(L, modsIdx, key.c_str());
    }

    lua_getfield(L, envIdx, functionName.c_str());
    if (!lua_isfunction(L, -1)) {
        lua_settop(L, startTop);
        return fail("lua.call: function '" + functionName + "' not found in '" + scriptPath + "'");
    }
    const int base = lua_gettop(L) - 1; // stack: [.. env][fn]; results start at base + 1
    for (const auto& arg : args) PushBlueprintValue(L, arg);
    if (lua_pcall(L, static_cast<int>(args.size()), LUA_MULTRET, 0) != LUA_OK) {
        const char* msg = lua_tostring(L, -1);
        const std::string err = msg != nullptr ? msg : "runtime error";
        lua_settop(L, startTop);
        return fail("lua.call: calling '" + functionName + "': " + err);
    }
    const int resultCount = lua_gettop(L) - base;
    outResults.reserve(static_cast<size_t>(resultCount));
    for (int i = 0; i < resultCount; ++i) {
        outResults.push_back(ReadLuaValue(L, base + 1 + i, PinType::Any));
    }
    lua_settop(L, startTop);
    if (outError != nullptr) outError->clear();
    return true;
}

bool BlueprintLuaRuntime::RunBlueprint(LuaVM* vm, const std::string& path,
                                       const VariableOverrides& overrides, std::string* outError) {
    auto fail = [&](const std::string& message) {
        if (outError != nullptr) *outError = message;
        GE_WARNF("interop", ErrorCode::BlueprintExecFailed, "%s", message.c_str());
        return false;
    };
    if (path.empty()) return fail("ge.run_blueprint: blueprint path is empty");
    if (vm != nullptr && !vm->IsInitialized()) {
        return fail("ge.run_blueprint: LuaVM is not initialized");
    }
    const std::string resolved = ResolveBlueprintFile(path);
    if (!fs::Exists(resolved)) {
        return fail("ge.run_blueprint: blueprint file not found: '" + path + "'");
    }

    auto run = std::make_unique<Run>();
    ErrorCode err = ErrorCode::Ok;
    if (!BlueprintSerializer::LoadFromFile(run->graph, resolved, &err)) {
        return fail("ge.run_blueprint: failed to load blueprint '" + path + "'");
    }
    std::vector<std::string> issues;
    if (!run->graph.Validate(&issues)) {
        for (const auto& issue : issues) {
            GE_WARNF("interop", ErrorCode::BlueprintLinkInvalid, "ge.run_blueprint: %s", issue.c_str());
        }
    }

    std::map<std::string, BlueprintValue> overridesMap;
    for (const auto& kv : overrides) overridesMap[kv.first] = kv.second;

    run->vm.StartWithVariables(run->graph, overridesMap);
    for (const auto& line : run->vm.PrintLog()) m_printLog.push_back(line);
    run->printedLogs = run->vm.PrintLog().size();
    if (!run->vm.LastError().empty()) {
        if (outError != nullptr) *outError = run->vm.LastError();
        GE_WARNF("interop", ErrorCode::BlueprintExecFailed, "ge.run_blueprint('%s'): %s",
                 path.c_str(), run->vm.LastError().c_str());
    } else if (outError != nullptr) {
        outError->clear();
    }
    GE_INFOF("interop", ErrorCode::Ok, "Ran blueprint '%s' from Lua (%d node(s))",
             run->graph.Name().c_str(), static_cast<int>(run->graph.Nodes().size()));
    // Keep the run alive while it still has pending delays OR per-frame flow.update events.
    if (run->vm.IsRunning() &&
        (run->vm.PendingDelayCount() > 0 || run->vm.UpdateNodeCount() > 0)) {
        m_runs.push_back(std::move(run));
    }
    return true;
}

void BlueprintLuaRuntime::Tick(float dt) {
    if (dt <= 0.0f) return;
    // A lua.call node fired from vm.Update may call ge.run_blueprint(), which appends to m_runs
    // and can reallocate the vector: iterate by index over a snapshot of the starting size.
    const size_t count = m_runs.size();
    for (size_t i = 0; i < count; ++i) {
        Run* run = i < m_runs.size() ? m_runs[i].get() : nullptr;
        if (run == nullptr || !run->vm.IsRunning()) continue;
        run->vm.Update(dt);
        const auto& prints = run->vm.PrintLog();
        while (run->printedLogs < prints.size()) {
            m_printLog.push_back(prints[run->printedLogs]);
            ++run->printedLogs;
        }
    }
    m_runs.erase(
        std::remove_if(m_runs.begin(), m_runs.end(),
                       [](const std::unique_ptr<Run>& run) {
                           return !run->vm.IsRunning() ||
                                  (run->vm.PendingDelayCount() == 0 &&
                                   run->vm.UpdateNodeCount() == 0);
                       }),
        m_runs.end());
}

void BlueprintLuaRuntime::StopAll() {
    for (auto& run : m_runs) run->vm.Stop();
    m_runs.clear();
}

void BlueprintLuaRuntime::ClearLuaModuleCache(LuaVM& vm) {
    lua_State* L = vm.LuaState();
    if (L == nullptr) return;
    // Replacing the registry table drops all cached environments safely (GC handles refs).
    luaL_getsubtable(L, LUA_REGISTRYINDEX, "ge_bp_lua_modules");
    lua_pop(L, 1);
    lua_pushnil(L);
    lua_setfield(L, LUA_REGISTRYINDEX, "ge_bp_lua_modules");
}

void BlueprintLuaRuntime::Shutdown() {
    m_runs.clear();
    m_activeVm = nullptr;
}

// ---------------------------------------------------------------------------
// Lua bindings (Lua -> blueprint)
// ---------------------------------------------------------------------------
void RegisterBlueprintLuaBindings(LuaVM& vm) {
    if (!vm.IsInitialized() || vm.GetImpl() == nullptr) return;
    sol::state& L = vm.GetImpl()->lua;
    sol::table geTable = L.globals()["ge"];
    if (!geTable.valid()) geTable = L.create_named_table("ge");

    geTable.set_function(
        "run_blueprint",
        [&vm](const std::string& path, sol::optional<sol::table> variables) -> bool {
            BlueprintLuaRuntime::VariableOverrides overrides;
            if (variables) {
                lua_State* raw = vm.LuaState();
                sol::table table = *variables;
                for (auto& kv : table) {
                    sol::object key = kv.first;
                    sol::object value = kv.second;
                    if (!key.is<std::string>()) continue;
                    const std::string name = key.as<std::string>();
                    sol::stack::push(raw, value);
                    const BlueprintValue converted = ReadLuaValue(raw, -1, PinType::Any);
                    lua_pop(raw, 1);
                    overrides.emplace_back(name, converted);
                }
            }
            std::string err;
            if (!BlueprintLuaRuntime::Get().RunBlueprint(&vm, path, overrides, &err)) {
                GE_WARNF("interop", ErrorCode::BlueprintExecFailed, "ge.run_blueprint('%s'): %s",
                         path.c_str(), err.c_str());
                return false;
            }
            return true;
        });

    LuaApiFunction fn;
    fn.name = "ge.run_blueprint";
    fn.category = "blueprint";
    fn.signature = "ge.run_blueprint(path, variables?)";
    fn.description =
        "Loads and runs a .gebp blueprint flow; an optional table overrides blueprint variables "
        "before the flow starts.";
    fn.params = {"path: string", "variables?: table"};
    fn.returns = "boolean";
    fn.apiVersion = "1.0";
    LuaApiRegistry::Get().Add(fn);
}

} // namespace ge
