#include "GE_Test.h"

#include "components/Collider2D.h"
#include "components/SpriteComponent.h"
#include "editor/scene_editor/SceneEditor.h"
#include "editor/shell/EditorContext.h"
#include "editor/undo/UndoStack.h"
#include "platform/FileSystem.h"
#include "platform/Paths.h"
#include "scene/Node.h"
#include "scene/Prefab.h"
#include "scene/Scene.h"
#include "scene/SceneSerializer.h"

#include <memory>
#include <set>
#include <string>

using namespace ge;
using namespace ge::editor;

namespace {

std::unique_ptr<Node> MakeCoinTemplate() {
    auto root = std::make_unique<Node>("Coin");
    root->SetPosition(Vec3{0.0f, 0.0f, 0.0f});
    auto sprite = std::make_unique<SpriteComponent>();
    sprite->color = Vec4{1.0f, 0.85f, 0.2f, 1.0f};
    sprite->size = Vec2{0.5f, 0.5f};
    root->AddComponent(std::move(sprite));

    auto visual = std::make_unique<Node>("Visual");
    visual->SetPosition(Vec3{0.0f, 0.1f, 0.0f});
    auto visualSprite = std::make_unique<SpriteComponent>();
    visualSprite->size = Vec2{1.0f, 1.0f};
    visual->AddComponent(std::move(visualSprite));
    root->AddChild(std::move(visual));

    auto label = std::make_unique<Node>("Label");
    Transform labelTransform;
    labelTransform.position = Vec3{0.0f, 0.4f, 0.0f};
    label->SetLocalTransform(labelTransform);
    root->AddChild(std::move(label));
    return root;
}

void CollectUids(const Node* node, std::set<std::string>& out) {
    if (node == nullptr) return;
    out.insert(node->Id().ToString());
    for (const auto& child : node->Children()) CollectUids(child.get(), out);
}

std::string TmpPrefab(const std::string& name) {
    return fs::JoinPath(paths::BuildTmpDir(), "unit_prefab/" + name);
}

} // namespace

GE_TEST(prefab, save_load_roundtrip_and_errors) {
    const std::string path = TmpPrefab("coin.geprefab");
    fs::RemoveDirectoryRecursive(fs::ParentPath(path));
    std::unique_ptr<Node> tmpl = MakeCoinTemplate();
    tmpl->SetPrefabPath("should/not/be/saved.geprefab");
    ErrorCode err = ErrorCode::Ok;
    GE_CHECK(Prefab::SaveToFile(*tmpl, path, &err));
    GE_CHECK_EQ(ToInt(err), ToInt(ErrorCode::Ok));

    const std::string text = Prefab::SaveToString(*tmpl, "CoinPrefab");
    GE_CHECK(text.find("\"format_version\": 1") != std::string::npos);
    GE_CHECK(text.find("\"prefab\"") == std::string::npos); // templates drop instance links

    std::unique_ptr<Node> loaded;
    std::string name;
    GE_CHECK(Prefab::LoadFromFile(loaded, path, &name, &err));
    GE_CHECK_EQ(ToInt(err), ToInt(ErrorCode::Ok));
    GE_CHECK_EQ(name, std::string("Coin"));
    GE_CHECK_NOT_NULL(loaded.get());
    GE_CHECK_EQ(loaded->Name(), std::string("Coin"));
    GE_CHECK_EQ(loaded->SubtreeCount(), static_cast<size_t>(3));
    GE_CHECK_EQ(loaded->Components().size(), static_cast<size_t>(1));
    auto* sprite = loaded->GetComponent<SpriteComponent>();
    GE_CHECK_NOT_NULL(sprite);
    GE_CHECK_NEAR(sprite->color.y, 0.85f, 1e-5f);
    GE_CHECK_NOT_NULL(loaded->FindChild("Visual"));
    Node* label = loaded->FindChild("Label");
    GE_CHECK_NOT_NULL(label);
    GE_CHECK_NEAR(label->Position().y, 0.4f, 1e-5f);
    GE_CHECK(loaded->PrefabPath().empty()); // template root has no instance link
    GE_CHECK(loaded->Id().IsValid());

    // ---- error handling ----
    GE_CHECK_FALSE(Prefab::LoadFromString(loaded, "{ not json", &name, &err));
    GE_CHECK_EQ(ToInt(err), ToInt(ErrorCode::PrefabParseFailed));
    GE_CHECK_FALSE(Prefab::LoadFromString(loaded, "{\"format_version\":999,\"root\":{}}", &name,
                                          &err));
    GE_CHECK_EQ(ToInt(err), ToInt(ErrorCode::PrefabFormatVersionUnsupported));
    GE_CHECK_FALSE(Prefab::LoadFromString(loaded, "{\"format_version\":1}", &name, &err));
    GE_CHECK_EQ(ToInt(err), ToInt(ErrorCode::PrefabParseFailed));
    GE_CHECK_FALSE(Prefab::LoadFromFile(loaded, TmpPrefab("missing.geprefab"), &name, &err));
    GE_CHECK_EQ(ToInt(err), ToInt(ErrorCode::PrefabNotFound));
    fs::RemoveDirectoryRecursive(fs::ParentPath(path));
}

