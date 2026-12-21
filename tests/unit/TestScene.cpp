#include "GE_Test.h"

#include "platform/FileSystem.h"
#include "platform/Paths.h"
#include "scene/Node.h"
#include "scene/Scene.h"
#include "scene/SceneSerializer.h"
#include "scene/Uid.h"

#include <algorithm>
#include <string>
#include <vector>

using namespace ge;

namespace {

class RecordingNode : public Node {
public:
    explicit RecordingNode(const std::string& name, std::vector<std::string>* log)
        : Node(name), m_log(log) {}

    void OnAwake() override { m_log->push_back(Name() + ":Awake"); }
    void OnStart() override { m_log->push_back(Name() + ":Start"); }
    void OnFixedUpdate(float) override { m_log->push_back(Name() + ":Fixed"); }
    void OnUpdate(float) override { m_log->push_back(Name() + ":Update"); }
    void OnRender() override { m_log->push_back(Name() + ":Render"); }
    void OnDestroy() override { m_log->push_back(Name() + ":Destroy"); }

private:
    std::vector<std::string>* m_log;
};

bool ContainsInOrder(const std::vector<std::string>& log, const std::vector<std::string>& seq) {
    size_t pos = 0;
    for (const auto& entry : log) {
        if (pos < seq.size() && entry == seq[pos]) ++pos;
    }
    return pos == seq.size();
}

int CountOf(const std::vector<std::string>& log, const std::string& entry) {
    return static_cast<int>(std::count(log.begin(), log.end(), entry));
}

} // namespace

GE_TEST(scene, uid_generate_and_validate) {
    Uid a = Uid::Generate();
    Uid b = Uid::Generate();
    GE_CHECK(a.IsValid());
    GE_CHECK(b.IsValid());
    GE_CHECK(a != b);
    GE_CHECK_EQ(static_cast<int>(a.ToString().size()), 36);
    GE_CHECK(Uid::IsValidString(a.ToString()));
    GE_CHECK_FALSE(Uid::IsValidString("not-a-uid"));
    GE_CHECK_FALSE(Uid::IsValidString(""));
    GE_CHECK_FALSE(Uid().IsValid());
}

GE_TEST(scene, hierarchy_and_world_transform) {
    Scene scene("Main");
    Node* parent = scene.CreateNode("Parent");
    Node* child = scene.CreateNode("Child", parent);
    Node* grand = scene.CreateNode("Grand", child);

    parent->SetPosition({10.0f, 0.0f, 0.0f});
    child->SetPosition({5.0f, 0.0f, 0.0f});
    grand->SetPosition({1.0f, 2.0f, 0.0f});

    GE_CHECK_EQ(scene.NodeCount(), static_cast<size_t>(4)); // root + 3
    GE_CHECK_EQ(child->Parent(), parent);
    GE_CHECK_EQ(parent->ChildCount(), static_cast<size_t>(1));
    GE_CHECK_EQ(scene.FindNodeByName("Grand"), grand);
    GE_CHECK_EQ(scene.FindNodeByUid(child->Id()), child);
    GE_CHECK_EQ(scene.FindNodeByPath("Parent/Child/Grand"), grand);
    GE_CHECK_EQ(scene.Root()->FindByPath("Child/Grand"), grand);

    // World positions accumulate through the hierarchy.
    Vec3 wp = grand->WorldPosition();
    GE_CHECK_NEAR(wp.x, 16.0f, 1e-5f);
    GE_CHECK_NEAR(wp.y, 2.0f, 1e-5f);

    // Moving the parent updates descendants (dirty propagation).
    parent->SetPosition({100.0f, 0.0f, 0.0f});
    wp = grand->WorldPosition();
    GE_CHECK_NEAR(wp.x, 106.0f, 1e-5f);

    // Scale parent: child positions scale too, child scale multiplies.
    parent->SetScale({2.0f, 2.0f, 2.0f});
    child->SetScale({3.0f, 3.0f, 3.0f});
    wp = grand->WorldPosition();
    GE_CHECK_NEAR(wp.x, 100.0f + 5.0f * 2.0f + 1.0f * 2.0f * 3.0f, 1e-4f);
    // Grand's world scale = 2 * 3 * 1 = 6.
    const Mat4& wm = grand->WorldMatrix();
    GE_CHECK_NEAR(wm.At(0, 0), 6.0f, 1e-4f);

    // Rotation 90 deg around Z turns the child offset (5,0) into (0,5).
    parent->SetScale({1.0f, 1.0f, 1.0f});
    child->SetScale({1.0f, 1.0f, 1.0f});
    parent->SetRotationEuler({0.0f, 0.0f, 90.0f});
    wp = grand->WorldPosition();
    GE_CHECK_NEAR(wp.x, 100.0f + 0.0f - 2.0f, 1e-3f);
    GE_CHECK_NEAR(wp.y, 5.0f + 1.0f, 1e-3f);

    // Reparenting keeps world consistent under new parent (reset rotation first for clarity).
    parent->SetRotationEuler({0.0f, 0.0f, 0.0f});
    Node* other = scene.CreateNode("Other");
    other->SetPosition({0.0f, 50.0f, 0.0f});
    std::unique_ptr<Node> moved = parent->DetachChild(child);
    GE_CHECK_NOT_NULL(moved.get());
    Node* childRaw = other->AddChild(std::move(moved));
    GE_CHECK_EQ(childRaw->Parent(), other);
    GE_CHECK(childRaw->GetScene() == &scene);
    wp = grand->WorldPosition();
    GE_CHECK_NEAR(wp.x, 6.0f, 1e-3f); // Other(0,50) + child(5,0) + grand(1,2)
    GE_CHECK_NEAR(wp.y, 52.0f, 1e-3f);

    // RemoveChild destroys subtree and fires OnDestroy.
    GE_CHECK(other->RemoveChild(childRaw));
    GE_CHECK_EQ(other->ChildCount(), static_cast<size_t>(0));
}

