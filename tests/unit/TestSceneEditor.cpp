#include "GE_Test.h"

#include "components/Collider2D.h"
#include "components/ComponentRegistry.h"
#include "components/RigidBody2DComponent.h"
#include "components/SpriteComponent.h"
#include "editor/scene_editor/SceneEditor.h"
#include "editor/shell/EditorContext.h"
#include "math/Math.h"
#include "platform/FileSystem.h"
#include "platform/Paths.h"
#include "scene/Node.h"
#include "scene/Scene.h"
#include "scene/Uid.h"

#include <algorithm>
#include <string>
#include <vector>

using namespace ge;
using namespace ge::editor;

GE_TEST(scene_editor, add_remove_rename_reparent_with_undo) {
    Scene scene("Editable");
    UndoStack stack;
    SceneEditor editor;
    editor.SetUndoStack(&stack);
    editor.SetScene(&scene);
    GE_CHECK(editor.IsEditable());
    GE_CHECK(editor.GetScene() == &scene);

    // ---- add: empty name picks a unique sibling name ----
    Node* first = editor.AddNode("");
    GE_CHECK_NOT_NULL(first);
    GE_CHECK_EQ(first->Name(), std::string("Node"));
    GE_CHECK_EQ(first->Parent(), scene.Root());
    GE_CHECK_EQ(scene.NodeCount(), static_cast<size_t>(2));
    GE_CHECK_EQ(stack.UndoCount(), static_cast<size_t>(1));
    GE_CHECK(editor.SelectedNode() == first);
    Node* second = editor.AddNode("");
    GE_CHECK_NOT_NULL(second);
    GE_CHECK_EQ(second->Name(), std::string("Node2"));
    GE_CHECK_EQ(scene.NodeCount(), static_cast<size_t>(3));
    Node* player = editor.AddNode("Player");
    GE_CHECK_NOT_NULL(player);
    GE_CHECK_EQ(player->Name(), std::string("Player"));
    const Uid playerUid = player->Id();

    // ---- rename ----
    GE_CHECK_FALSE(editor.RenameNode(player, "Player")); // unchanged rejected
    GE_CHECK_FALSE(editor.RenameNode(player, ""));       // empty rejected
    GE_CHECK(editor.RenameNode(player, "Hero"));
    GE_CHECK_EQ(player->Name(), std::string("Hero"));
    GE_CHECK(stack.Undo());
    GE_CHECK_EQ(scene.FindNodeByUid(playerUid)->Name(), std::string("Player"));
    GE_CHECK(stack.Redo());
    GE_CHECK_EQ(scene.FindNodeByUid(playerUid)->Name(), std::string("Hero"));

    // ---- active flag & script path ----
    GE_CHECK(editor.SetNodeActive(player, false));
    GE_CHECK_FALSE(player->IsActiveSelf());
    GE_CHECK_FALSE(editor.SetNodeActive(player, false));
    GE_CHECK(editor.SetNodeScriptPath(player, "assets/scripts/player.gelua"));
    GE_CHECK_EQ(player->ScriptPath(), std::string("assets/scripts/player.gelua"));

    // ---- reparent: reject self / descendants / root ----
    Node* child = editor.AddNode("Child", player);
    GE_CHECK_NOT_NULL(child);
    GE_CHECK_EQ(child->Parent(), player);
    GE_CHECK_FALSE(editor.ReparentNode(scene.Root(), player));
    GE_CHECK_FALSE(editor.ReparentNode(player, player));
    GE_CHECK_FALSE(editor.ReparentNode(player, child)); // would create a cycle
    GE_CHECK(editor.ReparentNode(child, scene.Root(), 0));
    GE_CHECK_EQ(child->Parent(), scene.Root());
    GE_CHECK_EQ(child->IndexInParent(), 0);
    GE_CHECK(stack.Undo());
    GE_CHECK_EQ(child->Parent(), player);
    GE_CHECK(stack.Redo());
    GE_CHECK_EQ(child->Parent(), scene.Root());
    GE_CHECK(editor.ReparentNode(child, player)); // back under player for removal test
    GE_CHECK_EQ(child->Parent(), player);
    const Uid childUid = child->Id();

    // ---- remove subtree + undo restores the same nodes & uids ----
    editor.SelectSingle(player);
    GE_CHECK(editor.RemoveNode(player));
    GE_CHECK_NULL(scene.FindNodeByUid(playerUid));
    GE_CHECK_NULL(scene.FindNodeByUid(childUid));
    GE_CHECK_EQ(scene.NodeCount(), static_cast<size_t>(3)); // root + Node + Node2
    GE_CHECK(editor.SelectedNode() == nullptr);             // selection entry became stale
    GE_CHECK_FALSE(editor.RemoveNode(scene.Root()));        // root cannot be removed
    GE_CHECK(stack.Undo());
    Node* restored = scene.FindNodeByUid(playerUid);
    GE_CHECK_NOT_NULL(restored);
    GE_CHECK_EQ(restored->Name(), std::string("Hero"));
    GE_CHECK(scene.FindNodeByUid(childUid) != nullptr);
    GE_CHECK_EQ(scene.FindNodeByUid(childUid)->Parent(), restored);
    GE_CHECK_EQ(scene.NodeCount(), static_cast<size_t>(5));
    GE_CHECK(stack.Redo());
    GE_CHECK_NULL(scene.FindNodeByUid(playerUid));

    // ---- delete selected handles multiple selections ----
    editor.SelectMultiple({first, second});
    GE_CHECK_EQ(editor.SelectedNodes().size(), static_cast<size_t>(2));
    editor.DeleteSelected();
    GE_CHECK(editor.SelectedNodes().empty());
    GE_CHECK_EQ(scene.NodeCount(), static_cast<size_t>(1)); // only root remains
}

