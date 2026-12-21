#include "GE_Test.h"

#include "blueprint/BlueprintGraph.h"
#include "blueprint/BlueprintLuaInterop.h"
#include "blueprint/BlueprintNodeRegistry.h"
#include "blueprint/BlueprintSerializer.h"
#include "blueprint/BlueprintVM.h"
#include "components/BehaviorComponent.h"
#include "components/EventSheetComponent.h"
#include "platform/FileSystem.h"
#include "platform/Input.h"
#include "platform/Paths.h"
#include "scene/Node.h"
#include "scene/ProjectTemplate.h"
#include "scene/Scene.h"
#include "scene/Uid.h"
#include "scripting/LuaVM.h"

#include <memory>
#include <set>
#include <string>

using namespace ge;

namespace {

void SetPin(BlueprintGraph& g, const std::string& nodeId, const std::string& pinName,
            const BlueprintValue& value) {
    BlueprintNode* n = g.FindNode(nodeId);
    GE_CHECK_NOT_NULL(n);
    BlueprintPin* p = n->FindInput(pinName);
    GE_CHECK_NOT_NULL(p);
    p->value = value;
}

void LinkPins(BlueprintGraph& g, const std::string& from, const std::string& fromPin,
              const std::string& to, const std::string& toPin) {
    std::string why;
    GE_CHECK_MSG(g.AddLink({from, fromPin, to, toPin}, &why), why.c_str());
}

} // namespace

// Regression: BlueprintVM::m_steps used to accumulate across the whole lifetime of the VM, so
// any graph with a flow.update entry (or repeated delays) permanently stopped with
// "execution step budget exceeded" after 10000 total steps. The budget must reset each Update.
GE_TEST(audit, blueprint_step_budget_resets_every_update) {
    BlueprintNodeRegistry& reg = BlueprintNodeRegistry::Get();
    BlueprintGraph graph("TickCounter");
    graph.AddVariable({"count", PinType::Float, BlueprintValue::Float(0.0)});

    BlueprintNode* update = graph.AddNode(reg.MakeNode("flow.update"));
    BlueprintNode* setVar = graph.AddNode(reg.MakeNode("var.set"));
    BlueprintNode* getVar = graph.AddNode(reg.MakeNode("var.get"));
    BlueprintNode* one = graph.AddNode(reg.MakeNode("const.int"));
    BlueprintNode* add = graph.AddNode(reg.MakeNode("math.add"));

    SetPin(graph, setVar->id, "name", BlueprintValue::String("count"));
    SetPin(graph, getVar->id, "name", BlueprintValue::String("count"));
    SetPin(graph, one->id, "value", BlueprintValue::Float(1.0));

    LinkPins(graph, update->id, "then", setVar->id, "exec");
    LinkPins(graph, getVar->id, "value", add->id, "a");
    LinkPins(graph, one->id, "value", add->id, "b");
    LinkPins(graph, add->id, "result", setVar->id, "value");
    GE_CHECK(graph.Validate());

    BlueprintVM vm;
    vm.Start(graph);
    GE_CHECK(vm.IsRunning());
    // 6000 updates * 2 exec steps = 12000 steps, well past the old 10000 lifetime cap.
    for (int i = 0; i < 6000; ++i) vm.Update(0.016f);
    GE_CHECK(vm.IsRunning());
    GE_CHECK(vm.LastError().empty());
    GE_CHECK_NEAR(vm.GetVariable("count").AsFloat(), 6000.0f, 0.5f);
}

// Regression: Uid::Generate() used a fixed RNG seed, so every fresh process produced the exact
// same uid sequence and new nodes collided with uids saved in a previously loaded scene.
GE_TEST(audit, uid_seed_has_entropy) {
    const uint64_t legacySeed = 0x5EED1234ABCD9876ull;
    GE_CHECK(UidEntropySeed() != legacySeed);
    const uint64_t s1 = UidEntropySeed();
    const uint64_t s2 = UidEntropySeed();
    GE_CHECK(s1 != s2);

    std::set<std::string> seen;
    for (int i = 0; i < 2000; ++i) {
        const Uid uid = Uid::Generate();
        GE_CHECK(uid.IsValid());
        GE_CHECK(seen.insert(uid.ToString()).second);
    }
    // First uid the legacy fixed seed produced: must never show up again.
    GE_CHECK(seen.count("11eddd56-c6bb-4837-b72b-dd527e5280c8") == 0);
}

