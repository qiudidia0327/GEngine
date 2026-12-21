#include "scene/Prefab.h"

#include "components/ComponentRegistry.h"
#include "log/Logger.h"
#include "platform/FileSystem.h"
#include "platform/Paths.h"
#include "scene/SceneSerializer.h"

#include <map>
#include <vector>

namespace ge {

using json = nlohmann::json;

namespace {

std::string ResolvePrefabFile(const std::string& path) {
    if (fs::Exists(path)) return fs::Normalize(path);
    return fs::JoinPath(paths::ProjectRoot(), path);
}

void GenerateFreshUids(Node& node) {
    node.SetId(Uid::Generate());
    for (auto& child : node.ChildrenMutable()) {
        if (child) GenerateFreshUids(*child);
    }
}

void CollectIndexPaths(const Node& node, const std::string& path,
                       std::map<std::string, const Node*>& out) {
    out[path] = &node;
    for (size_t i = 0; i < node.Children().size(); ++i) {
        const Node* child = node.ChildAt(i);
        if (!child) continue;
        const std::string childPath =
            path.empty() ? std::to_string(i) : path + "/" + std::to_string(i);
        CollectIndexPaths(*child, childPath, out);
    }
}

void CollectIndexPathsMutable(Node& node, const std::string& path,
                              std::map<std::string, Node*>& out) {
    out[path] = &node;
    for (size_t i = 0; i < node.ChildrenMutable().size(); ++i) {
        Node* child = node.ChildrenMutable()[i].get();
        if (!child) continue;
        const std::string childPath =
            path.empty() ? std::to_string(i) : path + "/" + std::to_string(i);
        CollectIndexPathsMutable(*child, childPath, out);
    }
}

// Node JSON without identity/children/prefab link (used for template/instance comparison).
json ComparableJson(const Node& node) {
    json j = SceneSerializer::NodeToJson(node);
    j.erase("uid");
    j.erase("children");
    j.erase("prefab");
    j.erase("prefab_base");
    return j;
}

// Index-path -> comparable node JSON map, stored on instance roots as their baseline snapshot.
json BuildComparableMap(const Node& root) {
    std::map<std::string, const Node*> nodes;
    CollectIndexPaths(root, "", nodes);
    json map = json::object();
    for (const auto& kv : nodes) {
        if (kv.second != nullptr) map[kv.first] = ComparableJson(*kv.second);
    }
    return map;
}

json ParseComparableMap(const std::string& text) {
    if (text.empty()) return json();
    json parsed = json::parse(text, nullptr, false);
    if (parsed.is_discarded() || !parsed.is_object()) return json();
    return parsed;
}

Vec3 Vec3FromJson(const json& j, const Vec3& fallback) {
    if (!j.is_array() || j.size() < 3) return fallback;
    Vec3 v = fallback;
    if (j[0].is_number()) v.x = j[0].get<float>();
    if (j[1].is_number()) v.y = j[1].get<float>();
    if (j[2].is_number()) v.z = j[2].get<float>();
    return v;
}

Transform TransformFromJson(const json& tj, const Transform& fallback) {
    Transform t = fallback;
    if (!tj.is_object()) return t;
    if (tj.contains("position")) t.position = Vec3FromJson(tj["position"], t.position);
    if (tj.contains("rotation")) t.rotationEuler = Vec3FromJson(tj["rotation"], t.rotationEuler);
    if (tj.contains("scale")) t.scale = Vec3FromJson(tj["scale"], t.scale);
    return t;
}

// Applies an override object (subset of node fields) to a node.
void ApplyOverrideFields(Node& node, const json& fields) {
    if (!fields.is_object()) return;
    if (fields.contains("name") && fields["name"].is_string()) {
        node.SetName(fields["name"].get<std::string>());
    }
    if (fields.contains("kind") && fields["kind"].is_string()) {
        node.SetKind(fields["kind"].get<std::string>());
    }
    if (fields.contains("active") && fields["active"].is_boolean()) {
        node.SetActive(fields["active"].get<bool>());
    }
    if (fields.contains("script") && fields["script"].is_string()) {
        node.SetScriptPath(fields["script"].get<std::string>());
    }
    if (fields.contains("transform") && fields["transform"].is_object()) {
        node.SetLocalTransform(TransformFromJson(fields["transform"], node.LocalTransform()));
    }
    if (fields.contains("components") && fields["components"].is_array()) {
        while (!node.Components().empty()) node.RemoveComponent(node.Components().back().get());
        for (const auto& cj : fields["components"]) {
            if (auto comp = ComponentRegistry::Get().FromJson(cj)) {
                node.AddComponent(std::move(comp));
            }
        }
    }
}

} // namespace

std::map<int, Prefab::MigrationFn>& PrefabMigrations() {
    static std::map<int, Prefab::MigrationFn> migrations;
    return migrations;
}

void Prefab::RegisterMigration(int fromVersion, MigrationFn fn) {
    PrefabMigrations()[fromVersion] = std::move(fn);
}

void Prefab::ClearMigrations() { PrefabMigrations().clear(); }

std::string Prefab::SaveToString(const Node& root, const std::string& prefabName) {
    json doc;
    doc["format_version"] = kLatestFormatVersion;
    doc["name"] = prefabName.empty() ? root.Name() : prefabName;
    json rootJson = SceneSerializer::NodeToJson(root);
    rootJson.erase("prefab");      // templates never store an instance link on their root
    rootJson.erase("prefab_base"); // ...nor an instance override baseline
    doc["root"] = std::move(rootJson);
    return doc.dump(2);
}

bool Prefab::SaveToFile(const Node& root, const std::string& path, ErrorCode* outError) {
    const std::string text = SaveToString(root);
    if (!fs::WriteTextFile(path, text)) {
        GE_ERRORF("prefab", ErrorCode::FileWriteFailed, "Failed to write prefab '%s'", path.c_str());
        if (outError != nullptr) *outError = ErrorCode::FileWriteFailed;
        return false;
    }
    if (outError != nullptr) *outError = ErrorCode::Ok;
    GE_INFOF("prefab", ErrorCode::Ok, "Saved prefab '%s' (%llu bytes)", path.c_str(),
             static_cast<unsigned long long>(text.size()));
    return true;
}

bool Prefab::LoadFromString(std::unique_ptr<Node>& outRoot, const std::string& jsonText,
                            std::string* outName, ErrorCode* outError) {
    json doc = json::parse(jsonText, nullptr, false);
    if (doc.is_discarded() || !doc.is_object()) {
        GE_ERROR("prefab", ErrorCode::PrefabParseFailed, "Prefab JSON parse failed");
        if (outError != nullptr) *outError = ErrorCode::PrefabParseFailed;
        return false;
    }
    int formatVersion = 1;
    if (doc.contains("format_version") && doc["format_version"].is_number_integer()) {
        formatVersion = doc["format_version"].get<int>();
    } else {
        GE_WARN("prefab", ErrorCode::PrefabFormatVersionUnsupported,
                "Prefab JSON lacks format_version; assuming legacy version 1");
    }
    if (formatVersion > kLatestFormatVersion) {
        GE_ERRORF("prefab", ErrorCode::PrefabFormatVersionUnsupported,
                  "Prefab format_version %d is newer than supported version %d; upgrade the engine",
                  formatVersion, kLatestFormatVersion);
        if (outError != nullptr) *outError = ErrorCode::PrefabFormatVersionUnsupported;
        return false;
    }
    if (formatVersion < kLatestFormatVersion) {
        auto& migrations = PrefabMigrations();
        for (int v = formatVersion; v < kLatestFormatVersion; ++v) {
            auto it = migrations.find(v);
            if (it == migrations.end() || !it->second(doc)) {
                GE_ERRORF("prefab", ErrorCode::PrefabParseFailed,
                          "No working prefab migration from format_version %d to %d", v, v + 1);
                if (outError != nullptr) *outError = ErrorCode::PrefabParseFailed;
                return false;
            }
            GE_INFOF("prefab", ErrorCode::Ok, "Migrating prefab format_version %d -> %d", v, v + 1);
            doc["format_version"] = v + 1;
        }
    }
    if (!doc.contains("root") || !doc["root"].is_object()) {
        GE_ERROR("prefab", ErrorCode::PrefabParseFailed, "Prefab JSON has no root node");
        if (outError != nullptr) *outError = ErrorCode::PrefabParseFailed;
        return false;
    }
    std::unique_ptr<Node> root;
    try {
        root = SceneSerializer::NodeFromJson(doc["root"]);
    } catch (const std::exception& e) {
        GE_ERRORF("prefab", ErrorCode::PrefabParseFailed,
                  "Prefab JSON contains a field with the wrong type: %s", e.what());
        if (outError != nullptr) *outError = ErrorCode::PrefabParseFailed;
        return false;
    }
    if (!root) {
        GE_ERROR("prefab", ErrorCode::PrefabParseFailed, "Prefab root node is invalid");
        if (outError != nullptr) *outError = ErrorCode::PrefabParseFailed;
        return false;
    }
    if (outName != nullptr) {
        *outName = (doc.contains("name") && doc["name"].is_string()) ? doc["name"].get<std::string>()
                                                                     : root->Name();
    }
    outRoot = std::move(root);
    if (outError != nullptr) *outError = ErrorCode::Ok;
    return true;
}

bool Prefab::LoadFromFile(std::unique_ptr<Node>& outRoot, const std::string& path,
                          std::string* outName, ErrorCode* outError) {
    const std::string resolved = ResolvePrefabFile(path);
    std::string text;
    if (!fs::Exists(resolved) || !fs::ReadTextFile(resolved, text)) {
        GE_ERRORF("prefab", ErrorCode::PrefabNotFound, "Prefab file not found: '%s'", path.c_str());
        if (outError != nullptr) *outError = ErrorCode::PrefabNotFound;
        return false;
    }
    return LoadFromString(outRoot, text, outName, outError);
}

Node* Prefab::Instantiate(Scene& scene, const std::string& path, Node* parent,
                          const std::string& nameOverride, ErrorCode* outError) {
    std::unique_ptr<Node> root;
    if (!LoadFromFile(root, path, nullptr, outError)) return nullptr;
    const std::string baseJson = BuildComparableMap(*root).dump();
    GenerateFreshUids(*root);
    if (!nameOverride.empty()) root->SetName(nameOverride);
    root->SetPrefabPath(fs::Normalize(path));
    root->SetPrefabBaseJson(baseJson);
    Node* target = parent != nullptr ? parent : scene.Root();
    Node* instance = scene.AddNode(std::move(root), target);
    if (instance != nullptr) {
        instance->MarkWorldDirtyRecursive();
        GE_INFOF("prefab", ErrorCode::Ok, "Instantiated prefab '%s' as '%s'", path.c_str(),
                 instance->Name().c_str());
    }
    if (outError != nullptr) *outError = instance != nullptr ? ErrorCode::Ok : ErrorCode::PrefabParseFailed;
    return instance;
}

bool Prefab::IsInstance(const Node* node) {
    return node != nullptr && !node->PrefabPath().empty();
}

bool Prefab::SyncInstance(Node* instanceRoot, ErrorCode* outError) {
    if (instanceRoot == nullptr || instanceRoot->PrefabPath().empty()) {
        if (outError != nullptr) *outError = ErrorCode::PrefabNotFound;
        GE_WARN("prefab", ErrorCode::PrefabNotFound, "SyncInstance called on a non-prefab node");
        return false;
    }
    const std::string path = instanceRoot->PrefabPath();
    std::unique_ptr<Node> templateRoot;
    if (!LoadFromFile(templateRoot, path, nullptr, outError)) return false;

    // 1. Record per-instance overrides by comparing the current subtree against the baseline
    //    template snapshot captured at the last instantiate/sync (matched by child index
    //    paths). Differences from the baseline are user overrides; differences between the new
    //    template and the baseline are template updates that must apply.
    std::map<std::string, const Node*> instanceNodes;
    CollectIndexPaths(*instanceRoot, "", instanceNodes);
    json baseline = ParseComparableMap(instanceRoot->PrefabBaseJson());
    if (!baseline.is_object()) baseline = BuildComparableMap(*templateRoot);

    std::map<std::string, json> overrides;
    for (const auto& kv : instanceNodes) {
        if (!baseline.contains(kv.first) || !baseline[kv.first].is_object()) continue;
        const json instJson = ComparableJson(*kv.second);
        const json& baseJson = baseline[kv.first];
        if (instJson == baseJson) continue;
        json diff = json::object();
        for (const char* field : {"name", "kind", "active", "transform", "script", "components"}) {
            const json instValue = instJson.contains(field) ? instJson[field] : json(nullptr);
            const json baseValue = baseJson.contains(field) ? baseJson[field] : json(nullptr);
            if (instValue != baseValue) {
                diff[field] = instJson.contains(field) ? instJson[field] : json(nullptr);
            }
        }
        if (!diff.empty()) overrides[kv.first] = std::move(diff);
    }

    // 2. Prepare the new tree from the updated template with fresh Uids and re-apply overrides.
    //    The new template becomes the next baseline for override detection.
    const std::string newBaseline = BuildComparableMap(*templateRoot).dump();
    GenerateFreshUids(*templateRoot);
    std::map<std::string, Node*> newNodes;
    CollectIndexPathsMutable(*templateRoot, "", newNodes);
    for (const auto& kv : overrides) {
        auto it = newNodes.find(kv.first);
        if (it != newNodes.end() && it->second != nullptr) {
            ApplyOverrideFields(*it->second, kv.second);
        }
    }
    templateRoot->SetPrefabPath(fs::Normalize(path));
    templateRoot->SetPrefabBaseJson(newBaseline);

    // 3. Apply into the existing instance root (keeps pointer and Uid).
    json newJson = SceneSerializer::NodeToJson(*templateRoot);
    newJson["uid"] = instanceRoot->Id().ToString();
    if (!ApplyNodeJsonToExisting(*instanceRoot, newJson)) {
        if (outError != nullptr) *outError = ErrorCode::PrefabParseFailed;
        return false;
    }
    if (outError != nullptr) *outError = ErrorCode::Ok;
    GE_INFOF("prefab", ErrorCode::Ok, "Synced prefab instance '%s' from '%s' (%d override(s))",
             instanceRoot->Name().c_str(), path.c_str(), static_cast<int>(overrides.size()));
    return true;
}

bool Prefab::DisconnectInstance(Node* instanceRoot) {
    if (instanceRoot == nullptr || instanceRoot->PrefabPath().empty()) return false;
    instanceRoot->SetPrefabPath(std::string());
    GE_INFOF("prefab", ErrorCode::Ok, "Disconnected prefab instance '%s'",
             instanceRoot->Name().c_str());
    return true;
}

bool Prefab::ApplyNodeJsonToExisting(Node& target, const nlohmann::json& nodeJson) {
    if (!nodeJson.is_object()) return false;
    auto strOr = [&nodeJson](const char* key, const std::string& def) {
        return (nodeJson.contains(key) && nodeJson[key].is_string())
                   ? nodeJson[key].get<std::string>()
                   : def;
    };
    target.SetName(strOr("name", target.Name()));
    target.SetKind(strOr("kind", target.Kind()));
    target.SetActive((nodeJson.contains("active") && nodeJson["active"].is_boolean())
                         ? nodeJson["active"].get<bool>()
                         : true);
    target.SetScriptPath(strOr("script", std::string()));
    target.SetPrefabPath(strOr("prefab", std::string()));
    target.SetPrefabBaseJson(strOr("prefab_base", std::string()));
    Transform t;
    if (nodeJson.contains("transform")) {
        t = TransformFromJson(nodeJson["transform"], t);
    }
    target.SetLocalTransform(t);

    while (!target.Components().empty()) {
        target.RemoveComponent(target.Components().back().get());
    }
    if (nodeJson.contains("components") && nodeJson["components"].is_array()) {
        for (const auto& cj : nodeJson["components"]) {
            if (auto comp = ComponentRegistry::Get().FromJson(cj)) {
                target.AddComponent(std::move(comp));
            }
        }
    }
    // Rebuild children (root Uid preserved by the caller; children carry JSON Uids).
    target.ChildrenMutable().clear();
    if (nodeJson.contains("children") && nodeJson["children"].is_array()) {
        for (const auto& cj : nodeJson["children"]) {
            if (auto child = SceneSerializer::NodeFromJson(cj)) {
                target.AddChild(std::move(child));
            }
        }
    }
    target.MarkWorldDirtyRecursive();
    return true;
}

} // namespace ge
