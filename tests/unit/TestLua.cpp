#include "GE_Test.h"

#include "audio/AudioSystem.h"
#include "platform/FileSystem.h"
#include "platform/Input.h"
#include "platform/Paths.h"
#include "resource/ResourceManager.h"
#include "scene/Scene.h"
#include "scripting/LuaApiRegistry.h"
#include "scripting/LuaVM.h"

#include <cmath>
#include <string>
#include <vector>

using namespace ge;

namespace {

void WriteTestWav(const std::string& absPath, int sampleRate, int sampleCount) {
    std::vector<uint8_t> data;
    auto push32 = [&](uint32_t v) {
        data.push_back(static_cast<uint8_t>(v & 0xFF));
        data.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
        data.push_back(static_cast<uint8_t>((v >> 16) & 0xFF));
        data.push_back(static_cast<uint8_t>((v >> 24) & 0xFF));
    };
    auto push16 = [&](uint16_t v) {
        data.push_back(static_cast<uint8_t>(v & 0xFF));
        data.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
    };
    auto pushStr = [&](const char* s) {
        for (int i = 0; i < 4; ++i) data.push_back(static_cast<uint8_t>(s[i]));
    };
    const uint32_t dataBytes = static_cast<uint32_t>(sampleCount * 2);
    pushStr("RIFF");
    push32(36 + dataBytes);
    pushStr("WAVE");
    pushStr("fmt ");
    push32(16);
    push16(1);
    push16(1);
    push32(static_cast<uint32_t>(sampleRate));
    push32(static_cast<uint32_t>(sampleRate * 2));
    push16(2);
    push16(16);
    pushStr("data");
    push32(dataBytes);
    for (int i = 0; i < sampleCount; ++i) {
        const double t = static_cast<double>(i) / sampleRate;
        const int16_t s = static_cast<int16_t>(std::sin(2.0 * 3.14159265358979 * 440.0 * t) * 6000.0);
        push16(static_cast<uint16_t>(s));
    }
    GE_CHECK(fs::WriteBinaryFile(absPath, data));
}

} // namespace

