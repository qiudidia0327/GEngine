#include "GE_Test.h"

#include "components/CameraComponent.h"
#include "components/ComponentRegistry.h"
#include "components/LightComponent.h"
#include "components/MaterialComponent.h"
#include "components/MeshComponent.h"
#include "render/SceneRenderer.h"
#include "platform/Paths.h"
#include "resource/ResourceManager.h"
#include "scene/Node.h"
#include "scene/Scene.h"

#include <memory>
#include <string>

using namespace ge;

GE_TEST(render3d, frustum_culling_and_camera_math) {
    const Mat4 view = SceneRenderer::BuildOrbitView(Vec3{0.0f, 0.0f, 0.0f}, 0.0f, 0.0f, 10.0f);
    const Mat4 proj = SceneRenderer::BuildPerspective(60.0f, 16.0f / 9.0f, 0.1f, 100.0f);
    const Frustum frustum = Frustum::FromViewProj(proj * view);
    GE_CHECK(frustum.IntersectsAABB(Vec3{-1, -1, -1}, Vec3{1, 1, 1}));
    GE_CHECK(frustum.IntersectsAABB(Vec3{-1, -1, -9}, Vec3{1, 1, -8}));
    GE_CHECK_FALSE(frustum.IntersectsAABB(Vec3{-1, -1, 12}, Vec3{1, 1, 14})); // behind camera
    GE_CHECK_FALSE(frustum.IntersectsAABB(Vec3{100, -1, -1}, Vec3{102, 1, 1})); // far right

    Scene scene("CamScene");
    Mat4 v;
    Mat4 p;
    Vec4 clear;
    GE_CHECK_FALSE(SceneRenderer::ComputeSceneCamera(scene, 1.0f, v, p, clear));

    Node* camNode = scene.CreateNode("Camera3D");
    auto* cam = camNode->AddComponent(std::make_unique<CameraComponent>());
    cam->orthographic = false;
    cam->fovY = 60.0f;
    cam->primary = true;
    camNode->SetPosition(Vec3{0.0f, 2.0f, 5.0f});
    GE_CHECK(SceneRenderer::ComputeSceneCamera(scene, 1.0f, v, p, clear));
    const Vec4 clip = p * (v * Vec4{0.0f, 2.0f, 0.0f, 1.0f});
    GE_CHECK_GT(clip.w, 0.0f);
    GE_CHECK_NEAR(clip.x / clip.w, 0.0f, 1e-4f);
    GE_CHECK_NEAR(clip.y / clip.w, 0.0f, 1e-4f);

    // Camera inherits the parent transform (yaw rotates the view).
    Node* rig = scene.CreateNode("Rig");
    rig->SetRotationEuler(Vec3{0.0f, 90.0f, 0.0f});
    Node* childCam = scene.CreateNode("ChildCam", rig);
    auto* cam2 = childCam->AddComponent(std::make_unique<CameraComponent>());
    cam2->orthographic = false;
    cam2->primary = false;
    GE_CHECK(SceneRenderer::ComputeSceneCamera(scene, 1.0f, v, p, clear));
    // Still uses the primary camera (0,2,5) facing -Z.
    const Vec4 clip2 = p * (v * Vec4{0.0f, 2.0f, 0.0f, 1.0f});
    GE_CHECK_NEAR(clip2.x / clip2.w, 0.0f, 1e-4f);
}

GE_TEST(render3d, orthographic_projection_detection) {
    // Regression: 2D orthographic cameras must be distinguishable so the 3D gradient sky
    // is not drawn over the camera clearColor.
    const Mat4 persp = SceneRenderer::BuildPerspective(60.0f, 16.0f / 9.0f, 0.1f, 100.0f);
    GE_CHECK_FALSE(SceneRenderer::IsOrthographicProjection(persp));
    const Mat4 ortho = Mat4::Ortho(-6.3f, 6.3f, -3.55f, 3.55f, 0.1f, 100.0f);
    GE_CHECK(SceneRenderer::IsOrthographicProjection(ortho));

    Scene scene("OrthoCamScene");
    Node* camNode = scene.CreateNode("Camera2D");
    auto* cam = camNode->AddComponent(std::make_unique<CameraComponent>());
    cam->orthographic = true;
    cam->orthoSize = 3.55f;
    cam->primary = true;
    camNode->SetPosition(Vec3{0.0f, 0.0f, 10.0f});
    Mat4 v;
    Mat4 p;
    Vec4 clear;
    GE_CHECK(SceneRenderer::ComputeSceneCamera(scene, 16.0f / 9.0f, v, p, clear));
    GE_CHECK(SceneRenderer::IsOrthographicProjection(p));
}

