#include "scripting/LuaApiRegistry.h"

#include <algorithm>
#include <cctype>

namespace ge {

namespace {
std::string ToLower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}
} // namespace

LuaApiRegistry& LuaApiRegistry::Get() {
    static LuaApiRegistry instance;
    return instance;
}

void LuaApiRegistry::Add(LuaApiFunction function) {
    for (auto& existing : m_functions) {
        if (existing.name == function.name) {
            existing = std::move(function);
            return;
        }
    }
    m_functions.push_back(std::move(function));
}

void LuaApiRegistry::Clear() { m_functions.clear(); }

std::vector<const LuaApiFunction*> LuaApiRegistry::ByCategory(const std::string& category) const {
    std::vector<const LuaApiFunction*> out;
    for (const auto& fn : m_functions) {
        if (fn.category == category) out.push_back(&fn);
    }
    return out;
}

std::vector<const LuaApiFunction*> LuaApiRegistry::Search(const std::string& query) const {
    const std::string q = ToLower(query);
    std::vector<const LuaApiFunction*> out;
    if (q.empty()) {
        for (const auto& fn : m_functions) out.push_back(&fn);
        return out;
    }
    for (const auto& fn : m_functions) {
        if (ToLower(fn.name).find(q) != std::string::npos ||
            ToLower(fn.description).find(q) != std::string::npos ||
            ToLower(fn.category).find(q) != std::string::npos) {
            out.push_back(&fn);
        }
    }
    return out;
}

const LuaApiFunction* LuaApiRegistry::Find(const std::string& name) const {
    for (const auto& fn : m_functions) {
        if (fn.name == name) return &fn;
    }
    return nullptr;
}

nlohmann::json LuaApiRegistry::ToJson() const {
    nlohmann::json doc;
    doc["api_version"] = ApiVersion();
    nlohmann::json categories = nlohmann::json::object();
    for (const auto& fn : m_functions) {
        nlohmann::json entry;
        entry["name"] = fn.name;
        entry["signature"] = fn.signature;
        entry["description"] = fn.description;
        entry["params"] = fn.params;
        entry["returns"] = fn.returns;
        entry["api_version"] = fn.apiVersion;
        entry["deprecated"] = fn.deprecated;
        if (!fn.deprecation.empty()) entry["deprecation"] = fn.deprecation;
        categories[fn.category].push_back(entry);
    }
    doc["categories"] = categories;
    return doc;
}

} // namespace ge