GE_TEST(scene, lifecycle_order) {
    std::vector<std::string> log;
    Scene scene("Main");
    scene.Root()->SetName("Main");

    auto parent = std::make_unique<RecordingNode>("Parent", &log);
    auto child = std::make_unique<RecordingNode>("Child", &log);
    RecordingNode* childRaw = child.get();
    parent->AddChild(std::move(child));
    RecordingNode* parentRaw = parent.get();
    scene.AddNode(std::move(parent));

    // Not started yet: no hooks fired.
    GE_CHECK(log.empty());

    scene.Start();
    // Awake then Start, parent before child.
    GE_CHECK(ContainsInOrder(log, {"Parent:Awake", "Parent:Start", "Child:Awake", "Child:Start"}));
    GE_CHECK_EQ(CountOf(log, "Parent:Awake"), 1);
    GE_CHECK_EQ(CountOf(log, "Parent:Start"), 1);

    log.clear();
    scene.FixedUpdate(0.02f);
    GE_CHECK(ContainsInOrder(log, {"Parent:Fixed", "Child:Fixed"}));
    log.clear();
    scene.Update(0.016f);
    GE_CHECK(ContainsInOrder(log, {"Parent:Update", "Child:Update"}));
    log.clear();
    scene.Render();
    GE_CHECK(ContainsInOrder(log, {"Parent:Render", "Child:Render"}));

    // Deferred destroy: OnDestroy fires at end of Update, not before.
    log.clear();
    GE_CHECK(scene.DestroyNode(childRaw));
    GE_CHECK(childRaw->IsPendingDestroy());
    scene.Update(0.016f);
    GE_CHECK_EQ(CountOf(log, "Child:Update"), 0); // pending-destroy child skipped
    GE_CHECK_EQ(CountOf(log, "Child:Destroy"), 1);
    GE_CHECK_EQ(parentRaw->ChildCount(), static_cast<size_t>(0));

    // Inactive subtree produces no updates/renders.
    log.clear();
    parentRaw->SetActive(false);
    scene.Update(0.016f);
    scene.Render();
    GE_CHECK_EQ(CountOf(log, "Parent:Update"), 0);
    GE_CHECK_EQ(CountOf(log, "Parent:Render"), 0);
    parentRaw->SetActive(true);
    scene.Update(0.016f);
    GE_CHECK_EQ(CountOf(log, "Parent:Update"), 1);

    // Node created after Start (plain Node has no recording hooks): only Parent updates.
    log.clear();
    Node* late = scene.CreateNode("Late");
    (void)late;
    scene.Update(0.016f);
    GE_CHECK_EQ(CountOf(log, "Parent:Update"), 1);
    for (const auto& entry : log) {
        GE_CHECK(entry.rfind("Late:", 0) != 0);
    }

    // Destroying root is rejected.
    GE_CHECK_FALSE(scene.DestroyNode(scene.Root()));
}