GE_TEST(render3d, light_and_material_components_json) {
    ComponentRegistry& reg = ComponentRegistry::Get();
    GE_CHECK(reg.Has("LightComponent"));

    auto comp = reg.Create("LightComponent");
    GE_CHECK_NOT_NULL(comp.get());
    auto* light = dynamic_cast<LightComponent*>(comp.get());
    GE_CHECK_NOT_NULL(light);
    GE_CHECK(light->type == LightType::Directional);
    light->type = LightType::Point;
    light->color = Vec3{1.0f, 0.55f, 0.25f};
    light->intensity = 2.5f;
    light->radius = 9.0f;
    const nlohmann::json j = reg.ToJson(*comp);
    GE_CHECK_EQ(j.value("lightType", -1), 1);
    GE_CHECK_NEAR(j["intensity"].get<float>(), 2.5f, 1e-5f);
    auto restored = reg.FromJson(j);
    auto* light2 = dynamic_cast<LightComponent*>(restored.get());
    GE_CHECK_NOT_NULL(light2);
    GE_CHECK(light2->type == LightType::Point);
    GE_CHECK_NEAR(light2->radius, 9.0f, 1e-5f);
    GE_CHECK_NEAR(light2->color.y, 0.55f, 1e-5f);

    // Material emissive roundtrip + component type names include the new light.
    auto matComp = reg.Create("MaterialComponent");
    GE_CHECK_NOT_NULL(matComp.get());
    auto* mat = dynamic_cast<MaterialComponent*>(matComp.get());
    GE_CHECK_NOT_NULL(mat);
    mat->emissive = 0.8f;
    const nlohmann::json mj = reg.ToJson(*matComp);
    GE_CHECK_NEAR(mj["emissive"].get<float>(), 0.8f, 1e-5f);
    auto matRestored = reg.FromJson(mj);
    auto* mat2 = dynamic_cast<MaterialComponent*>(matRestored.get());
    GE_CHECK_NOT_NULL(mat2);
    GE_CHECK_NEAR(mat2->emissive, 0.8f, 1e-5f);
}

GE_TEST(render3d, builtin_obj_models_load) {
    ResourceManager& rm = ResourceManager::Get();
    rm.Initialize(paths::EngineRoot());
    rm.Clear();

    ResourceHandle<MeshData> cube = rm.Load<MeshData>("assets/models/cube.obj");
    GE_CHECK(cube.IsValid());
    GE_CHECK_FALSE(cube.IsPlaceholder());
    GE_CHECK_EQ(cube->vertices.size(), static_cast<size_t>(36));
    GE_CHECK_EQ(cube->indices.size(), static_cast<size_t>(36));
    GE_CHECK_NEAR(cube->boundsMin.x, -0.5f, 1e-4f);
    GE_CHECK_NEAR(cube->boundsMax.y, 0.5f, 1e-4f);
    GE_CHECK_NEAR(cube->vertices[0].normal.Length(), 1.0f, 1e-3f);

    ResourceHandle<MeshData> plane = rm.Load<MeshData>("assets/models/plane.obj");
    GE_CHECK(plane.IsValid());
    GE_CHECK_FALSE(plane.IsPlaceholder());
    GE_CHECK_EQ(plane->vertices.size(), static_cast<size_t>(6));
    GE_CHECK_EQ(plane->indices.size(), static_cast<size_t>(6));
    GE_CHECK_NEAR(plane->vertices[0].normal.y, 1.0f, 1e-4f);

    ResourceHandle<MeshData> sphere = rm.Load<MeshData>("assets/models/sphere.obj");
    GE_CHECK(sphere.IsValid());
    GE_CHECK_FALSE(sphere.IsPlaceholder());
    GE_CHECK_GT(sphere->vertices.size(), static_cast<size_t>(100));
    GE_CHECK_NEAR(sphere->boundsMin.y, -0.5f, 1e-3f);
    GE_CHECK_NEAR(sphere->boundsMax.y, 0.5f, 1e-3f);
    GE_CHECK_NEAR(sphere->vertices[0].normal.Length(), 1.0f, 1e-3f);

    cube.Reset();
    plane.Reset();
    sphere.Reset();
    rm.Clear();
    rm.Initialize(paths::ProjectRoot());
}
