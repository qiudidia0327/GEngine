#include "GE_Test.h"

#include "blueprint/BlueprintNodeRegistry.h"
#include "blueprint/BlueprintSerializer.h"
#include "scene/Prefab.h"
#include "scripting/LuaApiRegistry.h"

#include <string>

using namespace ge;

GE_TEST(versioning, prefab_migration_chain) {
    std::unique_ptr<Node> root;
    ErrorCode err = ErrorCode::Ok;
    const std::string legacy =
        "{\"format_version\":0,\"name\":\"Legacy\",\"root\":{\"name\":\"OldNode\"}}";

    // Without a migration registered, v0 prefabs fail cleanly.
    GE_CHECK_FALSE(Prefab::LoadFromString(root, legacy, nullptr, &err));
    GE_CHECK_EQ(ToInt(err), ToInt(ErrorCode::PrefabParseFailed));

    // Register v0 -> v1 migration and retry: the chain migrates and loads.
    Prefab::RegisterMigration(0, [](nlohmann::json& doc) {
        if (doc.contains("root")) doc["root"]["name"] = "Migrated";
        return true;
    });
    GE_CHECK(Prefab::LoadFromString(root, legacy, nullptr, &err));
    GE_CHECK_EQ(ToInt(err), ToInt(ErrorCode::Ok));
    GE_CHECK_NOT_NULL(root.get());
    GE_CHECK_EQ(root->Name(), std::string("Migrated"));
    Prefab::ClearMigrations();
}

GE_TEST(versioning, blueprint_migration_and_api_versions) {
    // Blueprint node registry exposes api_version + deprecation metadata.
    const nlohmann::json registryJson = BlueprintNodeRegistry::Get().ToJson();
    GE_CHECK_EQ(registryJson["api_version"].get<std::string>(), std::string("1.0"));
    const BlueprintNodeDef* legacyNode = BlueprintNodeRegistry::Get().Find("debug.log");
    GE_CHECK_NOT_NULL(legacyNode);
    GE_CHECK(legacyNode->deprecated);
    GE_CHECK(!legacyNode->deprecation.empty());
    GE_CHECK_EQ(legacyNode->apiVersion, std::string("1.0"));

    // Lua API registry exposes api_version + deprecated alias metadata (runtime Warn already
    // covered by the Lua tests).
    const LuaApiRegistry& lua = LuaApiRegistry::Get();
    GE_CHECK_EQ(lua.ApiVersion(), std::string("1.0"));
    for (const auto& fn : lua.All()) {
        GE_CHECK(!fn.apiVersion.empty());
    }
    const LuaApiFunction* legacyApi = lua.Find("ge.isKeyDown");
    GE_CHECK_NOT_NULL(legacyApi);
    GE_CHECK(legacyApi->deprecated);
    GE_CHECK(!legacyApi->deprecation.empty());

    // Blueprint JSON migration chain v0 -> v1 (fails cleanly without a migration).
    BlueprintGraph graph;
    ErrorCode err = ErrorCode::Ok;
    const std::string legacyBp =
        "{\"format_version\":0,\"name\":\"OldBP\",\"nodes\":[],\"links\":[]}";
    GE_CHECK_FALSE(BlueprintSerializer::LoadFromString(graph, legacyBp, &err));
    GE_CHECK_EQ(ToInt(err), ToInt(ErrorCode::BlueprintMigrateFailed));
    BlueprintSerializer::RegisterMigration(0, [](nlohmann::json& doc) {
        doc["name"] = std::string("MigratedBP");
        return true;
    });
    GE_CHECK(BlueprintSerializer::LoadFromString(graph, legacyBp, &err));
    GE_CHECK_EQ(ToInt(err), ToInt(ErrorCode::Ok));
    GE_CHECK_EQ(graph.Name(), std::string("MigratedBP"));
    BlueprintSerializer::ClearMigrations();
}