GE_TEST(scene_editor, components_and_property_commands) {
    Scene scene("Components");
    UndoStack stack;
    SceneEditor editor;
    editor.SetUndoStack(&stack);
    editor.SetScene(&scene);
    Node* actor = editor.AddNode("Actor");
    GE_CHECK_NOT_NULL(actor);

    // Component registry exposes built-ins and supports applying JSON onto a live component.
    const std::vector<std::string> names = ComponentRegistry::Get().Names();
    GE_CHECK(std::find(names.begin(), names.end(), "SpriteComponent") != names.end());
    GE_CHECK(std::find(names.begin(), names.end(), "RigidBody2DComponent") != names.end());

    // ---- add / edit / undo / redo component ----
    GE_CHECK_FALSE(editor.AddComponent(actor, "NoSuchComponent"));
    GE_CHECK(editor.AddComponent(actor, "SpriteComponent"));
    GE_CHECK_EQ(actor->Components().size(), static_cast<size_t>(1));
    Component* comp = actor->Components()[0].get();
    GE_CHECK_NOT_NULL(comp);
    auto* sprite = dynamic_cast<SpriteComponent*>(comp);
    GE_CHECK_NOT_NULL(sprite);

    // Simulate an inspector edit: snapshot before, mutate live, record after.
    const nlohmann::json before = ComponentRegistry::Get().ToJson(*comp);
    sprite->size = Vec2{2.5f, 1.5f};
    sprite->color = Vec4{1.0f, 0.5f, 0.25f, 1.0f};
    sprite->visible = false;
    const nlohmann::json after = ComponentRegistry::Get().ToJson(*comp);
    GE_CHECK_FALSE(editor.ApplyComponentJson(actor, comp, before, before, "No-op")); // unchanged
    GE_CHECK(editor.ApplyComponentJson(actor, comp, before, after, "Edit Sprite"));
    GE_CHECK_FALSE(editor.CommitTransforms({}, {}, "Empty"));
    GE_CHECK(stack.Undo());
    Component* undone = actor->Components()[0].get();
    auto* undoneSprite = dynamic_cast<SpriteComponent*>(undone);
    GE_CHECK_NOT_NULL(undoneSprite);
    GE_CHECK_NEAR(undoneSprite->size.x, 0.0f, 1e-6f); // before snapshot (default size)
    GE_CHECK(undoneSprite->visible);
    // Redo restores the edited snapshot.
    GE_CHECK(stack.Redo());
    auto* redoneSprite = dynamic_cast<SpriteComponent*>(actor->Components()[0].get());
    GE_CHECK_NOT_NULL(redoneSprite);
    GE_CHECK_NEAR(redoneSprite->size.x, 2.5f, 1e-6f);
    GE_CHECK_FALSE(redoneSprite->visible);
    // Remove component and undo restores it from the JSON snapshot.
    GE_CHECK(editor.RemoveComponent(actor, redoneSprite));
    GE_CHECK(actor->Components().empty());
    GE_CHECK(stack.Undo());
    GE_CHECK_EQ(actor->Components().size(), static_cast<size_t>(1));
    auto* restored = dynamic_cast<SpriteComponent*>(actor->Components()[0].get());
    GE_CHECK_NOT_NULL(restored);
    GE_CHECK_NEAR(restored->size.x, 2.5f, 1e-6f);
}

