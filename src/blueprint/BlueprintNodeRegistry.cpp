#include "blueprint/BlueprintNodeRegistry.h"

#include <algorithm>

namespace ge {

BlueprintNodeRegistry& BlueprintNodeRegistry::Get() {
    static BlueprintNodeRegistry instance;
    static const bool builtinsOnce = []() {
        instance.m_builtinsRegistered = true;
        RegisterBuiltinBlueprintNodes(instance);
        return true;
    }();
    (void)builtinsOnce;
    return instance;
}

void BlueprintNodeRegistry::Register(BlueprintNodeDef def) {
    for (auto& existing : m_defs) {
        if (existing.type == def.type) {
            existing = std::move(def);
            return;
        }
    }
    m_defs.push_back(std::move(def));
}

bool BlueprintNodeRegistry::Has(const std::string& type) const { return Find(type) != nullptr; }

const BlueprintNodeDef* BlueprintNodeRegistry::Find(const std::string& type) const {
    for (const auto& def : m_defs) {
        if (def.type == type) return &def;
    }
    return nullptr;
}

void BlueprintNodeRegistry::Clear() { m_defs.clear(); }

BlueprintNode BlueprintNodeRegistry::MakeNode(const std::string& type, float x, float y) const {
    BlueprintNode node;
    node.type = type;
    node.x = x;
    node.y = y;
    const BlueprintNodeDef* def = Find(type);
    if (def == nullptr) return node;
    if (def->hasExecInput) {
        BlueprintPin p;
        p.name = "exec";
        p.type = PinType::Exec;
        node.inputs.push_back(std::move(p));
    }
    for (const auto& t : def->inputs) {
        BlueprintPin p;
        p.name = t.name;
        p.type = t.type;
        p.value = t.defaultValue;
        node.inputs.push_back(std::move(p));
    }
    for (const auto& t : def->outputs) {
        BlueprintPin p;
        p.name = t.name;
        p.type = t.type;
        p.value = t.defaultValue;
        node.outputs.push_back(std::move(p));
    }
    return node;
}

nlohmann::json BlueprintNodeRegistry::ToJson() const {
    nlohmann::json doc;
    doc["api_version"] = "1.0";
    nlohmann::json categories = nlohmann::json::object();
    for (const auto& def : m_defs) {
        nlohmann::json entry;
        entry["type"] = def.type;
        entry["title"] = def.title;
        entry["description"] = def.description;
        entry["pure"] = def.IsPure();
        entry["api_version"] = def.apiVersion;
        entry["deprecated"] = def.deprecated;
        if (!def.deprecation.empty()) entry["deprecation"] = def.deprecation;
        nlohmann::json in = nlohmann::json::array();
        if (def.hasExecInput) in.push_back({{"name", "exec"}, {"type", "Exec"}});
        for (const auto& p : def.inputs) in.push_back({{"name", p.name}, {"type", PinTypeName(p.type)}});
        nlohmann::json out = nlohmann::json::array();
        for (const auto& p : def.outputs) out.push_back({{"name", p.name}, {"type", PinTypeName(p.type)}});
        entry["inputs"] = in;
        entry["outputs"] = out;
        categories[def.category].push_back(entry);
    }
    doc["categories"] = categories;
    return doc;
}

} // namespace ge
