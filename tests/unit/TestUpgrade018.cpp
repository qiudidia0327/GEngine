#include "GE_Test.h"

#include "ai/ToolRegistry.h"
#include "audio/AudioSystem.h"
#include "blueprint/BlueprintGraph.h"
#include "blueprint/BlueprintNodeRegistry.h"
#include "blueprint/BlueprintVM.h"
#include "build/BuildConfig.h"
#include "build/PakArchive.h"
#include "components/MeshComponent.h"
#include "components/SpriteAnimationComponent.h"
#include "components/SpriteComponent.h"
#include "core/Version.h"
#include "editor/scene_editor/Scene3DPicking.h"
#include "platform/FileSystem.h"
#include "platform/Paths.h"
#include "render/SpriteBatchRenderer.h"
#include "resource/ResourceManager.h"
#include "scene/Node.h"
#include "scene/Scene.h"
#include "scripting/LuaApiRegistry.h"
#include "scripting/LuaVM.h"

#include <cmath>
#include <string>
#include <vector>

using namespace ge;

namespace {

void TestSetInput(BlueprintGraph& g, const std::string& nodeId, const std::string& pinName,
                  const BlueprintValue& value) {
    BlueprintNode* n = g.FindNode(nodeId);
    GE_CHECK_NOT_NULL(n);
    BlueprintPin* p = n->FindInput(pinName);
    GE_CHECK_NOT_NULL(p);
    p->value = value;
}

float EvalFloat(BlueprintGraph& g, BlueprintVM& vm, const std::string& nodeId) {
    return vm.EvaluateOutput(g, nodeId, "result").AsFloat();
}

} // namespace

// ---- audio: voice pool cap + stealing, pause/resume, shared sample playback ----
GE_TEST(upgrade018, audio_voice_pool_pause_and_shared) {
    AudioSystem& audio = AudioSystem::Get();
    GE_CHECK(audio.Initialize(false));
    GE_CHECK_EQ(audio.MaxVoices(), AudioSystem::kDefaultMaxVoices);

    AudioData clip("pool_clip");
    clip.channels = 1;
    clip.sampleRate = 1000;
    clip.samples.assign(2000, 0.1f); // 2s: stays alive during the test

    audio.SetMaxVoices(3);
    GE_CHECK_EQ(audio.MaxVoices(), 3);
    const uint64_t h0 = audio.Play(clip, false, 1.0f);
    const uint64_t h1 = audio.Play(clip, false, 1.0f);
    const uint64_t h2 = audio.Play(clip, false, 1.0f);
    GE_CHECK_EQ(audio.ActiveSoundCount(), 3);

    // 4th voice steals the oldest playing voice.
    const uint64_t h3 = audio.Play(clip, false, 1.0f);
    GE_CHECK_GT(h3, static_cast<uint64_t>(0));
    GE_CHECK_EQ(audio.ActiveSoundCount(), 3);
    GE_CHECK_FALSE(audio.IsPlaying(h0));
    GE_CHECK(audio.IsPlaying(h1));
    GE_CHECK(audio.IsPlaying(h2));
    GE_CHECK(audio.IsPlaying(h3));

    // Pause freezes logical playback; Resume continues it.
    audio.Pause(h3);
    GE_CHECK(audio.IsPaused(h3));
    GE_CHECK_FALSE(audio.IsPlaying(h3));
    GE_CHECK(audio.IsPaused(h3));
    audio.Resume(h3);
    GE_CHECK_FALSE(audio.IsPaused(h3));
    GE_CHECK(audio.IsPlaying(h3));

    // Master volume accessors.
    audio.SetMasterVolume(0.25f);
    GE_CHECK_NEAR(audio.MasterVolume(), 0.25f, 1e-6f);

    // Shared playback reuses the sample buffer per cache key.
    audio.SetMaxVoices(AudioSystem::kDefaultMaxVoices);
    audio.StopAll();
    const uint64_t s1 = audio.PlayShared("sfx/hit.wav", clip, false, 1.0f);
    const uint64_t s2 = audio.PlayShared("sfx/hit.wav", clip, false, 0.5f);
    GE_CHECK_GT(s1, static_cast<uint64_t>(0));
    GE_CHECK_GT(s2, static_cast<uint64_t>(0));
    GE_CHECK_NE(s1, s2);
    GE_CHECK_EQ(audio.ActiveSoundCount(), 2);
    GE_CHECK(audio.IsPlaying(s1));
    GE_CHECK(audio.IsPlaying(s2));

    audio.StopAll();
    GE_CHECK_EQ(audio.ActiveSoundCount(), 0);
    audio.Shutdown();
}

