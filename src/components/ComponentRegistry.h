#pragma once

#include "components/Component.h"

#include "nlohmann/json.hpp"

#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace ge {

// Factory + JSON serialization registry for components (single source of truth for
// scene/prefab serialization and the editor).
class ComponentRegistry {
public:
    using Factory = std::function<std::unique_ptr<Component>()>;
    using ToJsonFn = std::function<void(const Component&, nlohmann::json&)>;
    using FromJsonFn = std::function<void(Component&, const nlohmann::json&)>;

    static ComponentRegistry& Get();

    void Register(const std::string& className, Factory factory, ToJsonFn toJson,
                  FromJsonFn fromJson);
    bool Has(const std::string& className) const;
    std::unique_ptr<Component> Create(const std::string& className) const;
    // Sorted list of registered component class names (editor add-component menu).
    std::vector<std::string> Names() const;

    // Serializes component as { "type": className, ...fields }.
    nlohmann::json ToJson(const Component& component) const;
    // Applies JSON fields onto an existing component (undo/redo of inspector edits).
    bool ApplyJson(Component& component, const nlohmann::json& json) const;
    // Creates a component from JSON; returns nullptr (with a warning) for unknown types.
    std::unique_ptr<Component> FromJson(const nlohmann::json& json) const;

    // Registers all engine built-in components (idempotent).
    void RegisterBuiltins();

private:
    ComponentRegistry() = default;

    struct Entry {
        Factory factory;
        ToJsonFn toJson;
        FromJsonFn fromJson;
    };
    std::unordered_map<std::string, Entry> m_entries;
    bool m_builtinsRegistered = false;
};

// Registers builtins once; called lazily by the registry APIs.
void EnsureBuiltinComponentsRegistered();

} // namespace ge
