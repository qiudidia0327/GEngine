#include "GE_Test.h"

#include "blueprint/BlueprintModule.h"
#include "blueprint/BlueprintSerializer.h"
#include "blueprint/BlueprintVM.h"
#include "components/CameraComponent.h"
#include "components/Collider2D.h"
#include "components/MeshComponent.h"
#include "components/SpriteComponent.h"
#include "core/Application.h"
#include "platform/FileSystem.h"
#include "platform/Input.h"
#include "platform/Paths.h"
#include "resource/ResourceManager.h"
#include "scene/Node.h"
#include "scene/SceneModule.h"
#include "scene/Prefab.h"
#include "scene/ProjectTemplate.h"
#include "scene/Scene.h"
#include "scene/SceneSerializer.h"
#include "scene/Uid.h"
#include "scripting/LuaVM.h"
#include "scripting/ScriptModule.h"

#include <memory>
#include <set>
#include <string>
#include <vector>

using namespace ge;

namespace {

void CollectJsonUids(const nlohmann::json& j, std::vector<std::string>& out) {
    if (j.is_object()) {
        auto it = j.find("uid");
        if (it != j.end() && it->is_string()) out.push_back(it->get<std::string>());
        for (auto child = j.begin(); child != j.end(); ++child) CollectJsonUids(*child, out);
    } else if (j.is_array()) {
        for (const auto& element : j) CollectJsonUids(element, out);
    }
}

struct ProjectRootGuard {
    std::string previous;
    explicit ProjectRootGuard(const std::string& dir) : previous(paths::ProjectRoot()) {
        paths::SetProjectRoot(dir);
    }
    ~ProjectRootGuard() { paths::SetProjectRoot(previous); }
};

} // namespace