GE_TEST(lua, math_54_compat_shims) {
    LuaVM vm;
    GE_CHECK(vm.Initialize());
    GE_CHECK(vm.RunString(R"(
        assert(math.atan2 and math.pow and math.log10 and math.ldexp and math.mod)
        assert(math.cosh and math.sinh and math.tanh)
        assert(math.abs(math.atan2(1, 1) - math.pi / 4) < 1e-9)
        assert(math.abs(math.atan2(-1, -1) + 3 * math.pi / 4) < 1e-9)
        assert(math.abs(math.pow(2, 10) - 1024) < 1e-9)
        assert(math.abs(math.log10(1000) - 3) < 1e-9)
        assert(math.abs(math.ldexp(1.5, 3) - 12) < 1e-9)
        assert(math.abs(math.cosh(0) - 1) < 1e-9)
        assert(math.abs(math.sinh(0)) < 1e-9)
        assert(math.abs(math.tanh(0)) < 1e-9)
        assert(math.abs(math.mod(7.5, 2.0) - 1.5) < 1e-9)
        local a, b, c = unpack({4, 5, 6})
        assert(a == 4 and b == 5 and c == 6)
    )"));
}

GE_TEST(lua, utf8_bom_is_tolerated) {
    LuaVM vm;
    GE_CHECK(vm.Initialize());
    GE_CHECK(vm.RunString("\xEF\xBB\xBF" "bomValue = 7", "=bom"));
    GE_CHECK(vm.RunString("assert(bomValue == 7)"));
    int line = 0;
    std::string err;
    GE_CHECK(vm.CheckSyntax("\xEF\xBB\xBF" "return 1", "=bom_check", line, err));
}

GE_TEST(lua, error_isolation_and_registry) {
    LuaVM vm;
    GE_CHECK(vm.Initialize());
    GE_CHECK(vm.IsInitialized());

    GE_CHECK(vm.RunString("x = 1 + 1"));
    GE_CHECK(vm.RunString("assert(x == 2)"));

    // Syntax error: reported with chunk name, VM stays alive.
    GE_CHECK_FALSE(vm.RunString("this is not lua", "=bad"));
    GE_CHECK(vm.LastError().find("bad") != std::string::npos);

    // Runtime error: caught, logged, VM still usable.
    GE_CHECK_FALSE(vm.RunString("error('boom')", "=rt"));
    GE_CHECK(vm.LastError().find("boom") != std::string::npos);
    GE_CHECK(vm.RunString("y = 42"));
    GE_CHECK(vm.RunString("assert(y == 42)"));

    // Dangerous os functions were sandboxed away.
    GE_CHECK_FALSE(vm.RunString("os.execute('echo hi')"));
    GE_CHECK_FALSE(vm.RunString("os.exit(1)"));

    // ---- API registry is enumerable (single source for docs / autocomplete / AI) ----
    const LuaApiRegistry& reg = LuaApiRegistry::Get();
    GE_CHECK_GT(static_cast<int>(reg.All().size()), 15);
    GE_CHECK_NOT_NULL(reg.Find("ge.log"));
    GE_CHECK_NOT_NULL(reg.Find("ge.create_node"));
    GE_CHECK_NOT_NULL(reg.Find("ge.is_key_down"));
    GE_CHECK_NOT_NULL(reg.Find("ge.play_sound"));
    GE_CHECK_NOT_NULL(reg.Find("Node:set_position"));
    GE_CHECK_FALSE(reg.ByCategory("scene").empty());
    GE_CHECK_FALSE(reg.ByCategory("input").empty());
    GE_CHECK_FALSE(reg.Search("position").empty());
    GE_CHECK(reg.Search("zzz_no_such_symbol").empty());
    const LuaApiFunction* deprecated = reg.Find("ge.isKeyDown");
    GE_CHECK_NOT_NULL(deprecated);
    GE_CHECK(deprecated->deprecated);
    GE_CHECK_FALSE(deprecated->deprecation.empty());
    const nlohmann::json doc = reg.ToJson();
    GE_CHECK_EQ(doc["api_version"].get<std::string>(), std::string("1.0"));
    GE_CHECK(doc["categories"].contains("scene"));
    GE_CHECK(doc["categories"].contains("node"));

    // Export the registry snapshot consumed by scripts/gen_lua_docs.py (docs/lua_api.md).
    const std::string registryPath = fs::JoinPath(paths::EngineRoot(), "docs/lua_api_registry.json");
    GE_CHECK(fs::WriteTextFile(registryPath, doc.dump(2)));
    GE_CHECK(fs::Exists(registryPath));

    vm.Shutdown();
    GE_CHECK_FALSE(vm.IsInitialized());
}

GE_TEST(lua, create_and_modify_nodes) {
    Scene scene("Main");
    LuaVM vm;
    GE_CHECK(vm.Initialize());
    vm.SetScene(&scene);

    const char* script =
        "local root = ge.get_root()\n"
        "local n = ge.create_node('LuaNode', root)\n"
        "n:set_position(3, 4, 0)\n"
        "n:set_rotation(0, 30, 45)\n"
        "n:set_scale(2, 2, 1)\n"
        "local child = ge.create_node('Child', n)\n"
        "child:set_position(1, -1)\n"
        "assert(n:name() == 'LuaNode')\n"
        "local px, py, pz = n:position()\n"
        "assert(px == 3 and py == 4 and pz == 0)\n"
        "assert(type(n:uid()) == 'string' and #n:uid() == 36)\n"
        "local found = ge.find_node('Child')\n"
        "assert(found ~= nil and found:name() == 'Child')\n"
        "found:set_name('Renamed')\n"
        "assert(ge.node_count() == 3)\n"
        "assert(n:find_child('Renamed') ~= nil)\n"
        "n:set_active(false)\n"
        "assert(n:active() == false and n:is_active_in_hierarchy() == false)\n"
        "n:set_active(true)\n";
    GE_CHECK_MSG(vm.RunString(script, "=scene"), vm.LastError().c_str());

    Node* n = scene.FindNodeByName("LuaNode");
    GE_CHECK_NOT_NULL(n);
    GE_CHECK_NEAR(n->Position().x, 3.0f, 1e-5f);
    GE_CHECK_NEAR(n->Position().y, 4.0f, 1e-5f);
    GE_CHECK_NEAR(n->RotationEuler().y, 30.0f, 1e-5f);
    GE_CHECK_NEAR(n->RotationEuler().z, 45.0f, 1e-5f);
    GE_CHECK_NEAR(n->Scale().x, 2.0f, 1e-5f);
    GE_CHECK(n->IsActiveSelf());

    Node* child = scene.FindNodeByName("Renamed");
    GE_CHECK_NOT_NULL(child);
    GE_CHECK_EQ(child->Parent(), n);
    GE_CHECK_NEAR(child->Position().x, 1.0f, 1e-5f);
    GE_CHECK_NEAR(child->Position().y, -1.0f, 1e-5f);
    GE_CHECK_NEAR(child->Position().z, 0.0f, 1e-5f); // z optional: preserved

    // Reparenting via Node:add_child.
    GE_CHECK(vm.RunString(
        "local a = ge.create_node('A')\n"
        "local b = ge.create_node('B')\n"
        "assert(b:add_child(a) == true)\n"
        "assert(ge.find_node('A'):is_active_in_hierarchy() == true)\n",
        "=reparent"));
    Node* a = scene.FindNodeByName("A");
    Node* b = scene.FindNodeByName("B");
    GE_CHECK_NOT_NULL(a);
    GE_CHECK_NOT_NULL(b);
    GE_CHECK_EQ(a->Parent(), b);

    // Deferred destroy via Lua is processed at the end of Scene::Update.
    GE_CHECK_MSG(vm.RunString("assert(ge.destroy_node(ge.find_node('Renamed')) == true)", "=destroy"),
                 vm.LastError().c_str());
    scene.Update(0.016f);
    GE_CHECK_NULL(scene.FindNodeByName("Renamed"));
    GE_CHECK_NULL(scene.FindNodeByName("Child"));

    // Calling API without a scene is safe (warn + nil), never crashes.
    vm.SetScene(nullptr);
    GE_CHECK(vm.RunString("assert(ge.get_root() == nil)"));
    GE_CHECK(vm.RunString("assert(ge.create_node('Orphan') == nil)"));
    vm.Shutdown();
}

GE_TEST(lua, input_audio_and_deprecated_warning) {
    const std::string dir = fs::JoinPath(paths::BuildTmpDir(), "unit_lua_audio");
    fs::RemoveDirectoryRecursive(dir);
    fs::CreateDirectories(dir);
    WriteTestWav(fs::JoinPath(dir, "beep.wav"), 8000, 400);

    ResourceManager& rm = ResourceManager::Get();
    rm.Shutdown();
    rm.Initialize(dir);
    AudioSystem& audio = AudioSystem::Get();
    audio.Initialize(false); // silent mode

    Input& in = Input::Get();
    in.Reset();
    in.BeginFrame();
    in.OnKeyDown(Key::W);
    in.OnMouseMove(120.0f, 34.0f);
    in.OnMouseButton(MouseButton::Left, true);

    Scene scene("Main");
    LuaVM vm;
    GE_CHECK(vm.Initialize());
    vm.SetScene(&scene);

    const char* script =
        "assert(ge.is_key_down('W') == true)\n"
        "assert(ge.is_key_pressed('W') == true)\n"
        "assert(ge.is_key_released('W') == false)\n"
        "assert(ge.is_key_down('A') == false)\n"
        "local mx, my = ge.mouse_position()\n"
        "assert(mx == 120 and my == 34)\n"
        "assert(ge.is_mouse_down('left') == true)\n"
        "assert(ge.is_mouse_down('right') == false)\n"
        "local h = ge.play_sound('beep.wav', false, 0.5)\n"
        "assert(h > 0)\n"
        "ge.stop_sound(h)\n"
        "local h2 = ge.play_sound('beep.wav', true)\n"
        "assert(h2 > 0)\n";
    GE_CHECK_MSG(vm.RunString(script, "=input"), vm.LastError().c_str());
    GE_CHECK_EQ(audio.ActiveSoundCount(), 1); // only the looping h2 remains

    // Unknown key: warn + false, no crash.
    GE_CHECK(vm.RunString("assert(ge.is_key_down('NotAKey') == false)"));

    // Deprecated alias still works (and logs a deprecation warning).
    GE_CHECK_MSG(vm.RunString("assert(ge.isKeyDown('W') == true)", "=deprecated"),
                 vm.LastError().c_str());

    // Key state transitions visible to Lua.
    in.BeginFrame();
    in.OnKeyUp(Key::W);
    GE_CHECK(vm.RunString(
        "assert(ge.is_key_down('W') == false)\n"
        "assert(ge.is_key_released('W') == true)\n"
        "ge.stop_all_sounds()\n"));

    vm.Shutdown();
    audio.Shutdown();
    rm.Clear();
    in.Reset();
    fs::RemoveDirectoryRecursive(dir);
}

GE_TEST(lua, node_script_lifecycle_and_error_resilience) {
    const std::string dir = fs::JoinPath(paths::BuildTmpDir(), "unit_lua_scripts");
    fs::RemoveDirectoryRecursive(dir);
    fs::CreateDirectories(dir);
    GE_CHECK(fs::WriteTextFile(
        fs::JoinPath(dir, "mover.gelua"),
        "local count = 0\n"
        "function OnAwake(self)\n"
        "  count = 0\n"
        "end\n"
        "function OnStart(self)\n"
        "  ge.log('start ' .. self:name())\n"
        "end\n"
        "function OnFixedUpdate(self, fixedDt)\n"
        "  count = count + 1000\n"
        "end\n"
        "function OnUpdate(self, dt)\n"
        "  count = count + 1\n"
        "  local x, y, z = self:position()\n"
        "  self:set_position(x + dt, y, z)\n"
        "end\n"
        "function OnDestroy(self)\n"
        "  ge.create_node('DestroyMarker', ge.get_root())\n"
        "end\n"));
    GE_CHECK(fs::WriteTextFile(
        fs::JoinPath(dir, "broken.gelua"),
        "function OnUpdate(self, dt)\n"
        "  error('intentional failure')\n"
        "end\n"));
    GE_CHECK(fs::WriteTextFile(
        fs::JoinPath(dir, "syntax_error.gelua"),
        "function OnUpdate(self, dt)\n"
        "  this is not valid lua !!!\n"
        "end\n"));

    ResourceManager& rm = ResourceManager::Get();
    rm.Shutdown();
    rm.Initialize(dir);

    Scene scene("Main");
    Node* mover = scene.CreateNode("Mover");
    mover->SetScriptPath("mover.gelua");
    Node* broken = scene.CreateNode("Broken");
    broken->SetScriptPath("broken.gelua");
    Node* badSyntax = scene.CreateNode("BadSyntax");
    badSyntax->SetScriptPath("syntax_error.gelua");
    scene.CreateNode("NoScript");

    LuaVM vm;
    GE_CHECK(vm.Initialize());
    vm.SetScene(&scene);

    scene.Start();
    vm.StartScene(scene);
    // mover + broken have environments; badSyntax failed to compile (still marked started so no per-frame spam).
    GE_CHECK_EQ(vm.ScriptInstanceCount(), static_cast<uint64_t>(2));

    const float dt = 0.1f;
    for (int i = 0; i < 10; ++i) {
        scene.Update(dt);
        vm.FixedUpdateScene(scene, 0.02f);
        vm.UpdateScene(scene, dt);
    }
    // Mover moved by dt each frame; runtime error in broken.gelua is captured, not fatal.
    GE_CHECK_NEAR(mover->Position().x, 1.0f, 1e-3f);
    GE_CHECK(vm.LastError().find("intentional failure") != std::string::npos);
    GE_CHECK(vm.RunString("assert(1 + 1 == 2)"));
    GE_CHECK_NEAR(vm.ElapsedTime(), 1.0, 1e-4);
    GE_CHECK_NEAR(vm.LastDeltaTime(), dt, 1e-5f);

    // Reload only affects nodes bound to the given script.
    GE_CHECK_EQ(vm.ReloadScript("mover.gelua"), 1);
    GE_CHECK_EQ(vm.ReloadScript("no_such_script.gelua"), 0);

    // StopScene fires OnDestroy for scripted nodes (marker node created by mover).
    vm.StopScene(scene);
    GE_CHECK_NOT_NULL(scene.FindNodeByName("DestroyMarker"));
    GE_CHECK_EQ(vm.ScriptInstanceCount(), static_cast<uint64_t>(0));

    // Running a script for a node with a missing script file fails gracefully.
    Node* lost = scene.CreateNode("Lost");
    lost->SetScriptPath("missing_script.gelua");
    GE_CHECK_FALSE(vm.RunNodeScript(lost));
    GE_CHECK(vm.LastError().find("not found") != std::string::npos);

    vm.Shutdown();
    rm.Clear();
    scene.Clear();
    fs::RemoveDirectoryRecursive(dir);
}

GE_TEST(lua, spawning_siblings_from_update_is_safe) {
    // Regression: TraverseActive used to range-for over node->Children(). A script hook on a
    // child that calls ge.create_node(..., root) pushes into the root's vector while the root's
    // loop is still iterating it -> reallocation invalidated the loop iterators (UB / crash).
    const std::string dir = fs::JoinPath(paths::BuildTmpDir(), "unit_lua_spawn");
    fs::RemoveDirectoryRecursive(dir);
    fs::CreateDirectories(dir);
    GE_CHECK(fs::WriteTextFile(
        fs::JoinPath(dir, "spawner.gelua"),
        "spawned = 0\n"
        "function OnUpdate(self, dt)\n"
        "  if spawned < 32 then\n"
        "    spawned = spawned + 1\n"
        "    local n = ge.create_node('Spawn' .. spawned, ge.get_root())\n"
        "    n:set_position(spawned, 0, 0)\n"
        "  end\n"
        "end\n"));

    ResourceManager& rm = ResourceManager::Get();
    rm.Shutdown();
    rm.Initialize(dir);

    Scene scene("Main");
    Node* spawner = scene.CreateNode("Spawner");
    spawner->SetScriptPath("spawner.gelua");

    LuaVM vm;
    GE_CHECK(vm.Initialize());
    vm.SetScene(&scene);
    scene.Start();
    vm.StartScene(scene);
    for (int i = 0; i < 40; ++i) {
        scene.Update(0.016f);
        vm.UpdateScene(scene, 0.016f);
    }
    GE_CHECK_NOT_NULL(scene.FindNodeByName("Spawn32"));
    GE_CHECK_NOT_NULL(scene.FindNodeByName("Spawn1"));

    vm.Shutdown();
    rm.Clear();
    scene.Clear();
    fs::RemoveDirectoryRecursive(dir);
}
