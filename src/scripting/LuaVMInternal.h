#pragma once

// Internal header shared by LuaVM.cpp and LuaBindings.cpp (contains sol2 types).
#include "scripting/LuaVM.h"

#include "sol/sol.hpp"

#include <string>
#include <unordered_map>
#include <unordered_set>

namespace ge {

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
};

} // namespace ge