GE_TEST(scene, lifecycle_late_added_recording_node) {
    std::vector<std::string> log;
    Scene scene("Main");
    scene.Start();
    log.clear();
    auto late = std::make_unique<RecordingNode>("Late", &log);
    scene.AddNode(std::move(late));
    scene.Update(0.016f);
    GE_CHECK(ContainsInOrder(log, {"Late:Awake", "Late:Start", "Late:Update"}));
    GE_CHECK_EQ(CountOf(log, "Late:Awake"), 1);
    GE_CHECK_EQ(CountOf(log, "Late:Start"), 1);
}

GE_TEST(scene, serialization_roundtrip) {
    Scene scene("Level1");
    scene.Root()->SetName("Level1");
    Node* player = scene.CreateNode("Player");
    player->SetPosition({1.5f, -2.25f, 0.75f});
    player->SetRotationEuler({0.0f, 45.0f, 0.0f});
    player->SetScale({2.0f, 2.0f, 2.0f});
    player->SetScriptPath("scripts/player.gelua");
    Node* weapon = scene.CreateNode("Weapon", player);
    weapon->SetPosition({0.5f, 0.0f, 0.0f});
    weapon->SetActive(false);
    Node* world = scene.CreateNode("World");
    world->SetKind("Node");

    const std::string text = SceneSerializer::SaveToString(scene);
    GE_CHECK(text.find("\"format_version\": 1") != std::string::npos);
    GE_CHECK(text.find("scripts/player.gelua") != std::string::npos);

    Scene loaded("Temp");
    ErrorCode err = ErrorCode::Unknown;
    GE_CHECK(SceneSerializer::LoadFromString(loaded, text, &err));
    GE_CHECK_EQ(ToInt(err), ToInt(ErrorCode::Ok));
    GE_CHECK_EQ(loaded.Name(), std::string("Level1"));
    GE_CHECK_EQ(loaded.NodeCount(), scene.NodeCount());

    Node* loadedPlayer = loaded.FindNodeByName("Player");
    GE_CHECK_NOT_NULL(loadedPlayer);
    GE_CHECK_EQ(loadedPlayer->Id(), player->Id());
    GE_CHECK_NEAR(loadedPlayer->Position().x, 1.5f, 1e-5f);
    GE_CHECK_NEAR(loadedPlayer->Position().y, -2.25f, 1e-5f);
    GE_CHECK_NEAR(loadedPlayer->RotationEuler().y, 45.0f, 1e-5f);
    GE_CHECK_NEAR(loadedPlayer->Scale().x, 2.0f, 1e-5f);
    GE_CHECK_EQ(loadedPlayer->ScriptPath(), std::string("scripts/player.gelua"));

    Node* loadedWeapon = loaded.FindNodeByName("Weapon");
    GE_CHECK_NOT_NULL(loadedWeapon);
    GE_CHECK_EQ(loadedWeapon->Parent(), loadedPlayer);
    GE_CHECK_FALSE(loadedWeapon->IsActiveSelf());
    // Player rotation(45 deg Y) * scale(2) applied to weapon offset (0.5, 0, 0):
    // world = (1.5, -2.25, 0.75) + (0.5*2*cos45, 0, -0.5*2*sin45)
    GE_CHECK_NEAR(loadedWeapon->WorldPosition().x, 1.5f + 0.70710678f, 1e-3f);
    GE_CHECK_NEAR(loadedWeapon->WorldPosition().y, -2.25f, 1e-4f);
    GE_CHECK_NEAR(loadedWeapon->WorldPosition().z, 0.75f - 0.70710678f, 1e-3f);

    // File roundtrip.
    const std::string path = fs::JoinPath(paths::BuildTmpDir(), "unit_scene/roundtrip.gescene");
    fs::RemoveFile(path);
    GE_CHECK(SceneSerializer::SaveToFile(scene, path, &err));
    GE_CHECK(fs::Exists(path));
    Scene fromFile("Another");
    GE_CHECK(SceneSerializer::LoadFromFile(fromFile, path, &err));
    GE_CHECK_EQ(fromFile.NodeCount(), scene.NodeCount());
    GE_CHECK_NOT_NULL(fromFile.FindNodeByName("Weapon"));
    fs::RemoveFile(path);
}