// ---- .gepak: compressed write roundtrip + launch extraction cache stamp ----
GE_TEST(upgrade018, pak_compress_roundtrip_and_cache) {
    const std::string dir = fs::JoinPath(paths::BuildTmpDir(), "unit_pak018");
    fs::RemoveDirectoryRecursive(dir);
    fs::CreateDirectories(dir);

    const std::string pak = fs::JoinPath(dir, "assets.gepak");
    std::string big;
    big.reserve(20000);
    for (int i = 0; i < 2000; ++i) big += "frame-data-row-0123456789;";
    const std::string small = "tiny";

    std::vector<PakArchive::FileData> files;
    files.push_back({"data/big.txt", big});
    files.push_back({"data/small.txt", small});

    PakArchive::WriteOptions opts;
    opts.compress = true;
    ErrorCode err = ErrorCode::Ok;
    GE_CHECK(PakArchive::Write(pak, files, opts, &err));

    std::vector<PakArchive::Entry> entries;
    GE_CHECK(PakArchive::ReadIndex(pak, entries, &err));
    GE_CHECK_EQ(entries.size(), static_cast<size_t>(2));
    const bool supported = PakArchive::CompressSupported();
    for (const auto& entry : entries) {
        if (entry.path == "data/big.txt") {
            if (supported) {
                GE_CHECK(entry.compressed);
                GE_CHECK_EQ(entry.uncompressedSize, static_cast<uint64_t>(big.size()));
                GE_CHECK_LT(entry.size, entry.uncompressedSize);
            } else {
                GE_CHECK_FALSE(entry.compressed);
            }
        } else {
            // Tiny payload never shrinks enough -> stored raw.
            GE_CHECK_FALSE(entry.compressed);
        }
    }

    // Transparent decompression on read.
    std::string outBig;
    std::string outSmall;
    GE_CHECK(PakArchive::ReadFile(pak, "data/big.txt", outBig, &err));
    GE_CHECK_EQ(outBig, big);
    GE_CHECK(PakArchive::ReadFile(pak, "data/small.txt", outSmall, &err));
    GE_CHECK_EQ(outSmall, small);

    // Uncompressed mode stays byte-identical to the legacy layout.
    const std::string rawPak = fs::JoinPath(dir, "raw.gepak");
    GE_CHECK(PakArchive::Write(rawPak, files, &err));
    std::vector<PakArchive::Entry> rawEntries;
    GE_CHECK(PakArchive::ReadIndex(rawPak, rawEntries, &err));
    for (const auto& entry : rawEntries) GE_CHECK_FALSE(entry.compressed);
    std::string rawBig;
    GE_CHECK(PakArchive::ReadFile(rawPak, "data/big.txt", rawBig, &err));
    GE_CHECK_EQ(rawBig, big);

    // Extraction cache: first call extracts, second call reuses the stamped output dir.
    const std::string outDir = fs::JoinPath(dir, "extracted");
    size_t count = 0;
    bool extracted = false;
    GE_CHECK(PakArchive::ExtractAllCached(pak, outDir, &count, &extracted, &err));
    GE_CHECK(extracted);
    GE_CHECK_EQ(count, static_cast<size_t>(2));
    GE_CHECK(PakArchive::IsCacheUpToDate(pak, outDir));
    std::string extractedText;
    GE_CHECK(fs::ReadTextFile(fs::JoinPath(outDir, "data/big.txt"), extractedText));
    GE_CHECK_EQ(extractedText, big);

    count = 0;
    extracted = true;
    GE_CHECK(PakArchive::ExtractAllCached(pak, outDir, &count, &extracted, &err));
    GE_CHECK_FALSE(extracted);
    GE_CHECK_EQ(count, static_cast<size_t>(2));

    // A different (rewritten) pak invalidates the stamp.
    GE_CHECK(PakArchive::Write(pak, files, opts, &err));
    std::vector<PakArchive::FileData> more = files;
    more.push_back({"data/extra.txt", std::string(400, 'x')});
    GE_CHECK(PakArchive::Write(pak, more, opts, &err));
    GE_CHECK_FALSE(PakArchive::IsCacheUpToDate(pak, outDir));

    ResourceManager::Get().Shutdown();
    fs::RemoveDirectoryRecursive(dir);
}

