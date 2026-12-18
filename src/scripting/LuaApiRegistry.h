#pragma once

#include "nlohmann/json.hpp"

#include <string>
#include <vector>

namespace ge {

// Metadata for one documented Lua API function (single source of truth for docs,
// editor autocompletion and AI context).
struct LuaApiFunction {
    std::string name;        // e.g. "ge.log" or "Node:set_position"
    std::string category;    // "core" | "scene" | "node" | "input" | "audio" | "time"
    std::string signature;   // e.g. "ge.log(msg)"
    std::string description;
    std::vector<std::string> params;
    std::string returns;
    std::string apiVersion = "1.0";
    bool deprecated = false;
    std::string deprecation;
};

// Enumerable registry of all Lua API functions exposed by the engine.
class LuaApiRegistry {
public:
    static LuaApiRegistry& Get();

    void Add(LuaApiFunction function);
    void Clear();

    const std::vector<LuaApiFunction>& All() const { return m_functions; }
    std::vector<const LuaApiFunction*> ByCategory(const std::string& category) const;
    std::vector<const LuaApiFunction*> Search(const std::string& query) const;
    const LuaApiFunction* Find(const std::string& name) const;

    // JSON export consumed by scripts/gen_lua_docs.py and the AI context builder.
    nlohmann::json ToJson() const;

    // Semantic version string of the Lua API surface.
    std::string ApiVersion() const { return "1.0"; }

private:
    LuaApiRegistry() = default;
    std::vector<LuaApiFunction> m_functions;
};

} // namespace ge