GE_TEST(templates, list_and_create_projects_from_templates) {
    const std::vector<ProjectTemplateInfo> templates = ProjectTemplate::ListTemplates();
    GE_CHECK_GE(templates.size(), static_cast<size_t>(2));
    GE_CHECK_EQ(templates.front().id, std::string("blank"));
    bool hasPlatformer = false;
    bool hasFps = false;
    for (const auto& t : templates) {
        if (t.id == "2d_platformer") hasPlatformer = true;
        if (t.id == "fps_target") hasFps = true;
        GE_CHECK(!t.description.empty());
    }
    GE_CHECK(hasPlatformer);
    GE_CHECK(hasFps);
    GE_CHECK_EQ(ProjectTemplate::SanitizeProjectDirName("My Cool Game!"),
                std::string("My_Cool_Game"));
    GE_CHECK_EQ(ProjectTemplate::SanitizeProjectDirName("  ???  "), std::string("project"));
    GE_CHECK_EQ(ProjectTemplate::SanitizeProjectDirName("level-2_test"), std::string("level-2_test"));

    const std::string rootDir = fs::JoinPath(paths::BuildTmpDir(), "unit_templates");
    fs::RemoveDirectoryRecursive(rootDir);

    // Unknown template is rejected.
    TemplateCreateResult bad =
        ProjectTemplate::CreateProject("no_such_template", "X", fs::JoinPath(rootDir, "bad"));
    GE_CHECK_FALSE(bad.ok);

    // Empty project name / destination are rejected.
    GE_CHECK_FALSE(ProjectTemplate::CreateProject("2d_platformer", "",
                                                  fs::JoinPath(rootDir, "noname"))
                       .ok);
    GE_CHECK_FALSE(ProjectTemplate::CreateProject("2d_platformer", "Name", "").ok);

    // ---- create a project from the 2d_platformer template ----
    TemplateCreateResult p = ProjectTemplate::CreateProject(
        "2d_platformer", "Neon Jumper", fs::JoinPath(rootDir, "platformer"));
    GE_CHECK_MSG(p.ok, p.message.c_str());
    GE_CHECK_EQ(p.projectName, std::string("Neon Jumper"));
    GE_CHECK_EQ(p.startScene, std::string("assets/scenes/main.gescene"));
    GE_CHECK(fs::Exists(fs::JoinPath(p.projectDir, "assets/scenes/main.gescene")));
    GE_CHECK(fs::Exists(fs::JoinPath(p.projectDir, "assets/scripts/player.gelua")));
    GE_CHECK(fs::Exists(fs::JoinPath(p.projectDir, "assets/prefabs/coin.geprefab")));

    // project.geproj rewritten with the new project name.
    std::string projText;
    GE_CHECK(fs::ReadTextFile(fs::JoinPath(p.projectDir, "project.geproj"), projText));
    const nlohmann::json projDoc = nlohmann::json::parse(projText, nullptr, false);
    GE_CHECK(projDoc.is_object());
    GE_CHECK_EQ(projDoc["name"].get<std::string>(), std::string("Neon Jumper"));
    GE_CHECK_EQ(projDoc["template"].get<std::string>(), std::string("2d_platformer"));
    GE_CHECK_EQ(projDoc["start_scene"].get<std::string>(), std::string("assets/scenes/main.gescene"));
    GE_CHECK_EQ(projDoc["format_version"].get<int>(), 1);

    // Scene Uids are regenerated: all valid, unique, and disjoint from the template source.
    auto readUids = [](const std::string& file, std::vector<std::string>& out) {
        std::string text;
        if (!fs::ReadTextFile(file, text)) return false;
        const nlohmann::json doc = nlohmann::json::parse(text, nullptr, false);
        if (doc.is_discarded()) return false;
        CollectJsonUids(doc, out);
        return true;
    };
    std::vector<std::string> srcUids;
    GE_CHECK(readUids(fs::JoinPath(paths::TemplatesDir(), "2d_platformer/assets/scenes/main.gescene"),
                      srcUids));
    std::vector<std::string> dstUids;
    GE_CHECK(readUids(fs::JoinPath(p.projectDir, "assets/scenes/main.gescene"), dstUids));
    GE_CHECK_GT(static_cast<int>(dstUids.size()), 5);
    GE_CHECK_EQ(srcUids.size(), dstUids.size());
    std::set<std::string> srcSet(srcUids.begin(), srcUids.end());
    std::set<std::string> dstSet(dstUids.begin(), dstUids.end());
    GE_CHECK_EQ(dstSet.size(), dstUids.size()); // unique
    for (const auto& uid : dstUids) {
        GE_CHECK(Uid::IsValidString(uid));
        GE_CHECK(srcSet.count(uid) == 0);
    }
    // Prefab Uids are regenerated as well.
    std::vector<std::string> srcPrefabUids;
    GE_CHECK(readUids(
        fs::JoinPath(paths::TemplatesDir(), "2d_platformer/assets/prefabs/coin.geprefab"),
        srcPrefabUids));
    std::vector<std::string> dstPrefabUids;
    GE_CHECK(readUids(fs::JoinPath(p.projectDir, "assets/prefabs/coin.geprefab"), dstPrefabUids));
    GE_CHECK_EQ(dstPrefabUids.size(), static_cast<size_t>(1));
    GE_CHECK(srcPrefabUids[0] != dstPrefabUids[0]);

    // Creating into a non-empty directory is rejected.
    TemplateCreateResult again =
        ProjectTemplate::CreateProject("2d_platformer", "Again", p.projectDir);
    GE_CHECK_FALSE(again.ok);

    // ---- create a project from the fps_target template ----
    TemplateCreateResult f = ProjectTemplate::CreateProject(
        "fps_target", "Sharp Shooter", fs::JoinPath(rootDir, "fps"));
    GE_CHECK_MSG(f.ok, f.message.c_str());
    GE_CHECK(fs::Exists(fs::JoinPath(f.projectDir, "assets/scenes/main.gescene")));
    GE_CHECK(fs::Exists(fs::JoinPath(f.projectDir, "assets/prefabs/target.geprefab")));
    GE_CHECK(fs::Exists(fs::JoinPath(f.projectDir, "assets/blueprints/on_target_hit.gebp")));
    GE_CHECK(fs::Exists(fs::JoinPath(f.projectDir, "assets/scripts/fps_controller.gelua")));
    GE_CHECK(fs::Exists(fs::JoinPath(f.projectDir, "assets/models/cube.obj")));
    GE_CHECK(fs::Exists(fs::JoinPath(f.projectDir, "assets/models/sphere.obj")));

    // ---- create a clean blank project without gameplay assets ----
    TemplateCreateResult b = ProjectTemplate::CreateProject(
        "blank", "Blank Project", fs::JoinPath(rootDir, "blank"));
    GE_CHECK_MSG(b.ok, b.message.c_str());
    GE_CHECK_EQ(b.projectName, std::string("Blank Project"));
    GE_CHECK_EQ(b.startScene, std::string("assets/scenes/main.gescene"));
    GE_CHECK(fs::Exists(fs::JoinPath(b.projectDir, "assets/scenes/main.gescene")));
    GE_CHECK_FALSE(fs::Exists(fs::JoinPath(b.projectDir, "assets/scripts")));
    GE_CHECK_FALSE(fs::Exists(fs::JoinPath(b.projectDir, "assets/prefabs")));
    fs::RemoveDirectoryRecursive(rootDir);
}

