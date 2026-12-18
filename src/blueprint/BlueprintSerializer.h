#pragma once

#include "blueprint/BlueprintGraph.h"
#include "core/ErrorCode.h"

#include "nlohmann/json.hpp"

#include <functional>
#include <map>
#include <string>

namespace ge {

// JSON serialization for .gebp blueprint files (format_version + migration chain).
class BlueprintSerializer {
public:
    static constexpr int kLatestFormatVersion = 1;

    static bool SaveToFile(const BlueprintGraph& graph, const std::string& path,
                           ErrorCode* outError = nullptr);
    static std::string SaveToString(const BlueprintGraph& graph);
    static bool LoadFromFile(BlueprintGraph& graph, const std::string& path,
                             ErrorCode* outError = nullptr);
    static bool LoadFromString(BlueprintGraph& graph, const std::string& jsonText,
                               ErrorCode* outError = nullptr);

    static nlohmann::json ValueToJson(const BlueprintValue& value);
    static BlueprintValue ValueFromJson(const nlohmann::json& json);

    // ---- format_version migration chain (vN -> vN+1) ----
    using MigrationFn = std::function<bool(nlohmann::json&)>;
    static void RegisterMigration(int fromVersion, MigrationFn fn);
    static void ClearMigrations();

private:
    static std::map<int, MigrationFn>& Migrations();
};

} // namespace ge
