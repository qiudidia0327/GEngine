#include "GE_Test.h"

#include "components/MaterialComponent.h"
#include "components/MeshComponent.h"
#include "physics/Raycast3D.h"
#include "platform/Paths.h"
#include "render/HudDrawList.h"
#include "resource/ResourceManager.h"
#include "scene/Node.h"
#include "scene/Scene.h"
#include "scripting/LuaVM.h"

#include <memory>

using namespace ge;

GE_TEST(physics3d, ray_aabb_basics) {
    float t = -1.0f;
    Vec3 n{};
    GE_CHECK(RayIntersectAabb(Vec3{0, 0, 5}, Vec3{0, 0, -1}, Vec3{-1, -1, -1}, Vec3{1, 1, 1}, 0.0f,
                              &t, &n));
    GE_CHECK_NEAR(t, 4.0f, 1e-4f);
    GE_CHECK_NEAR(n.z, 1.0f, 1e-4f);
    // Max distance too short -> miss.
    GE_CHECK_FALSE(RayIntersectAabb(Vec3{0, 0, 5}, Vec3{0, 0, -1}, Vec3{-1, -1, -1},
                                    Vec3{1, 1, 1}, 2.0f, &t, &n));
    // Side miss.
    GE_CHECK_FALSE(RayIntersectAabb(Vec3{3, 0, 5}, Vec3{0, 0, -1}, Vec3{-1, -1, -1},
                                    Vec3{1, 1, 1}, 0.0f, &t, &n));
    // Ray parallel to an axis inside the slab hits the front face.
    GE_CHECK(RayIntersectAabb(Vec3{0, 0, 5}, Vec3{0, 0, -1}, Vec3{-1, -1, -1}, Vec3{1, 1, 1},
                              0.0f, &t, &n));
    // Starting inside reports t = 0.
    GE_CHECK(RayIntersectAabb(Vec3{0, 0, 0}, Vec3{0, 0, -1}, Vec3{-1, -1, -1}, Vec3{1, 1, 1},
                              0.0f, &t, &n));
    GE_CHECK_NEAR(t, 0.0f, 1e-6f);
}

GE_TEST(physics3d, scene_raycast_hits_transformed_mesh_nodes) {
    ResourceManager& rm = ResourceManager::Get();
    rm.Initialize(paths::ProjectRoot());
    rm.Clear();

    Scene scene("RayScene");
    Node* cube = scene.CreateNode("Cube");
    auto* mesh = cube->AddComponent(std::make_unique<MeshComponent>());
    GE_CHECK_NOT_NULL(mesh);
    mesh->SetMesh("assets/models/cube.obj");
    GE_CHECK(mesh->HasMesh());
    cube->SetPosition(Vec3{0.0f, 0.0f, -5.0f});
    cube->SetScale(Vec3{2.0f, 2.0f, 2.0f});

    Raycast3DHit hit = RaycastScene3D(scene, Vec3{0, 0, 0}, Vec3{0, 0, -1}, 0.0f, nullptr);
    GE_CHECK(hit.node == cube);
    // Bounds are inflated by a tiny epsilon (2 mm local) so flat meshes still register.
    GE_CHECK_NEAR(hit.distance, 4.0f, 1e-2f);
    GE_CHECK_NEAR(hit.point.z, -4.0f, 1e-2f);
    GE_CHECK_NEAR(hit.normal.z, 1.0f, 1e-3f);

    // maxDistance rejects the hit; zero direction misses (never returns garbage).
    hit = RaycastScene3D(scene, Vec3{0, 0, 0}, Vec3{0, 0, -1}, 3.0f, nullptr);
    GE_CHECK(hit.node == nullptr);
    hit = RaycastScene3D(scene, Vec3{0, 0, 0}, Vec3{0, 0, 0}, 0.0f, nullptr);
    GE_CHECK(hit.node == nullptr);
    // Side ray misses.
    hit = RaycastScene3D(scene, Vec3{5, 0, 0}, Vec3{0, 0, -1}, 0.0f, nullptr);
    GE_CHECK(hit.node == nullptr);
    // Ignored subtree / disabled node are skipped.
    hit = RaycastScene3D(scene, Vec3{0, 0, 0}, Vec3{0, 0, -1}, 0.0f, cube);
    GE_CHECK(hit.node == nullptr);
    cube->SetActive(false);
    hit = RaycastScene3D(scene, Vec3{0, 0, 0}, Vec3{0, 0, -1}, 0.0f, nullptr);
    GE_CHECK(hit.node == nullptr);
    cube->SetActive(true);

    cube->SetScale(Vec3{1.0f, 1.0f, 1.0f});
    cube->SetRotationEuler(Vec3{0.0f, 45.0f, 0.0f});
    // Rotated 45 degrees around Y the cube becomes a diamond in XZ: the face vertex at x=0 sticks
    // out to z = -5 + 0.7071, while at x=0.5 the slanted near face sits at z = -5 + 0.2071.
    hit = RaycastScene3D(scene, Vec3{0.0f, 0, 0}, Vec3{0, 0, -1}, 0.0f, nullptr);
    GE_CHECK(hit.node == cube);
    GE_CHECK_NEAR(hit.point.z, -5.0f + 0.70710678f, 0.02f);
    hit = RaycastScene3D(scene, Vec3{0.5f, 0, 0}, Vec3{0, 0, -1}, 0.0f, nullptr);
    GE_CHECK(hit.node == cube);
    GE_CHECK_NEAR(hit.point.z, -5.0f + 0.20710678f, 0.02f);
    hit = RaycastScene3D(scene, Vec3{0.9f, 0, 0}, Vec3{0, 0, -1}, 0.0f, nullptr);
    GE_CHECK(hit.node == nullptr);

    rm.Clear();
    rm.Initialize(paths::ProjectRoot());
}