GE_TEST(templates, application_smoke_runs_project_start_scene) {
    const std::string rootDir = fs::JoinPath(paths::BuildTmpDir(), "unit_templates_app");
    fs::RemoveDirectoryRecursive(rootDir);
    TemplateCreateResult p = ProjectTemplate::CreateProject(
        "2d_platformer", "AppSmoke", fs::JoinPath(rootDir, "platformer"));
    GE_CHECK_MSG(p.ok, p.message.c_str());
    ProjectRootGuard rootGuard(p.projectDir);

    AppOptions opts;
    opts.headless = true;
    opts.smoke = true;
    opts.projectDir = p.projectDir;
    int rc = 1;
    {
        Application app(opts);
        RegisterDefaultEngineModules(app);
        RegisterScriptingModule(app);
        RegisterBlueprintModule(app);
        GE_CHECK(app.Initialize("GEEditor"));
        SceneModule* sceneModule = app.FindModule<SceneModule>();
        GE_CHECK_NOT_NULL(sceneModule);
        // The engine loads project.geproj -> start_scene (Main) instead of the default demo.
        GE_CHECK_EQ(sceneModule->GetScene().Name(), std::string("Main"));
        GE_CHECK_GT(sceneModule->GetScene().NodeCount(), static_cast<size_t>(5));
        GE_CHECK(!sceneModule->LoadedPath().empty());
        GE_CHECK(sceneModule->LoadedPath().find("main.gescene") != std::string::npos);
        rc = app.Run(); // headless --smoke: 60 frames with template Lua scripts running
    }
    GE_CHECK_EQ(rc, 0);
    fs::RemoveDirectoryRecursive(rootDir);
}

