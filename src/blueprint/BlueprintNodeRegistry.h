#pragma once

#include "blueprint/BlueprintGraph.h"

#include "nlohmann/json.hpp"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace ge {

class BlueprintVM;
class BlueprintExecContext;

struct BlueprintPinTemplate {
    std::string name;
    PinType type = PinType::Float;
    BlueprintValue defaultValue;
};

// Definition + execution handlers of a blueprint node type.
struct BlueprintNodeDef {
    std::string type;     // e.g. "flow.branch"
    std::string category; // "flow" | "debug" | "variable" | "math" | "logic" | "const" | "scene" | "script"
    std::string title;    // human readable title
    std::string description;
    bool hasExecInput = false;
    std::vector<BlueprintPinTemplate> inputs;
    std::vector<BlueprintPinTemplate> outputs;
    std::string apiVersion = "1.0";
    bool deprecated = false;
    std::string deprecation;

    // Impure (exec) nodes: called when the execution flow reaches the node.
    std::function<void(BlueprintExecContext&, BlueprintNode&)> exec;
    // Pure nodes: called to evaluate an output pin lazily.
    std::function<BlueprintValue(BlueprintExecContext&, BlueprintNode&, const std::string& outputPin)> eval;

    bool IsPure() const { return !static_cast<bool>(exec); }
};

// Registry of all blueprint node types (single source of truth for the VM, editor palette,
// docs and AI context).
class BlueprintNodeRegistry {
public:
    static BlueprintNodeRegistry& Get();

    void Register(BlueprintNodeDef def);
    bool Has(const std::string& type) const;
    const BlueprintNodeDef* Find(const std::string& type) const;
    const std::vector<BlueprintNodeDef>& All() const { return m_defs; }
    void Clear();

    // Creates a node instance with pins generated from the registered templates.
    BlueprintNode MakeNode(const std::string& type, float x = 0.0f, float y = 0.0f) const;

    nlohmann::json ToJson() const;

private:
    BlueprintNodeRegistry() = default;
    std::vector<BlueprintNodeDef> m_defs;
    bool m_builtinsRegistered = false;
};

// Registers all built-in blueprint node types (idempotent).
void RegisterBuiltinBlueprintNodes(BlueprintNodeRegistry& registry);

} // namespace ge
