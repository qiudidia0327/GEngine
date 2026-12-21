#pragma once

// Internal header shared by LuaVM.cpp and LuaBindings.cpp (contains sol2 types).
#include "scripting/LuaVM.h"

#include "sol/sol.hpp"

#include <functional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace ge {

// Deferred Lua callback scheduled through ge.after / ge.every (ticked once per UpdateScene).
struct LuaTimer {
    uint64_t id = 0;
    double remaining = 0.0;
    double interval = 0.0;
    bool repeat = false;
    bool cancelled = false;
    bool pendingRemove = false;
    sol::function fn;
};

struct LuaVM::Impl {
    sol::state lua;
    sol::table geTable; // global "ge" table
    bool initialized = false;
    Scene* scene = nullptr;
    std::string lastError;
    // Per-node script environments keyed by node UID string.
    std::unordered_map<std::string, sol::environment> envByNode;
    std::unordered_set<std::string> startedNodes;
    double elapsed = 0.0;
    float lastDelta = 0.0f;
    // Timers (ge.after / ge.every) and optional scene-switch hook (ge.load_scene).
    std::vector<LuaTimer> timers;
    uint64_t nextTimerId = 1;
    std::function<bool(const std::string&)> sceneLoader;
};

} // namespace ge