GE_TEST(scene, serialization_errors_and_migrations) {
    Scene scene("Main");
    ErrorCode err = ErrorCode::Ok;

    // Invalid JSON.
    GE_CHECK_FALSE(SceneSerializer::LoadFromString(scene, "{ this is not json", &err));
    GE_CHECK_EQ(ToInt(err), ToInt(ErrorCode::SceneParseFailed));

    // Missing file.
    GE_CHECK_FALSE(SceneSerializer::LoadFromFile(scene, "no/such/file.gescene", &err));
    GE_CHECK_EQ(ToInt(err), ToInt(ErrorCode::SceneFileNotFound));

    // Future format version: explicit error, no silent data loss.
    GE_CHECK_FALSE(SceneSerializer::LoadFromString(
        scene, "{\"format_version\": 999, \"name\": \"Future\", \"root\": {}}", &err));
    GE_CHECK_EQ(ToInt(err), ToInt(ErrorCode::SceneFormatVersionUnsupported));

    // Migration chain: no registered migration for a gap -> clear error.
    SceneSerializer::ClearMigrations();
    nlohmann::json doc = {{"format_version", 0}, {"name", "Old"}, {"root", nlohmann::json::object()}};
    GE_CHECK_FALSE(SceneSerializer::Migrate(doc, 0, 1));

    // Register a fake 0->1 migration and verify the chain runs and bumps format_version.
    bool ran = false;
    SceneSerializer::RegisterMigration(0, [&](nlohmann::json& d) {
        ran = true;
        d["name"] = "Migrated";
        return true;
    });
    // Simulate legacy 0 by forcing migration path manually: kLatest==1 so LoadFromString only
    // migrates when version < 1 (e.g. 0). JSON with format_version 0 should migrate to 1.
    const std::string legacy = "{\"format_version\": 0, \"name\": \"Old\", \"root\": "
                               "{\"name\": \"OldRoot\", \"uid\": \"\", \"children\": []}}";
    GE_CHECK(SceneSerializer::LoadFromString(scene, legacy, &err));
    GE_CHECK(ran);
    GE_CHECK_EQ(scene.Name(), std::string("Migrated"));
    SceneSerializer::ClearMigrations();

    // Missing format_version is tolerated as v1 with a warning.
    GE_CHECK(SceneSerializer::LoadFromString(
        scene, "{\"name\": \"NoVersion\", \"root\": {\"name\": \"R\"}}", &err));
    GE_CHECK_EQ(scene.Name(), std::string("NoVersion"));
    GE_CHECK_NOT_NULL(scene.Root());
    GE_CHECK_EQ(scene.Root()->Name(), std::string("R"));
}

GE_TEST(scene, malformed_field_types_do_not_throw) {
    Scene scene("Main");
    ErrorCode err = ErrorCode::Ok;

    // Top-level / node fields with the wrong JSON type used to throw nlohmann::json::type_error
    // out of LoadFromString (uncaught -> std::terminate). It must fail cleanly instead.
    GE_CHECK_FALSE(SceneSerializer::LoadFromString(
        scene, "{\"format_version\": 1, \"name\": 123, \"root\": {\"name\": 42}}", &err));
    GE_CHECK_EQ(ToInt(err), ToInt(ErrorCode::SceneParseFailed));
    GE_CHECK_NOT_NULL(scene.Root()); // the previous scene is left untouched

    // A component with a wrong-typed field is skipped; the rest of the scene still loads.
    GE_CHECK(SceneSerializer::LoadFromString(
        scene,
        "{\"format_version\": 1, \"name\": \"T\", \"root\": {\"name\": \"R\", \"components\": "
        "[{\"type\": \"SpriteComponent\", \"texture\": 7, \"visible\": \"yes\"}]}}",
        &err));
    GE_CHECK_NOT_NULL(scene.Root());
    GE_CHECK_EQ(scene.Root()->Name(), std::string("R"));
    GE_CHECK_EQ(scene.Root()->Components().size(), static_cast<size_t>(0));
}

GE_TEST(scene, pending_destroy_survives_removed_node) {
    Scene scene("Main");
    Node* parent = scene.CreateNode("Parent");
    Node* child = scene.CreateNode("Child", parent);
    GE_CHECK(scene.DestroyNode(child));
    // Deleting a queued node before ProcessPendingDestroy used to leave a dangling raw pointer.
    GE_CHECK(parent->RemoveChild(child));
    scene.ProcessPendingDestroy();
    GE_CHECK_EQ(scene.NodeCount(), static_cast<size_t>(2)); // root + Parent

    // Queued child + queued ancestor: the child is skipped, the ancestor subtree is removed once.
    Node* a = scene.CreateNode("A");
    Node* aChild = scene.CreateNode("AC", a);
    GE_CHECK(scene.DestroyNode(aChild));
    GE_CHECK(scene.DestroyNode(a));
    scene.ProcessPendingDestroy();
    GE_CHECK_EQ(scene.NodeCount(), static_cast<size_t>(2));
    GE_CHECK_NULL(scene.FindNodeByName("A"));
    GE_CHECK_NULL(scene.FindNodeByName("AC"));
}