// Regression: ge.run_blueprint() only kept runs with pending delays, so a blueprint containing a
// flow.update node was dropped after the first Tick() and its per-frame logic never ran. Also
// Tick() iterated m_runs while Lua callbacks could append to it (iterator invalidation).
GE_TEST(audit, blueprint_interop_update_only_run_stays_alive) {
    const std::string dir = fs::JoinPath(paths::BuildTmpDir(), "unit_audit_bp_update");
    fs::RemoveDirectoryRecursive(dir);
    fs::CreateDirectories(dir);
    BlueprintNodeRegistry& reg = BlueprintNodeRegistry::Get();

    BlueprintGraph graph("TickBP");
    BlueprintNode* update = graph.AddNode(reg.MakeNode("flow.update"));
    BlueprintNode* print = graph.AddNode(reg.MakeNode("debug.print"));
    BlueprintNode* msg = graph.AddNode(reg.MakeNode("const.string"));
    SetPin(graph, msg->id, "value", BlueprintValue::String("tick"));
    LinkPins(graph, msg->id, "value", print->id, "message");
    LinkPins(graph, update->id, "then", print->id, "exec");
    GE_CHECK(graph.Validate());
    const std::string path = fs::JoinPath(dir, "tick.gebp");
    GE_CHECK(BlueprintSerializer::SaveToFile(graph, path));

    BlueprintLuaRuntime& rt = BlueprintLuaRuntime::Get();
    rt.Shutdown();
    rt.ClearPrintLog();
    GE_CHECK(rt.RunBlueprint(nullptr, path));
    GE_CHECK_EQ(rt.ActiveRunCount(), 1);
    GE_CHECK_EQ(rt.LastPrintLog().size(), static_cast<size_t>(0));

    rt.Tick(0.016f);
    GE_CHECK_EQ(rt.LastPrintLog().size(), static_cast<size_t>(1));
    GE_CHECK_EQ(rt.LastPrintLog()[0], std::string("tick"));
    GE_CHECK_EQ(rt.ActiveRunCount(), 1); // per-frame blueprint must stay alive across ticks

    rt.Tick(0.016f);
    GE_CHECK_EQ(rt.LastPrintLog().size(), static_cast<size_t>(2));
    GE_CHECK_EQ(rt.ActiveRunCount(), 1);

    rt.StopAll();
    GE_CHECK_EQ(rt.ActiveRunCount(), 0);
    rt.ClearPrintLog();
    rt.Shutdown();
    fs::RemoveDirectoryRecursive(dir);
}