GE_TEST(scene_editor, component_undo_redo_full_roundtrip) {
    Scene scene("Components2");
    UndoStack stack;
    SceneEditor editor;
    editor.SetUndoStack(&stack);
    editor.SetScene(&scene);
    Node* actor = editor.AddNode("Actor");
    GE_CHECK(editor.AddComponent(actor, "SpriteComponent"));
    Component* comp = actor->Components()[0].get();
    auto* sprite = dynamic_cast<SpriteComponent*>(comp);
    GE_CHECK_NOT_NULL(sprite);
    GE_CHECK_NEAR(sprite->size.x, 0.0f, 1e-6f);

    const nlohmann::json before = ComponentRegistry::Get().ToJson(*comp);
    sprite->size = Vec2{2.5f, 1.5f};
    sprite->color = Vec4{1.0f, 0.5f, 0.25f, 1.0f};
    sprite->visible = false;
    const nlohmann::json after = ComponentRegistry::Get().ToJson(*comp);
    GE_CHECK(editor.ApplyComponentJson(actor, comp, before, after, "Edit Sprite"));

    // Undo -> before snapshot restored on the live component.
    GE_CHECK(stack.Undo());
    auto* s1 = dynamic_cast<SpriteComponent*>(actor->Components()[0].get());
    GE_CHECK_NOT_NULL(s1);
    GE_CHECK_NEAR(s1->size.x, 0.0f, 1e-6f);
    GE_CHECK(s1->visible);
    // Redo -> after snapshot restored.
    GE_CHECK(stack.Redo());
    auto* s2 = dynamic_cast<SpriteComponent*>(actor->Components()[0].get());
    GE_CHECK_NOT_NULL(s2);
    GE_CHECK_NEAR(s2->size.x, 2.5f, 1e-6f);
    GE_CHECK_NEAR(s2->size.y, 1.5f, 1e-6f);
    GE_CHECK_FALSE(s2->visible);

    // ---- remove component + undo restores properties from JSON ----
    GE_CHECK(editor.RemoveComponent(actor, s2));
    GE_CHECK(actor->Components().empty());
    GE_CHECK(stack.Undo());
    GE_CHECK_EQ(actor->Components().size(), static_cast<size_t>(1));
    auto* restored = dynamic_cast<SpriteComponent*>(actor->Components()[0].get());
    GE_CHECK_NOT_NULL(restored);
    GE_CHECK_NEAR(restored->size.x, 2.5f, 1e-6f);
    GE_CHECK_FALSE(restored->visible);

    // ---- undo the add-component command destroys the component, redo recreates it ----
    // History: [AddNode, AddSprite, EditSprite, RemoveSprite]; RemoveSprite is already undone.
    GE_CHECK(stack.Undo()); // undo edit -> default sprite values
    GE_CHECK(stack.Undo()); // undo add component -> component destroyed
    GE_CHECK(actor->Components().empty());
    // Redo add + edit: component recreated and JSON edit re-applied by class index.
    GE_CHECK(stack.Redo());
    GE_CHECK(stack.Redo());
    GE_CHECK_EQ(actor->Components().size(), static_cast<size_t>(1));
    auto* redone = dynamic_cast<SpriteComponent*>(actor->Components()[0].get());
    GE_CHECK_NOT_NULL(redone);
    GE_CHECK_NEAR(redone->size.x, 2.5f, 1e-6f);
    GE_CHECK_FALSE(redone->visible);

    // ---- physics components can be added through the scene editor too ----
    GE_CHECK(editor.AddComponent(actor, "RigidBody2DComponent"));
    GE_CHECK(editor.AddComponent(actor, "BoxCollider2D"));
    GE_CHECK(actor->GetComponent<RigidBody2DComponent>() != nullptr);
    GE_CHECK(actor->GetComponent<BoxCollider2D>() != nullptr);
}