// ---- BuildConfig: compress_pak flag roundtrip ----
GE_TEST(upgrade018, build_config_compress_pak_flag) {
    BuildConfig cfg = BuildConfig::Default("Demo");
    GE_CHECK(cfg.compressPak);

    const std::string text = BuildConfig::SaveToString(cfg);
    GE_CHECK(text.find("compress_pak") != std::string::npos);

    BuildConfig loaded;
    GE_CHECK(BuildConfig::LoadFromString(text, loaded));
    GE_CHECK(loaded.compressPak);

    cfg.compressPak = false;
    BuildConfig loadedOff;
    GE_CHECK(BuildConfig::LoadFromString(BuildConfig::SaveToString(cfg), loadedOff));
    GE_CHECK_FALSE(loadedOff.compressPak);

    // Legacy config without the key defaults to compression enabled.
    const std::string legacy = R"({"format_version":1,"name":"Old","start_scene":"assets/scenes/main.gescene"})";
    BuildConfig legacyCfg;
    GE_CHECK(BuildConfig::LoadFromString(legacy, legacyCfg));
    GE_CHECK(legacyCfg.compressPak);
}

// ---- SpriteAnimationComponent: frame sequencing, playback, loop/once, pause ----
GE_TEST(upgrade018, sprite_animation_playback) {
    const std::string dir = fs::JoinPath(paths::BuildTmpDir(), "unit_sprite_anim");
    fs::RemoveDirectoryRecursive(dir);
    fs::CreateDirectories(dir);
    ResourceManager& rm = ResourceManager::Get();
    rm.Shutdown();
    rm.Initialize(dir);

    const std::vector<std::string> seq =
        SpriteAnimationComponent::BuildFrameSequence("assets/run_", ".png", 0, 3);
    GE_CHECK_EQ(seq.size(), static_cast<size_t>(4));
    GE_CHECK_EQ(seq[0], std::string("assets/run_0.png"));
    GE_CHECK_EQ(seq[3], std::string("assets/run_3.png"));
    // Reversed bounds still produce an ascending sequence.
    GE_CHECK_EQ(SpriteAnimationComponent::BuildFrameSequence("f", ".png", 2, 0).size(),
                static_cast<size_t>(3));

    Scene scene("Anim");
    Node* node = scene.CreateNode("Hero");
    auto* sprite = node->AddComponent(std::make_unique<SpriteComponent>());
    auto* anim = node->AddComponent(std::make_unique<SpriteAnimationComponent>());
    GE_CHECK_NOT_NULL(sprite);
    GE_CHECK_NOT_NULL(anim);
    GE_CHECK_NOT_NULL(node->GetComponent<SpriteAnimationComponent>());
    anim->frames = seq;
    anim->fps = 10.0f;
    anim->loop = true;
    anim->startFrame = 0;
    anim->Play();
    GE_CHECK_EQ(anim->FrameCount(), 4);
    GE_CHECK_EQ(anim->CurrentFrame(), 0);
    GE_CHECK_EQ(sprite->texturePath, std::string("assets/run_0.png"));

    scene.Update(0.05f); // t = 0.05 -> frame 0
    GE_CHECK_EQ(anim->CurrentFrame(), 0);
    scene.Update(0.15f); // t = 0.20 -> frame 2
    GE_CHECK_EQ(anim->CurrentFrame(), 2);
    GE_CHECK_EQ(sprite->texturePath, std::string("assets/run_2.png"));

    // Looping wraps around.
    scene.Update(0.25f); // t = 0.45 -> frame 4 -> wraps to frame 0
    GE_CHECK_EQ(anim->CurrentFrame(), 0);
    GE_CHECK(anim->IsPlaying());

    // Pause freezes the clock; Resume continues.
    anim->SetFrame(1);
    GE_CHECK_EQ(anim->CurrentFrame(), 1);
    GE_CHECK_EQ(sprite->texturePath, std::string("assets/run_1.png"));
    anim->Pause();
    GE_CHECK_FALSE(anim->IsPlaying());
    scene.Update(0.2f);
    GE_CHECK_EQ(anim->CurrentFrame(), 1);
    anim->Resume();
    GE_CHECK(anim->IsPlaying());

    // Non-looping clip stops on the last frame.
    anim->loop = false;
    anim->Play();
    scene.Update(1.0f);
    GE_CHECK(anim->IsFinished());
    GE_CHECK_FALSE(anim->IsPlaying());
    GE_CHECK_EQ(anim->CurrentFrame(), 3);
    GE_CHECK_EQ(sprite->texturePath, std::string("assets/run_3.png"));

    // Stop resets to startFrame and Play restarts a finished clip.
    anim->Stop();
    GE_CHECK_FALSE(anim->IsFinished());
    GE_CHECK_EQ(anim->CurrentFrame(), 0);
    anim->Play();
    GE_CHECK(anim->IsPlaying());
    GE_CHECK_FALSE(anim->IsFinished());

    rm.Shutdown();
    fs::RemoveDirectoryRecursive(dir);
}