// Regression: AddChild() on an already-parented node discarded the unique_ptr returned by the
// old parent's DetachChild, destroying the node while still owned twice; and detaching/reparenting
// left stale cached world matrices behind.
GE_TEST(audit, node_reparent_and_world_matrix_freshness) {
    Scene scene("S");
    Node* parent = scene.CreateNode("Parent");
    parent->SetPosition(Vec3{10.0f, 0.0f, 0.0f});
    Node* child = scene.CreateNode("Child", parent);
    child->SetPosition(Vec3{5.0f, 0.0f, 0.0f});
    GE_CHECK_NEAR(child->WorldPosition().x, 15.0f, 1e-4f);

    // Detach: the cached world matrix still contained the old parent's offset.
    std::unique_ptr<Node> detached = parent->DetachChild(child);
    GE_CHECK(detached != nullptr);
    GE_CHECK_NEAR(detached->WorldPosition().x, 5.0f, 1e-4f);

    // Re-attach to another parent: world position must follow the new parent.
    Node* other = scene.CreateNode("Other");
    other->SetPosition(Vec3{100.0f, 0.0f, 0.0f});
    Node* reattached = other->AddChild(std::move(detached));
    GE_CHECK(reattached != nullptr);
    GE_CHECK_NEAR(reattached->WorldPosition().x, 105.0f, 1e-4f);

    // Reparent through AddChild with a node that is still owned by its current parent.
    Node* a = scene.CreateNode("A");
    Node* b = scene.CreateNode("B");
    b->SetPosition(Vec3{100.0f, 0.0f, 0.0f});
    Node* c = scene.CreateNode("C", a);
    GE_CHECK(Node::IsAlive(c));
    std::unique_ptr<Node> borrowed(c); // simulates legacy misuse: non-owning pointer wrapped
    Node* moved = b->AddChild(std::move(borrowed));
    GE_CHECK(moved == c);
    GE_CHECK(Node::IsAlive(c));
    GE_CHECK_EQ(c->Parent(), b);
    GE_CHECK_EQ(scene.FindNodeByName("C"), c);
    GE_CHECK_EQ(b->FindChild("C"), c);
    GE_CHECK(a->FindChild("C") == nullptr);
    GE_CHECK_NEAR(c->WorldPosition().x, 100.0f, 1e-4f);

    // Destroyed nodes are no longer reported as alive.
    GE_CHECK(scene.DestroyNode(c));
    scene.Update(0.016f);
    GE_CHECK_FALSE(Node::IsAlive(c));
    GE_CHECK(Node::IsAlive(reattached));
}

// Regression: stale Node* handles kept in Lua variables crashed the engine (use-after-free)
// once the node was destroyed. Bindings must detect the dead handle, warn and return defaults.
GE_TEST(audit, lua_stale_node_handle_is_rejected) {
    Scene scene("S");
    LuaVM vm;
    GE_CHECK(vm.Initialize());
    vm.SetScene(&scene);

    GE_CHECK_MSG(vm.RunString("victim = ge.create_node('Victim')\n"
                              "victim:set_position(5, 6)\n",
                              "=stale_create"),
                 vm.LastError().c_str());
    GE_CHECK_MSG(vm.RunString("assert(ge.destroy_node(victim) == true)"), vm.LastError().c_str());
    scene.Update(0.016f);
    GE_CHECK(scene.FindNodeByName("Victim") == nullptr);

    const char* stale =
        "local nm = victim:name()\n"
        "assert(nm == '')\n"
        "assert(victim:uid() == '')\n"
        "local x, y, z = victim:position()\n"
        "assert(x == 0 and y == 0 and z == 0)\n"
        "local wx, wy, wz = victim:world_position()\n"
        "assert(wx == 0 and wy == 0 and wz == 0)\n"
        "victim:set_position(1, 2)\n"
        "victim:set_scale(3, 3, 3)\n"
        "victim:set_active(true)\n"
        "assert(victim:active() == false)\n"
        "assert(victim:is_active_in_hierarchy() == false)\n"
        "assert(victim:find_child('x') == nil)\n"
        "assert(victim:get_sprite() == nil)\n"
        "assert(ge.destroy_node(victim) == false)\n"
        "victim:add_child(ge.get_root())\n"
        "assert(ge.create_node('NewOne', victim) == nil)\n"
        "assert(victim:name() == '')\n";
    GE_CHECK_MSG(vm.RunString(stale, "=stale_use"), vm.LastError().c_str());
    // The live root is unaffected and still works.
    GE_CHECK_MSG(vm.RunString("local root = ge.get_root()\n"
                              "assert(root ~= nil and root:name() == 'S')\n"),
                 vm.LastError().c_str());
    vm.SetScene(nullptr);
    vm.Shutdown();
}