GE_TEST(scene_editor, selection_play_lock_and_viewport_math) {
    Scene scene("Viewport");
    UndoStack stack;
    SceneEditor editor;
    editor.SetUndoStack(&stack);
    editor.SetScene(&scene);
    EditorContext ctx;
    editor.SetContext(&ctx);

    // ---- viewport coordinate transforms roundtrip ----
    const ImVec2 canvasPos(0.0f, 0.0f);
    const ImVec2 canvasSize(800.0f, 600.0f);
    editor.ResetView();
    const Vec2 originScreen = editor.WorldToCanvas(Vec2{0.0f, 0.0f}, canvasPos, canvasSize);
    GE_CHECK_NEAR(originScreen.x, 400.0f, 1e-4f);
    GE_CHECK_NEAR(originScreen.y, 300.0f, 1e-4f);
    // +Y in world points up in screen space.
    const Vec2 upScreen = editor.WorldToCanvas(Vec2{0.0f, 1.0f}, canvasPos, canvasSize);
    GE_CHECK_NEAR(upScreen.x, 400.0f, 1e-4f);
    GE_CHECK_NEAR(upScreen.y, 300.0f - SceneEditor::kBasePixelsPerUnit, 1e-4f);
    editor.SetCameraPos(Vec2{2.0f, -3.0f});
    editor.SetZoom(2.0f);
    const Vec2 world = Vec2{4.5f, 1.25f};
    const Vec2 screen = editor.WorldToCanvas(world, canvasPos, canvasSize);
    const Vec2 back = editor.CanvasToWorld(ImVec2(screen.x, screen.y), canvasPos, canvasSize);
    GE_CHECK_NEAR(back.x, world.x, 1e-4f);
    GE_CHECK_NEAR(back.y, world.y, 1e-4f);
    editor.ResetView();

    // ---- hit testing & box selection ----
    Node* sprite = editor.AddNode("Sprite");
    sprite->SetPosition(Vec3{1.0f, 2.0f, 0.0f});
    GE_CHECK(editor.AddComponent(sprite, "SpriteComponent"));
    auto* sc = sprite->GetComponent<SpriteComponent>();
    sc->size = Vec2{2.0f, 2.0f}; // world bounds [-?] center (1,2) half (1,1)
    Node* marker = editor.AddNode("Marker");
    marker->SetPosition(Vec3{-3.0f, 1.0f, 0.0f});
    Node* other = editor.AddNode("Other");
    other->SetPosition(Vec3{5.0f, 5.0f, 0.0f});
    GE_CHECK(editor.HitTestWorld(Vec2{1.5f, 2.5f}) == sprite);
    GE_CHECK(editor.HitTestWorld(Vec2{-3.0f, 1.0f}) == marker);
    GE_CHECK(editor.HitTestWorld(Vec2{0.0f, 0.0f}) == nullptr); // inside sprite bounds? (0,0) is corner distance: |dx|=1<=1 & |dy|=2>1 -> miss
    // A point inside the sprite rect but way outside marker.
    GE_CHECK(editor.HitTestWorld(Vec2{1.9f, 2.9f}) == sprite);
    const std::vector<Node*> boxed = editor.BoxSelectWorld(Vec2{-4.0f, 0.0f}, Vec2{2.0f, 3.0f});
    GE_CHECK_EQ(boxed.size(), static_cast<size_t>(2));
    GE_CHECK(std::find(boxed.begin(), boxed.end(), sprite) != boxed.end());
    GE_CHECK(std::find(boxed.begin(), boxed.end(), marker) != boxed.end());

    // ---- transform commit as one undoable command ----
    const Transform before = sprite->LocalTransform();
    sprite->SetPosition(Vec3{1.75f, 2.25f, 0.0f});
    GE_CHECK(editor.CommitTransforms({sprite}, {before}, "Move Node"));
    GE_CHECK(stack.Undo());
    GE_CHECK_NEAR(sprite->Position().x, 1.0f, 1e-6f);
    GE_CHECK(stack.Redo());
    GE_CHECK_NEAR(sprite->Position().x, 1.75f, 1e-6f);
    // SetNodeTransform (used by API/tests) is undoable too.
    Transform target = sprite->LocalTransform();
    target.position = Vec3{-2.0f, -2.0f, 0.0f};
    GE_CHECK(editor.SetNodeTransform(sprite, target, "Set Transform"));
    GE_CHECK_NEAR(sprite->Position().x, -2.0f, 1e-6f);
    GE_CHECK(stack.Undo());
    GE_CHECK_NEAR(sprite->Position().x, 1.75f, 1e-6f);

    // ---- play mode locks editing ----
    ctx.playState = PlayState::Playing;
    GE_CHECK_FALSE(editor.IsEditable());
    GE_CHECK(editor.AddNode("Blocked") == nullptr);
    GE_CHECK_FALSE(editor.RenameNode(sprite, "Nope"));
    GE_CHECK_FALSE(editor.RemoveNode(marker));
    GE_CHECK_FALSE(editor.SetNodeActive(sprite, false));
    GE_CHECK_FALSE(editor.AddComponent(sprite, "CameraComponent"));
    ctx.playState = PlayState::Stopped;
    GE_CHECK(editor.IsEditable());

    // ---- selection is Uid based and survives scene reload hooks ----
    editor.SelectSingle(sprite);
    GE_CHECK(ctx.selectedNode == sprite);
    GE_CHECK(editor.IsSelected(sprite));
    editor.OnSceneReloaded();
    GE_CHECK(editor.SelectedNode() == nullptr);
    GE_CHECK(ctx.selectedNode == nullptr);
    editor.SelectMultiple({sprite, marker});
    GE_CHECK_EQ(editor.SelectedNodes().size(), static_cast<size_t>(2));
    editor.RemoveNode(sprite);
    editor.ValidateSelection();
    GE_CHECK_EQ(editor.SelectedNodes().size(), static_cast<size_t>(1));
    GE_CHECK(editor.SelectedNode() == marker);
    GE_CHECK(ctx.selectedNode == marker);
}