GE_TEST(physics3d, lua_raycast3d_hud_line_and_material_setters) {
    ResourceManager& rm = ResourceManager::Get();
    rm.Initialize(paths::ProjectRoot());
    rm.Clear();

    Scene scene("LuaRay");
    Node* wall = scene.CreateNode("Wall");
    auto* mesh = wall->AddComponent(std::make_unique<MeshComponent>());
    mesh->SetMesh("assets/models/cube.obj");
    auto* mat = wall->AddComponent(std::make_unique<MaterialComponent>());
    GE_CHECK_NOT_NULL(mat);
    wall->SetPosition(Vec3{0.0f, 0.0f, -5.0f});

    HudDrawList::Get().Clear();
    LuaVM vm;
    GE_CHECK(vm.Initialize());
    vm.SetScene(&scene);
    GE_CHECK(vm.RunString(R"(
        local hit, dist, hx, hy, hz = ge.raycast3d(0, 0, 0, 0, 0, -1, 100)
        assert(hit ~= nil and hit:name() == 'Wall', 'raycast3d should hit Wall')
        assert(math.abs(dist - 4.5) < 0.02, 'distance expected 4.5 got ' .. tostring(dist))
        assert(math.abs(hz - (-4.5)) < 0.02)
        local miss, mdist = ge.raycast3d(10, 0, 0, 0, 0, -1)
        assert(miss == nil and mdist == 0)
        local miss2 = ge.raycast3d(0, 0, 0, 0, 0, 0) -- zero direction warns, returns nil
        assert(miss2 == nil)
        hit:set_mesh_color(1.0, 0.25, 0.5)
        hit:set_emissive(1.5)
        hit:set_emissive(-2) -- invalid, warns and leaves value untouched
        ge.draw_line(10, 10, 50, 10, 3, 1, 0, 0, 1)
        ge.draw_line(0, 0, 10, 10, -5, 1, 1, 1, 1) -- invalid thickness falls back to 2
    )"));
    GE_CHECK_MSG(vm.LastError().empty(), vm.LastError().c_str());
    GE_CHECK_NEAR(mesh->color.x, 1.0f, 1e-5f);
    GE_CHECK_NEAR(mesh->color.y, 0.25f, 1e-5f);
    GE_CHECK_NEAR(mesh->color.z, 0.5f, 1e-5f);
    GE_CHECK_NEAR(mesh->color.w, 1.0f, 1e-5f);
    GE_CHECK_NEAR(mat->emissive, 1.5f, 1e-5f);
    GE_CHECK_EQ(HudDrawList::Get().Lines().size(), static_cast<size_t>(2));
    GE_CHECK_NEAR(HudDrawList::Get().Lines()[0].thickness, 3.0f, 1e-4f);
    GE_CHECK_NEAR(HudDrawList::Get().Lines()[1].thickness, 2.0f, 1e-4f);
    HudDrawList::Get().Clear();
    vm.Shutdown();
    rm.Clear();
    rm.Initialize(paths::ProjectRoot());
}