GE_TEST(templates, templates_run_headless_as_fixtures) {
    const std::string rootDir = fs::JoinPath(paths::BuildTmpDir(), "unit_templates_run");
    fs::RemoveDirectoryRecursive(rootDir);

    // ---- 2d_platformer: load scene, prefab, script and simulate frames/input ----
    {
        TemplateCreateResult p = ProjectTemplate::CreateProject(
            "2d_platformer", "PlatformerSmoke", fs::JoinPath(rootDir, "platformer"));
        GE_CHECK_MSG(p.ok, p.message.c_str());
        ProjectRootGuard rootGuard(p.projectDir);

        Scene scene("Loaded");
        ErrorCode err = ErrorCode::Ok;
        GE_CHECK(SceneSerializer::LoadFromFile(
            scene, fs::JoinPath(p.projectDir, p.startScene), &err));
        GE_CHECK_EQ(ToInt(err), ToInt(ErrorCode::Ok));
        GE_CHECK_GT(scene.NodeCount(), static_cast<size_t>(6));
        Node* player = scene.FindNodeByName("Player");
        GE_CHECK_NOT_NULL(player);
        GE_CHECK_EQ(player->ScriptPath(), std::string("assets/scripts/player.gelua"));
        Node* coin1 = scene.FindNodeByName("Coin1");
        GE_CHECK_NOT_NULL(coin1);
        GE_CHECK(Prefab::IsInstance(coin1));
        GE_CHECK(coin1->GetComponent<CircleCollider2D>() != nullptr);
        Node* ground = scene.FindNodeByName("Ground");
        GE_CHECK_NOT_NULL(ground);
        GE_CHECK(ground->GetComponent<BoxCollider2D>() != nullptr);

        // Coin prefab loads standalone and can be instantiated into the scene.
        std::unique_ptr<Node> coinPrefab;
        GE_CHECK(Prefab::LoadFromFile(
            coinPrefab, fs::JoinPath(p.projectDir, "assets/prefabs/coin.geprefab")));
        GE_CHECK_NOT_NULL(coinPrefab.get());
        GE_CHECK_EQ(coinPrefab->Name(), std::string("Coin"));

        // Run 60 headless frames with the template Lua controller; hold D to move right and
        // collect Coin1 at (1.5, 1.2).
        Input& input = Input::Get();
        input.Reset();
        LuaVM vm;
        GE_CHECK(vm.Initialize());
        vm.SetScene(&scene);
        scene.Start();
        vm.StartScene(scene);
        GE_CHECK_EQ(vm.ScriptInstanceCount(), static_cast<uint64_t>(1));
        for (int i = 0; i < 60; ++i) {
            input.BeginFrame();
            if (i == 0) input.OnKeyDown(Key::D);
            if (i == 10) input.OnKeyDown(Key::Space);
            scene.Update(1.0f / 60.0f);
            vm.UpdateScene(scene, 1.0f / 60.0f);
        }
        GE_CHECK(vm.LastError().empty());
        GE_CHECK_GT(player->Position().x, 1.0f);
        GE_CHECK_FALSE(coin1->IsActiveSelf()); // picked up by the Lua controller
        vm.StopScene(scene);
        vm.Shutdown();
        input.Reset();
    }

    // ---- fps_target: load scene, target prefab, camera FOV, blueprint event ----
    {
        TemplateCreateResult f = ProjectTemplate::CreateProject(
            "fps_target", "FpsSmoke", fs::JoinPath(rootDir, "fps"));
        GE_CHECK_MSG(f.ok, f.message.c_str());
        ProjectRootGuard rootGuard(f.projectDir);

        Scene scene("Loaded");
        ErrorCode err = ErrorCode::Ok;
        GE_CHECK(SceneSerializer::LoadFromFile(
            scene, fs::JoinPath(f.projectDir, f.startScene), &err));
        GE_CHECK_EQ(ToInt(err), ToInt(ErrorCode::Ok));
        Node* player = scene.FindNodeByName("Player");
        GE_CHECK_NOT_NULL(player);
        GE_CHECK_EQ(player->ScriptPath(), std::string("assets/scripts/fps_controller.gelua"));
        Node* cameraNode = scene.FindNodeByName("Camera3D");
        GE_CHECK_NOT_NULL(cameraNode);
        CameraComponent* camera = cameraNode->GetComponent<CameraComponent>();
        GE_CHECK_NOT_NULL(camera);
        GE_CHECK_FALSE(camera->orthographic);
        GE_CHECK_NEAR(camera->fovY, 75.0f, 1e-4f);
        Node* target = scene.FindNodeByName("Target1");
        GE_CHECK_NOT_NULL(target);
        GE_CHECK(Prefab::IsInstance(target));
        GE_CHECK(target->GetComponent<CircleCollider2D>() != nullptr);
        GE_CHECK(target->GetComponent<MeshComponent>() != nullptr);
        GE_CHECK(fs::Exists(fs::JoinPath(f.projectDir, "assets/models/sphere.obj")));

        // Target prefab loads standalone.
        std::unique_ptr<Node> targetPrefab;
        GE_CHECK(Prefab::LoadFromFile(
            targetPrefab, fs::JoinPath(f.projectDir, "assets/prefabs/target.geprefab")));
        GE_CHECK_NOT_NULL(targetPrefab.get());
        GE_CHECK_EQ(targetPrefab->Name(), std::string("Target"));

        // Blueprint scoring event: start -> hits = hits + 1 -> print(hits).
        BlueprintGraph bp;
        GE_CHECK(BlueprintSerializer::LoadFromFile(
            bp, fs::JoinPath(f.projectDir, "assets/blueprints/on_target_hit.gebp"), &err));
        GE_CHECK_EQ(ToInt(err), ToInt(ErrorCode::Ok));
        GE_CHECK_EQ(bp.Name(), std::string("on_target_hit"));
        GE_CHECK(bp.Validate());
        BlueprintVM bpVm;
        bpVm.Start(bp);
        GE_CHECK_EQ(bpVm.GetVariable("hits").AsInt(), static_cast<int64_t>(1));
        GE_CHECK_EQ(bpVm.PrintLog().size(), static_cast<size_t>(1));
        GE_CHECK_EQ(bpVm.PrintLog()[0], std::string("1"));

        // Run 30 headless frames with the template Lua controller; ArrowLeft turns the view.
        Input& input = Input::Get();
        input.Reset();
        LuaVM vm;
        GE_CHECK(vm.Initialize());
        vm.SetScene(&scene);
        scene.Start();
        vm.StartScene(scene);
        for (int i = 0; i < 30; ++i) {
            input.BeginFrame();
            if (i == 0) input.OnKeyDown(Key::Left);
            scene.Update(1.0f / 60.0f);
            vm.UpdateScene(scene, 1.0f / 60.0f);
        }
        GE_CHECK(vm.LastError().empty());
        GE_CHECK_GT(player->RotationEuler().y, 1.0f); // yaw turned left (positive Y looks left)
        vm.StopScene(scene);
        vm.Shutdown();
        input.Reset();
    }
    fs::RemoveDirectoryRecursive(rootDir);
}