// ---- Lua: new API registry entries, version sync, timers ----
GE_TEST(upgrade018, lua_new_apis_and_timers) {
    LuaVM vm;
    GE_CHECK(vm.Initialize());

    const LuaApiRegistry& reg = LuaApiRegistry::Get();
    const char* required[] = {
        "ge.raycast",       "ge.mouse_delta",       "ge.mouse_wheel",
        "ge.is_mouse_pressed", "ge.set_mouse_captured", "ge.mouse_captured",
        "ge.text_input",    "ge.draw_text",         "ge.draw_rect",
        "ge.after",         "ge.every",             "ge.cancel_timer",
        "ge.spawn_prefab",  "ge.load_scene",        "ge.set_sound_volume",
        "ge.is_sound_playing", "ge.pause_sound",    "ge.resume_sound",
        "ge.is_sound_paused", "ge.set_master_volume", "ge.get_master_volume",
        "Node:get_sprite",  "Node:get_rigidbody",   "Node:get_collider",
        "Node:get_animation", "Node:world_position", "Node:set_world_position",
    };
    for (const char* name : required) {
        GE_CHECK_MSG(reg.Find(name) != nullptr, name);
    }

    // ge.version() tracks the single engine version constant.
    const std::string versionCheck = std::string("assert(ge.version() == '") + kEngineVersion + "')";
    GE_CHECK(vm.RunString(versionCheck, "=ver"));

    // One-shot timer fires once after its delay.
    GE_CHECK(vm.RunString("fired = 0; ge.after(0.05, function() fired = fired + 1 end)"));
    Scene scene("Timers");
    vm.UpdateScene(scene, 0.02f);
    GE_CHECK(vm.RunString("assert(fired == 0)"));
    vm.UpdateScene(scene, 0.05f);
    GE_CHECK(vm.RunString("assert(fired == 1)"));
    vm.UpdateScene(scene, 1.0f);
    GE_CHECK(vm.RunString("assert(fired == 1)"));

    // Repeating timer ticks every interval and can be cancelled.
    GE_CHECK(vm.RunString(
        "ticks = 0\n"
        "tickId = ge.every(0.05, function() ticks = ticks + 1 end)"));
    vm.UpdateScene(scene, 0.05f);
    vm.UpdateScene(scene, 0.05f);
    GE_CHECK(vm.RunString("assert(ticks == 2)"));
    GE_CHECK(vm.RunString("ge.cancel_timer(tickId)"));
    vm.UpdateScene(scene, 0.5f);
    GE_CHECK(vm.RunString("assert(ticks == 2)"));

    vm.Shutdown();
}

