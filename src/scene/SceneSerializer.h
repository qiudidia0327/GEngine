#pragma once

#include "core/ErrorCode.h"
#include "scene/Node.h"
#include "scene/Scene.h"

#include "nlohmann/json.hpp"

#include <functional>
#include <map>
#include <memory>
#include <string>

namespace ge {

// JSON serialization for .gescene files (format_version + migration chain).
class SceneSerializer {
public:
    static constexpr int kLatestFormatVersion = 1;

    static bool SaveToFile(const Scene& scene, const std::string& path, ErrorCode* outError = nullptr);
    static std::string SaveToString(const Scene& scene);
    static bool LoadFromFile(Scene& scene, const std::string& path, ErrorCode* outError = nullptr);
    static bool LoadFromString(Scene& scene, const std::string& jsonText, ErrorCode* outError = nullptr);

    static nlohmann::json NodeToJson(const Node& node);
    static std::unique_ptr<Node> NodeFromJson(const nlohmann::json& j);

    // ---- format_version migration chain (vN -> vN+1) ----
    using MigrationFn = std::function<bool(nlohmann::json&)>;
    static void RegisterMigration(int fromVersion, MigrationFn fn);
    static void ClearMigrations();
    static bool Migrate(nlohmann::json& document, int fromVersion, int toVersion);

private:
    static std::map<int, MigrationFn>& Migrations();
};

} // namespace ge