GE_TEST(templates, fps_3d_range_move_and_shoot) {
    const std::string rootDir = fs::JoinPath(paths::BuildTmpDir(), "unit_templates_fps3d");
    fs::RemoveDirectoryRecursive(rootDir);
    TemplateCreateResult f = ProjectTemplate::CreateProject(
        "fps_target", "NeonRange", fs::JoinPath(rootDir, "fps"));
    GE_CHECK_MSG(f.ok, f.message.c_str());
    ProjectRootGuard rootGuard(f.projectDir);
    ResourceManager& resources = ResourceManager::Get();
    resources.Initialize(f.projectDir);
    resources.Clear();

    Scene scene("Loaded");
    ErrorCode err = ErrorCode::Ok;
    GE_CHECK(SceneSerializer::LoadFromFile(scene, fs::JoinPath(f.projectDir, f.startScene), &err));
    Node* player = scene.FindNodeByName("Player");
    Node* target1 = scene.FindNodeByName("Target1");
    GE_CHECK_NOT_NULL(player);
    GE_CHECK_NOT_NULL(target1);
    GE_CHECK(target1->IsActiveSelf());

    Input& input = Input::Get();
    input.Reset();
    LuaVM vm;
    GE_CHECK(vm.Initialize());
    vm.SetScene(&scene);
    scene.Start();
    vm.StartScene(scene);
    const float startZ = player->Position().z;
    for (int i = 0; i < 20; ++i) {
        input.BeginFrame();
        if (i == 0) {
            input.OnKeyDown(Key::W);
            input.OnKeyDown(Key::Space); // fires on first frame while facing Target1
        }
        if (i == 1) {
            input.OnKeyUp(Key::Space);
        }
        scene.Update(1.0f / 60.0f);
        vm.UpdateScene(scene, 1.0f / 60.0f);
    }
    GE_CHECK(vm.LastError().empty());
    GE_CHECK_LT(player->Position().z, startZ); // W moved the player forward
    GE_CHECK_FALSE(target1->IsActiveSelf());   // Space shot hit Target1
    vm.StopScene(scene);
    vm.Shutdown();
    input.Reset();
    resources.Clear();
    resources.Initialize(paths::ProjectRoot());
    fs::RemoveDirectoryRecursive(rootDir);
}