GE_TEST(prefab, instantiate_fresh_uids_and_scene_roundtrip) {
    const std::string path = TmpPrefab("coin_instance.geprefab");
    fs::RemoveDirectoryRecursive(fs::ParentPath(path));
    std::unique_ptr<Node> tmpl = MakeCoinTemplate();
    GE_CHECK(Prefab::SaveToFile(*tmpl, path));

    Scene scene("Level");
    ErrorCode err = ErrorCode::Ok;
    Node* a = Prefab::Instantiate(scene, path, nullptr, "", &err);
    GE_CHECK_NOT_NULL(a);
    GE_CHECK_EQ(ToInt(err), ToInt(ErrorCode::Ok));
    GE_CHECK_EQ(a->Name(), std::string("Coin"));
    GE_CHECK_EQ(a->Parent(), scene.Root());
    GE_CHECK(Prefab::IsInstance(a));
    GE_CHECK_EQ(a->PrefabPath(), fs::Normalize(path));
    GE_CHECK_EQ(a->SubtreeCount(), static_cast<size_t>(3));
    GE_CHECK_EQ(a->Components().size(), static_cast<size_t>(1));
    GE_CHECK_NOT_NULL(a->FindChild("Visual"));
    GE_CHECK_NOT_NULL(a->FindChild("Label"));

    // Second instance with a name override, parented under the first instance.
    Node* b = Prefab::Instantiate(scene, path, a, "SpecialCoin", &err);
    GE_CHECK_NOT_NULL(b);
    GE_CHECK_EQ(b->Parent(), a);
    GE_CHECK_EQ(b->Name(), std::string("SpecialCoin"));
    GE_CHECK(Prefab::IsInstance(b));

    // Fresh Uids: template and both instances never share a Uid; all scene Uids are unique.
    std::set<std::string> templateUids;
    CollectUids(tmpl.get(), templateUids);
    std::set<std::string> sceneUids;
    CollectUids(scene.Root(), sceneUids);
    GE_CHECK_EQ(sceneUids.size(), scene.NodeCount());
    for (const auto& uid : sceneUids) {
        GE_CHECK(templateUids.find(uid) == templateUids.end());
    }
    GE_CHECK(a->Id() != b->Id());
    GE_CHECK(a->FindChild("Visual")->Id() != b->FindChild("Visual")->Id());

    // Missing prefab degrades safely with PrefabNotFound.
    GE_CHECK(Prefab::Instantiate(scene, TmpPrefab("missing.geprefab"), nullptr, "", &err) ==
             nullptr);
    GE_CHECK_EQ(ToInt(err), ToInt(ErrorCode::PrefabNotFound));

    // Scene JSON roundtrip keeps prefab links and instance structure.
    const std::string sceneText = SceneSerializer::SaveToString(scene);
    GE_CHECK(sceneText.find("\"prefab\"") != std::string::npos);
    Scene loaded("Loaded");
    GE_CHECK(SceneSerializer::LoadFromString(loaded, sceneText));
    Node* restoredA = loaded.FindNodeByUid(a->Id());
    GE_CHECK_NOT_NULL(restoredA);
    GE_CHECK_EQ(restoredA->PrefabPath(), fs::Normalize(path));
    GE_CHECK(Prefab::IsInstance(restoredA));
    Node* restoredB = loaded.FindNodeByUid(b->Id());
    GE_CHECK_NOT_NULL(restoredB);
    GE_CHECK_EQ(restoredB->Name(), std::string("SpecialCoin"));
    GE_CHECK_EQ(restoredB->Parent(), restoredA);
    fs::RemoveDirectoryRecursive(fs::ParentPath(path));
}

