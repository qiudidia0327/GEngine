#pragma once

#include "core/ErrorCode.h"
#include "nlohmann/json.hpp"
#include "scene/Node.h"
#include "scene/Scene.h"

#include <functional>
#include <memory>
#include <string>

namespace ge {

// Prefab system for .geprefab JSON files (format_version + template root subtree).
// Instance semantics:
//  - Instantiate(): creates a subtree with fresh Uids; the root node stores the prefab path.
//  - Overrides: any difference between an instance subtree and its template (matched by child
//    index path) is treated as a per-instance override; SyncInstance() reloads the template,
//    applies template changes and re-applies the recorded overrides.
//  - DisconnectInstance(): drops the prefab link so future syncs ignore the node.
class Prefab {
public:
    static constexpr int kLatestFormatVersion = 1;

    // ---- file serialization ----
    static std::string SaveToString(const Node& root, const std::string& prefabName = "");
    static bool SaveToFile(const Node& root, const std::string& path,
                           ErrorCode* outError = nullptr);
    static bool LoadFromString(std::unique_ptr<Node>& outRoot, const std::string& jsonText,
                               std::string* outName = nullptr, ErrorCode* outError = nullptr);
    static bool LoadFromFile(std::unique_ptr<Node>& outRoot, const std::string& path,
                             std::string* outName = nullptr, ErrorCode* outError = nullptr);

    // ---- instances ----
    // Instantiates `path` under `parent` (default: scene root) with fresh Uids. The returned
    // root node has PrefabPath() set to the normalized prefab path.
    static Node* Instantiate(Scene& scene, const std::string& path, Node* parent = nullptr,
                             const std::string& nameOverride = "",
                             ErrorCode* outError = nullptr);
    static bool IsInstance(const Node* node);
    // Reloads the prefab file, applies template changes and re-applies per-instance overrides.
    // The instance root keeps its pointer and Uid; child nodes are rebuilt (fresh Uids).
    static bool SyncInstance(Node* instanceRoot, ErrorCode* outError = nullptr);
    // Removes the prefab link (instance becomes plain scene nodes).
    static bool DisconnectInstance(Node* instanceRoot);

    // Replaces a node's fields/components/children from node JSON while keeping its Uid.
    static bool ApplyNodeJsonToExisting(Node& target, const nlohmann::json& nodeJson);

    // ---- format_version migration chain (vN -> vN+1) ----
    using MigrationFn = std::function<bool(nlohmann::json&)>;
    static void RegisterMigration(int fromVersion, MigrationFn fn);
    static void ClearMigrations();
};

} // namespace ge
