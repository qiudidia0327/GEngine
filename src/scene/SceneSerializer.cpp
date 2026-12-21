#include "scene/SceneSerializer.h"

#include "components/ComponentRegistry.h"
#include "log/Logger.h"
#include "platform/FileSystem.h"

#include <vector>

namespace ge {

using json = nlohmann::json;

namespace {

json Vec3ToJson(const Vec3& v) { return json::array({v.x, v.y, v.z}); }

Vec3 Vec3FromJson(const json& j, const Vec3& fallback) {
    if (!j.is_array() || j.size() < 3) return fallback;
    Vec3 v = fallback;
    if (j[0].is_number()) v.x = j[0].get<float>();
    if (j[1].is_number()) v.y = j[1].get<float>();
    if (j[2].is_number()) v.z = j[2].get<float>();
    return v;
}

} // namespace

std::map<int, SceneSerializer::MigrationFn>& SceneSerializer::Migrations() {
    static std::map<int, MigrationFn> migrations;
    return migrations;
}

void SceneSerializer::RegisterMigration(int fromVersion, MigrationFn fn) {
    Migrations()[fromVersion] = std::move(fn);
}

void SceneSerializer::ClearMigrations() { Migrations().clear(); }

bool SceneSerializer::Migrate(json& document, int fromVersion, int toVersion) {
    if (fromVersion > toVersion) return false;
    auto& migrations = Migrations();
    for (int v = fromVersion; v < toVersion; ++v) {
        auto it = migrations.find(v);
        if (it == migrations.end() || !it->second) {
            GE_ERRORF("scene", ErrorCode::SceneMigrateFailed,
                      "No migration registered from format_version %d to %d", v, v + 1);
            return false;
        }
        GE_INFOF("scene", ErrorCode::Ok, "Migrating scene format_version %d -> %d", v, v + 1);
        if (!it->second(document)) {
            GE_ERRORF("scene", ErrorCode::SceneMigrateFailed,
                      "Migration from format_version %d to %d failed", v, v + 1);
            return false;
        }
        document["format_version"] = v + 1;
    }
    return true;
}

json SceneSerializer::NodeToJson(const Node& node) {
    json j;
    j["name"] = node.Name();
    j["kind"] = node.Kind();
    j["uid"] = node.Id().ToString();
    j["active"] = node.IsActiveSelf();
    const Transform& t = node.LocalTransform();
    j["transform"] = {
        {"position", Vec3ToJson(t.position)},
        {"rotation", Vec3ToJson(t.rotationEuler)},
        {"scale", Vec3ToJson(t.scale)},
    };
    if (!node.ScriptPath().empty()) j["script"] = node.ScriptPath();
    if (!node.PrefabPath().empty()) j["prefab"] = node.PrefabPath();
    if (!node.PrefabBaseJson().empty()) j["prefab_base"] = node.PrefabBaseJson();
    json components = json::array();
    for (const auto& comp : node.Components()) {
        if (comp) components.push_back(ComponentRegistry::Get().ToJson(*comp));
    }
    j["components"] = std::move(components);
    json children = json::array();
    for (const auto& child : node.Children()) {
        if (child) children.push_back(NodeToJson(*child));
    }
    j["children"] = std::move(children);
    return j;
}

std::unique_ptr<Node> SceneSerializer::NodeFromJson(const json& j) {
    if (!j.is_object()) return nullptr;
    const std::string name = j.value("name", std::string("Node"));
    auto node = std::make_unique<Node>(name);
    node->SetKind(j.value("kind", std::string("Node")));
    const std::string uidStr = j.value("uid", std::string());
    if (Uid::IsValidString(uidStr)) {
        node->SetId(Uid(uidStr));
    }
    node->SetActive(j.value("active", true));
    if (j.contains("transform") && j["transform"].is_object()) {
        const json& tj = j["transform"];
        Transform t;
        if (tj.contains("position")) t.position = Vec3FromJson(tj["position"], t.position);
        if (tj.contains("rotation")) t.rotationEuler = Vec3FromJson(tj["rotation"], t.rotationEuler);
        if (tj.contains("scale")) t.scale = Vec3FromJson(tj["scale"], t.scale);
        node->SetLocalTransform(t);
    }
    node->SetScriptPath(j.value("script", std::string()));
    node->SetPrefabPath(j.value("prefab", std::string()));
    node->SetPrefabBaseJson(j.value("prefab_base", std::string()));
    if (j.contains("components") && j["components"].is_array()) {
        for (const auto& cj : j["components"]) {
            if (auto comp = ComponentRegistry::Get().FromJson(cj)) {
                node->AddComponent(std::move(comp));
            }
        }
    }
    if (j.contains("children") && j["children"].is_array()) {
        for (const auto& cj : j["children"]) {
            if (auto child = NodeFromJson(cj)) {
                node->AddChild(std::move(child));
            }
        }
    }
    return node;
}

std::string SceneSerializer::SaveToString(const Scene& scene) {
    json doc;
    doc["format_version"] = kLatestFormatVersion;
    doc["name"] = scene.Name();
    doc["root"] = scene.Root() != nullptr ? NodeToJson(*scene.Root()) : json::object();
    return doc.dump(2);
}

bool SceneSerializer::SaveToFile(const Scene& scene, const std::string& path, ErrorCode* outError) {
    const std::string text = SaveToString(scene);
    if (!fs::WriteTextFile(path, text)) {
        GE_ERRORF("scene", ErrorCode::SceneSerializeFailed, "Failed to write scene file '%s'",
                  path.c_str());
        if (outError) *outError = ErrorCode::SceneSerializeFailed;
        return false;
    }
    if (outError) *outError = ErrorCode::Ok;
    GE_INFOF("scene", ErrorCode::Ok, "Saved scene '%s' (%llu bytes)", path.c_str(),
             static_cast<unsigned long long>(text.size()));
    return true;
}

bool SceneSerializer::LoadFromString(Scene& scene, const std::string& jsonText,
                                     ErrorCode* outError) {
    json doc = json::parse(jsonText, nullptr, false);
    if (doc.is_discarded() || !doc.is_object()) {
        GE_ERROR("scene", ErrorCode::SceneParseFailed, "Scene JSON parse failed (invalid JSON)");
        if (outError) *outError = ErrorCode::SceneParseFailed;
        return false;
    }

    int formatVersion = 1;
    if (doc.contains("format_version") && doc["format_version"].is_number_integer()) {
        formatVersion = doc["format_version"].get<int>();
    } else {
        GE_WARN("scene", ErrorCode::SceneFormatVersionUnsupported,
                "Scene JSON lacks format_version; assuming legacy version 1");
    }
    if (formatVersion > kLatestFormatVersion) {
        GE_ERRORF("scene", ErrorCode::SceneFormatVersionUnsupported,
                  "Scene format_version %d is newer than supported version %d; upgrade the engine",
                  formatVersion, kLatestFormatVersion);
        if (outError) *outError = ErrorCode::SceneFormatVersionUnsupported;
        return false;
    }
    if (formatVersion < kLatestFormatVersion) {
        if (!Migrate(doc, formatVersion, kLatestFormatVersion)) {
            if (outError) *outError = ErrorCode::SceneMigrateFailed;
            return false;
        }
    }

    std::string name = "Scene";
    if (doc.contains("name") && doc["name"].is_string()) name = doc["name"].get<std::string>();
    std::unique_ptr<Node> root;
    if (doc.contains("root") && doc["root"].is_object()) {
        try {
            root = NodeFromJson(doc["root"]);
        } catch (const std::exception& e) {
            GE_ERRORF("scene", ErrorCode::SceneParseFailed,
                      "Scene JSON contains a field with the wrong type: %s", e.what());
            if (outError) *outError = ErrorCode::SceneParseFailed;
            return false;
        }
    }
    if (!root) {
        GE_WARN("scene", ErrorCode::SceneParseFailed, "Scene has no valid root node; creating empty root");
        root = std::make_unique<Node>(name);
    }
    if (root->Name().empty()) root->SetName(name);

    scene.Clear();
    scene.m_name = name;
    scene.m_root = std::move(root);
    scene.m_root->m_scene = &scene;
    scene.m_root->SetSceneRecursive(&scene);
    scene.m_root->MarkWorldDirtyRecursive();
    scene.m_started = false;
    scene.m_frameCount = 0;
    scene.m_pendingDestroy.clear();

    if (outError) *outError = ErrorCode::Ok;
    GE_INFOF("scene", ErrorCode::Ok, "Loaded scene '%s' (%llu nodes)", name.c_str(),
             static_cast<unsigned long long>(scene.NodeCount()));
    return true;
}

bool SceneSerializer::LoadFromFile(Scene& scene, const std::string& path, ErrorCode* outError) {
    std::string text;
    if (!fs::Exists(path) || !fs::ReadTextFile(path, text)) {
        GE_ERRORF("scene", ErrorCode::SceneFileNotFound, "Scene file not found: '%s'", path.c_str());
        if (outError) *outError = ErrorCode::SceneFileNotFound;
        return false;
    }
    return LoadFromString(scene, text, outError);
}

} // namespace ge