GE_TEST(prefab, overrides_preserved_on_sync_and_disconnect) {
    const std::string path = TmpPrefab("coin_sync.geprefab");
    fs::RemoveDirectoryRecursive(fs::ParentPath(path));
    GE_CHECK(Prefab::SaveToFile(*MakeCoinTemplate(), path));

    Scene scene("Level");
    Node* inst = Prefab::Instantiate(scene, path);
    GE_CHECK_NOT_NULL(inst);
    const Uid instUid = inst->Id();
    GE_CHECK_EQ(inst->SubtreeCount(), static_cast<size_t>(3));

    // Instance overrides: root transform and Label active flag.
    inst->SetPosition(Vec3{5.0f, 6.0f, 0.0f});
    Node* label = inst->FindChild("Label");
    GE_CHECK_NOT_NULL(label);
    label->SetActive(false);

    // Update the prefab source: root color, Visual size, Label transform, plus a new child.
    std::unique_ptr<Node> updated = MakeCoinTemplate();
    updated->GetComponent<SpriteComponent>()->color = Vec4{0.2f, 0.4f, 1.0f, 1.0f};
    updated->FindChild("Visual")->GetComponent<SpriteComponent>()->size = Vec2{2.0f, 2.0f};
    updated->FindChild("Label")->SetPosition(Vec3{0.7f, 0.8f, 0.0f});
    updated->AddChild(std::make_unique<Node>("Glow"));
    GE_CHECK(Prefab::SaveToFile(*updated, path));

    ErrorCode err = ErrorCode::Ok;
    GE_CHECK(Prefab::SyncInstance(inst, &err));
    GE_CHECK_EQ(ToInt(err), ToInt(ErrorCode::Ok));

    // Root keeps pointer + Uid and its transform override; template component change applies.
    GE_CHECK_EQ(scene.FindNodeByUid(instUid), inst);
    GE_CHECK_NEAR(inst->Position().x, 5.0f, 1e-6f);
    GE_CHECK_NEAR(inst->Position().y, 6.0f, 1e-6f);
    auto* rootSprite = inst->GetComponent<SpriteComponent>();
    GE_CHECK_NOT_NULL(rootSprite);
    GE_CHECK_NEAR(rootSprite->color.y, 0.4f, 1e-5f);
    GE_CHECK_NEAR(rootSprite->color.z, 1.0f, 1e-5f);

    Node* visual = inst->FindChild("Visual");
    GE_CHECK_NOT_NULL(visual);
    auto* visualSprite = visual->GetComponent<SpriteComponent>();
    GE_CHECK_NOT_NULL(visualSprite);
    GE_CHECK_NEAR(visualSprite->size.x, 2.0f, 1e-5f); // template update applied

    Node* newLabel = inst->FindChild("Label");
    GE_CHECK_NOT_NULL(newLabel);
    GE_CHECK_FALSE(newLabel->IsActiveSelf()); // override preserved
    GE_CHECK_NEAR(newLabel->Position().x, 0.7f, 1e-5f); // template update applied

    Node* glow = inst->FindChild("Glow");
    GE_CHECK_NOT_NULL(glow); // new template child instantiated
    GE_CHECK_EQ(inst->SubtreeCount(), static_cast<size_t>(4));
    GE_CHECK(Prefab::IsInstance(inst));

    // Sync again with no template changes keeps overrides stable.
    GE_CHECK(Prefab::SyncInstance(inst));
    GE_CHECK_NEAR(inst->Position().x, 5.0f, 1e-6f);
    GE_CHECK_NOT_NULL(inst->FindChild("Glow"));
    GE_CHECK_FALSE(inst->FindChild("Label")->IsActiveSelf());

    // Disconnect: link removed, sync refuses to touch the node.
    GE_CHECK(Prefab::DisconnectInstance(inst));
    GE_CHECK_FALSE(Prefab::IsInstance(inst));
    GE_CHECK(inst->PrefabPath().empty());
    updated->FindChild("Glow")->SetActive(false);
    updated->FindChild("Visual")->GetComponent<SpriteComponent>()->size = Vec2{9.0f, 9.0f};
    GE_CHECK(Prefab::SaveToFile(*updated, path));
    ErrorCode syncErr = ErrorCode::Ok;
    GE_CHECK_FALSE(Prefab::SyncInstance(inst, &syncErr));
    GE_CHECK_EQ(ToInt(syncErr), ToInt(ErrorCode::PrefabNotFound));
    GE_CHECK_NEAR(inst->FindChild("Visual")->GetComponent<SpriteComponent>()->size.x, 2.0f, 1e-5f);
    GE_CHECK(inst->FindChild("Glow")->IsActiveSelf());
    fs::RemoveDirectoryRecursive(fs::ParentPath(path));
}