// Regression: chase/near computed distances from local Position(), giving wrong results when
// the actor lives under a parent with a transform offset.
GE_TEST(audit, behavior_and_sheet_use_world_positions) {
    // ---- BehaviorComponent chase ----
    {
        Scene scene("S");
        Node* parent = scene.CreateNode("Parent");
        parent->SetPosition(Vec3{100.0f, 0.0f, 0.0f});
        Node* player = scene.CreateNode("Player");
        player->SetPosition(Vec3{101.0f, 0.0f, 0.0f});
        Node* chaser = scene.CreateNode("Chaser", parent); // world (100,0,0)
        auto* chase = chaser->AddComponent(std::make_unique<BehaviorComponent>());
        chase->behavior = "chase";
        chase->speed = 10.0f;
        chase->stopDistance = 0.5f;
        chase->targetName = "Player";

        scene.Start();
        scene.Update(0.1f); // potential travel 1.0, clamped to dist 1.0 - stop 0.5 = 0.5
        GE_CHECK_NEAR(chaser->WorldPosition().x, 100.5f, 1e-3f);
        scene.Update(0.1f); // already at stop distance -> stays there
        GE_CHECK_NEAR(chaser->WorldPosition().x, 100.5f, 1e-3f);
    }
    // ---- EventSheetComponent near ----
    {
        Scene scene("S");
        Node* area = scene.CreateNode("Area");
        area->SetPosition(Vec3{100.0f, 0.0f, 0.0f});
        Node* hero = scene.CreateNode("Hero", area); // world (100,0,0), local (0,0,0)
        Node* target = scene.CreateNode("Target");
        target->SetPosition(Vec3{100.5f, 0.0f, 0.0f}); // world distance 0.5, local delta 100.5

        auto* sheet = hero->AddComponent(std::make_unique<EventSheetComponent>());
        SheetRule rule;
        rule.event = "near";
        rule.param = "Target";
        rule.value = 2.0f;
        SheetAction action;
        action.type = "set_active";
        action.target = "Hero";
        action.x = 0.0f; // deactivate
        rule.actions.push_back(action);
        sheet->rules.push_back(rule);

        scene.Start();
        scene.Update(0.016f);
        GE_CHECK_FALSE(hero->IsActiveSelf());
    }
}

// Regression: CreateProject only rejected destinations that contained files; a folder holding
// just empty subdirectories looked "empty" and got merged into instead of being rejected.
GE_TEST(audit, project_creation_rejects_destination_with_subdirectories) {
    if (ProjectTemplate::ListTemplates().empty()) return; // templates not available: skip
    const std::string base = fs::JoinPath(paths::BuildTmpDir(), "unit_audit_template");
    fs::RemoveDirectoryRecursive(base);
    fs::CreateDirectories(fs::JoinPath(base, "only_empty_subdir/nested"));

    const TemplateCreateResult rejected =
        ProjectTemplate::CreateProject("blank", "AuditProj", fs::JoinPath(base, "only_empty_subdir"));
    GE_CHECK_FALSE(rejected.ok);
    GE_CHECK(rejected.error == ErrorCode::FileWriteFailed);

    const std::string freshDest = fs::JoinPath(base, "fresh");
    const TemplateCreateResult created = ProjectTemplate::CreateProject("blank", "AuditProj", freshDest);
    GE_CHECK_MSG(created.ok, created.message.c_str());
    GE_CHECK(fs::Exists(fs::JoinPath(freshDest, "project.geproj")));
    fs::RemoveDirectoryRecursive(base);
}

// Regression: SDL_TEXTINPUT may deliver several UTF-8 codepoints in one event; only the first
// codepoint used to be decoded (Chinese IME commits / paste lost characters).
GE_TEST(audit, input_decodes_all_codepoints_of_text_event) {
    Input& in = Input::Get();
    in.Reset();
    in.BeginFrame();
    in.OnTextInputUtf8("\xE4\xB8\xAD" "A" "\xE6\x96\x87"); // 中A文
    GE_CHECK_EQ(in.TextInput(), std::string("\xE4\xB8\xAD" "A" "\xE6\x96\x87"));
    in.BeginFrame();
    // Truncated trailing sequence must not read past the terminator or emit garbage.
    in.OnTextInputUtf8("ab\xE4\xB8");
    GE_CHECK_EQ(in.TextInput(), std::string("ab"));
    in.BeginFrame();
    in.OnTextInputUtf8(nullptr);
    GE_CHECK(in.TextInput().empty());
    in.Reset();
}