// ---- AI tool registry: new scene write tools build proposals ----
GE_TEST(upgrade018, ai_tools_delete_node_and_remove_component) {
    ai::ToolRegistry reg;
    reg.RegisterBuiltins();
    const ai::ToolRegistry::ToolEntry* del = reg.Find("scene.delete_node");
    GE_CHECK_NOT_NULL(del);
    GE_CHECK(del->write);
    GE_CHECK(del->requiresConfirmation);
    GE_CHECK(del->risk == ai::AiToolRisk::HighRisk);
    const ai::ToolRegistry::ToolEntry* rem = reg.Find("scene.remove_component");
    GE_CHECK_NOT_NULL(rem);
    GE_CHECK(rem->write);

    Scene scene("AI");
    Node* victim = scene.CreateNode("Victim");
    GE_CHECK_NOT_NULL(victim);
    ai::ToolCallContext ctx;
    ctx.scene = &scene;

    const ai::ToolExecutionResult okRes =
        reg.Call("scene.delete_node", {{"uid", victim->Id().ToString()}}, ctx);
    GE_CHECK(okRes.ok);
    GE_CHECK(okRes.producedProposal);
    GE_CHECK(okRes.proposal.highRisk);
    GE_CHECK_EQ(okRes.proposal.tool, std::string("scene.delete_node"));
    GE_CHECK_EQ(okRes.proposal.payload["uid"].get<std::string>(), victim->Id().ToString());

    // The scene root can never be deleted.
    const ai::ToolExecutionResult rootRes =
        reg.Call("scene.delete_node", {{"uid", scene.Root()->Id().ToString()}}, ctx);
    GE_CHECK_FALSE(rootRes.ok);

    // remove_component validates that the node owns the requested component.
    auto* mesh = victim->AddComponent(std::make_unique<MeshComponent>());
    GE_CHECK_NOT_NULL(mesh);
    const ai::ToolExecutionResult remOk =
        reg.Call("scene.remove_component",
                 {{"uid", victim->Id().ToString()}, {"component", "MeshComponent"}}, ctx);
    GE_CHECK(remOk.ok);
    GE_CHECK(remOk.producedProposal);
    const ai::ToolExecutionResult remMissing =
        reg.Call("scene.remove_component",
                 {{"uid", victim->Id().ToString()}, {"component", "CameraComponent"}}, ctx);
    GE_CHECK_FALSE(remMissing.ok);
}