GE_TEST(prefab, scene_editor_prefab_commands_undoable) {
    const std::string path = TmpPrefab("coin_editor.geprefab");
    fs::RemoveDirectoryRecursive(fs::ParentPath(path));
    GE_CHECK(Prefab::SaveToFile(*MakeCoinTemplate(), path));

    Scene scene("EditorLevel");
    UndoStack stack;
    SceneEditor editor;
    editor.SetUndoStack(&stack);
    editor.SetScene(&scene);
    EditorContext ctx;
    editor.SetContext(&ctx);

    // ---- instantiate as one undoable command ----
    Node* inst = editor.InstantiatePrefab(path);
    GE_CHECK_NOT_NULL(inst);
    GE_CHECK(Prefab::IsInstance(inst));
    const Uid instUid = inst->Id();
    GE_CHECK(editor.SelectedNode() == inst);
    GE_CHECK_EQ(stack.UndoCount(), static_cast<size_t>(1));

    // Live override, then sync through the editor: an overridden root transform is preserved
    // and the template update applies to the rest.
    inst->SetPosition(Vec3{3.0f, 4.0f, 0.0f});
    std::unique_ptr<Node> updated = MakeCoinTemplate();
    updated->GetComponent<SpriteComponent>()->color = Vec4{0.1f, 0.2f, 0.9f, 1.0f};
    GE_CHECK(Prefab::SaveToFile(*updated, path));
    GE_CHECK(editor.SyncPrefabInstance(inst));
    GE_CHECK_NEAR(inst->Position().x, 3.0f, 1e-6f);
    GE_CHECK_NEAR(inst->GetComponent<SpriteComponent>()->color.y, 0.2f, 1e-5f);
    GE_CHECK_EQ(stack.UndoCount(), static_cast<size_t>(2));

    // Undo sync -> before snapshot (gold color, position override still present).
    GE_CHECK(stack.Undo());
    Node* afterUndo = scene.FindNodeByUid(instUid);
    GE_CHECK_NOT_NULL(afterUndo);
    GE_CHECK_NEAR(afterUndo->Position().x, 3.0f, 1e-6f);
    GE_CHECK_NEAR(afterUndo->GetComponent<SpriteComponent>()->color.y, 0.85f, 1e-5f);
    // Redo sync -> template color re-applied.
    GE_CHECK(stack.Redo());
    afterUndo = scene.FindNodeByUid(instUid);
    GE_CHECK_NOT_NULL(afterUndo);
    GE_CHECK_NEAR(afterUndo->GetComponent<SpriteComponent>()->color.y, 0.2f, 1e-5f);

    // ---- disconnect as one undoable command ----
    GE_CHECK(editor.DisconnectPrefabInstance(afterUndo));
    GE_CHECK_FALSE(Prefab::IsInstance(afterUndo));
    GE_CHECK(stack.Undo());
    Node* reconnected = scene.FindNodeByUid(instUid);
    GE_CHECK_NOT_NULL(reconnected);
    GE_CHECK(Prefab::IsInstance(reconnected));
    GE_CHECK(stack.Redo());
    GE_CHECK_FALSE(Prefab::IsInstance(scene.FindNodeByUid(instUid)));

    // ---- undo chain back to instantiate, then redo recreates with the same root Uid ----
    GE_CHECK(stack.Undo()); // disconnect
    GE_CHECK(stack.Undo()); // sync
    GE_CHECK(stack.Undo()); // instantiate
    GE_CHECK_NULL(scene.FindNodeByUid(instUid));
    GE_CHECK(editor.SelectedNode() == nullptr); // Uid-based selection dropped stale node
    GE_CHECK(stack.Redo()); // instantiate redo
    Node* recreated = scene.FindNodeByUid(instUid);
    GE_CHECK_NOT_NULL(recreated);
    GE_CHECK(Prefab::IsInstance(recreated));
    GE_CHECK_EQ(recreated->SubtreeCount(), static_cast<size_t>(3));

    // Play mode locks prefab operations too.
    ctx.playState = PlayState::Playing;
    GE_CHECK(editor.InstantiatePrefab(path) == nullptr);
    GE_CHECK_FALSE(editor.SyncPrefabInstance(recreated));
    GE_CHECK_FALSE(editor.DisconnectPrefabInstance(recreated));
    ctx.playState = PlayState::Stopped;
    fs::RemoveDirectoryRecursive(fs::ParentPath(path));
}