// ---- Blueprint: new math / gameplay builtin nodes ----
GE_TEST(upgrade018, blueprint_new_builtin_nodes) {
    BlueprintNodeRegistry& reg = BlueprintNodeRegistry::Get();
    const char* nodes[] = {
        "math.sin",      "math.cos",      "math.sqrt",     "math.abs",
        "math.mod",      "math.clamp",    "input.key_down", "input.key_pressed",
        "input.mouse_down", "scene.get_position", "scene.set_position", "scene.set_active",
        "scene.is_active", "scene.instantiate", "audio.play", "audio.stop", "time.elapsed",
    };
    for (const char* name : nodes) GE_CHECK_MSG(reg.Has(name), name);

    BlueprintGraph g("ExtraMath");
    BlueprintVM vm;

    BlueprintNode* clampN = g.AddNode(reg.MakeNode("math.clamp"));
    TestSetInput(g, clampN->id, "value", BlueprintValue::Float(5.0));
    TestSetInput(g, clampN->id, "min", BlueprintValue::Float(0.0));
    TestSetInput(g, clampN->id, "max", BlueprintValue::Float(1.0));
    GE_CHECK_NEAR(EvalFloat(g, vm, clampN->id), 1.0, 1e-6);

    BlueprintNode* modN = g.AddNode(reg.MakeNode("math.mod"));
    TestSetInput(g, modN->id, "a", BlueprintValue::Float(7.5));
    TestSetInput(g, modN->id, "b", BlueprintValue::Float(2.0));
    GE_CHECK_NEAR(EvalFloat(g, vm, modN->id), 1.5, 1e-6);
    TestSetInput(g, modN->id, "b", BlueprintValue::Float(0.0));
    GE_CHECK_NEAR(EvalFloat(g, vm, modN->id), 0.0, 1e-6);

    BlueprintNode* sinN = g.AddNode(reg.MakeNode("math.sin"));
    TestSetInput(g, sinN->id, "a", BlueprintValue::Float(0.0));
    GE_CHECK_NEAR(EvalFloat(g, vm, sinN->id), 0.0, 1e-6);
    TestSetInput(g, sinN->id, "a", BlueprintValue::Float(1.57079632679));
    GE_CHECK_NEAR(EvalFloat(g, vm, sinN->id), 1.0, 1e-4);

    BlueprintNode* sqrtN = g.AddNode(reg.MakeNode("math.sqrt"));
    TestSetInput(g, sqrtN->id, "a", BlueprintValue::Float(9.0));
    GE_CHECK_NEAR(EvalFloat(g, vm, sqrtN->id), 3.0, 1e-6);
    TestSetInput(g, sqrtN->id, "a", BlueprintValue::Float(-4.0));
    GE_CHECK_NEAR(EvalFloat(g, vm, sqrtN->id), 0.0, 1e-6);

    BlueprintNode* absN = g.AddNode(reg.MakeNode("math.abs"));
    TestSetInput(g, absN->id, "a", BlueprintValue::Float(-2.5));
    GE_CHECK_NEAR(EvalFloat(g, vm, absN->id), 2.5, 1e-6);
}

// ---- 3D viewport picking math ----
GE_TEST(upgrade018, scene3d_picking_math) {
    using namespace ge::editor;
    float t = 0.0f;
    GE_CHECK(RayIntersectsAABB(Vec3{0, 0, 5}, Vec3{0, 0, -1}, Vec3{-1, -1, -1}, Vec3{1, 1, 1}, t));
    GE_CHECK_NEAR(t, 4.0f, 1e-5);
    GE_CHECK_FALSE(RayIntersectsAABB(Vec3{0, 0, 5}, Vec3{0, 0, 1}, Vec3{-1, -1, -1}, Vec3{1, 1, 1}, t));
    GE_CHECK_FALSE(RayIntersectsAABB(Vec3{5, 5, 5}, Vec3{0, 0, -1}, Vec3{-1, -1, -1}, Vec3{1, 1, 1}, t));
    // Ray starting inside the box exits through the far face.
    GE_CHECK(RayIntersectsAABB(Vec3{0, 0, 0}, Vec3{1, 0, 0}, Vec3{-1, -1, -1}, Vec3{1, 1, 1}, t));
    GE_CHECK_NEAR(t, 1.0f, 1e-5);

    const Mat4 view = Mat4::LookAt(Vec3{0, 0, 5}, Vec3{0, 0, 0}, Vec3{0, 1, 0});
    const Mat4 proj = Mat4::Perspective(1.0471976f, 1.0f, 0.1f, 100.0f);
    const Mat4 viewProj = proj * view;

    const Ray3D center = ScreenPointToRay(0.0f, 0.0f, viewProj);
    GE_CHECK_NEAR(center.direction.x, 0.0f, 1e-4);
    GE_CHECK_NEAR(center.direction.y, 0.0f, 1e-4);
    GE_CHECK_LT(center.direction.z, -0.99f);
    GE_CHECK_NEAR(center.origin.z, 4.9f, 1e-3);

    const Ray3D upperRight = ScreenPointToRay(0.5f, 0.5f, viewProj);
    GE_CHECK_GT(upperRight.direction.x, 0.1f);
    GE_CHECK_GT(upperRight.direction.y, 0.1f);
    GE_CHECK_LT(upperRight.direction.z, -0.5f);
    GE_CHECK_NEAR(upperRight.direction.LengthSquared(), 1.0f, 1e-4);
}

// ---- 3D viewport picking against real scene meshes ----
GE_TEST(upgrade018, scene3d_pick_node) {
    using namespace ge::editor;
    const std::string dir = fs::JoinPath(paths::BuildTmpDir(), "unit_pick3d");
    fs::RemoveDirectoryRecursive(dir);
    fs::CreateDirectories(dir);

    // Unit cube OBJ (-1..1).
    const std::string obj =
        "v -1 -1 -1\nv 1 -1 -1\nv 1 1 -1\nv -1 1 -1\n"
        "v -1 -1 1\nv 1 -1 1\nv 1 1 1\nv -1 1 1\n"
        "f 1 2 3\nf 1 3 4\nf 5 6 7\nf 5 7 8\nf 2 6 7\nf 2 7 3\n"
        "f 1 5 8\nf 1 8 4\nf 4 3 7\nf 4 7 8\nf 1 2 6\nf 1 6 5\n";
    GE_CHECK(fs::WriteTextFile(fs::JoinPath(dir, "cube.obj"), obj));

    ResourceManager& rm = ResourceManager::Get();
    rm.Shutdown();
    rm.Initialize(dir);

    Scene scene("Pick");
    Node* nearCube = scene.CreateNode("NearCube");
    auto* nearMesh = nearCube->AddComponent(std::make_unique<MeshComponent>());
    nearMesh->meshPath = "cube.obj";
    nearCube->SetPosition(Vec3{0, 0, 3});

    Node* farCube = scene.CreateNode("FarCube");
    auto* farMesh = farCube->AddComponent(std::make_unique<MeshComponent>());
    farMesh->meshPath = "cube.obj";
    farCube->SetPosition(Vec3{0, 0, 0});

    Node* decorated = scene.CreateNode("NoMesh");
    decorated->SetPosition(Vec3{0, 0, 4});

    const Ray3D ray{Vec3{0, 0, 10}, Vec3{0, 0, -1}};
    float t = 0.0f;
    Node* hit = PickNode3D(scene, ray, &t);
    GE_CHECK(hit == nearCube);
    GE_CHECK_NEAR(t, 6.0f, 1e-3); // near cube: z in [2,4]

    // Inactive nodes are skipped.
    nearCube->SetActive(false);
    hit = PickNode3D(scene, ray, &t);
    GE_CHECK(hit == farCube);
    GE_CHECK_NEAR(t, 9.0f, 1e-3);
    nearCube->SetActive(true);

    // A ray that misses everything returns null.
    hit = PickNode3D(scene, Ray3D{Vec3{50, 50, 10}, Vec3{0, 0, -1}}, &t);
    GE_CHECK_NULL(hit);
    GE_CHECK_NEAR(t, 0.0f, 1e-6);

    // Scaled mesh is picked through its inverse world matrix (wide in X, thin in Y).
    Node* wide = scene.CreateNode("Wide");
    auto* wideMesh = wide->AddComponent(std::make_unique<MeshComponent>());
    wideMesh->meshPath = "cube.obj";
    wide->SetPosition(Vec3{20, 0, 0});
    wide->SetScale(Vec3{4.0f, 0.5f, 1.0f});
    hit = PickNode3D(scene, Ray3D{Vec3{20, 1.2f, 10}, Vec3{0, 0, -1}}, &t);
    GE_CHECK_NULL(hit); // outside the thin Y extent
    hit = PickNode3D(scene, Ray3D{Vec3{23, 0, 10}, Vec3{0, 0, -1}}, &t);
    GE_CHECK(hit == wide); // inside the wide X extent

    rm.Shutdown();
    fs::RemoveDirectoryRecursive(dir);
}

// ---- runtime 2D/HUD font + built-in version consistency ----
GE_TEST(upgrade018, sprite_batch_font_and_version) {
    GE_CHECK(SpriteBatchRenderer::HasBuiltinFont());
    GE_CHECK(std::string(kEngineVersion) != "");
    GE_CHECK(std::string(kEngineVersion).find("4.0") != std::string::npos);
}