#include "GE_Test.h"

#include "components/CameraComponent.h"
#include "components/Collider2D.h"
#include "components/ComponentRegistry.h"
#include "components/MaterialComponent.h"
#include "components/SpriteComponent.h"
#include "platform/FileSystem.h"
#include "platform/Paths.h"
#include "resource/ResourceManager.h"
#include "scene/Scene.h"
#include "scene/SceneSerializer.h"

#include "stb/stb_image_write.h"

#include <memory>
#include <string>
#include <vector>

using namespace ge;

namespace {

class HookComponent : public Component {
public:
    explicit HookComponent(std::vector<std::string>* log) : m_log(log) {
        m_className = "HookComponent";
    }
    void OnAttach() override { m_log->push_back("attach"); }
    void OnDetach() override { m_log->push_back("detach"); }
    void OnUpdate(float) override { m_log->push_back("update"); }

private:
    std::vector<std::string>* m_log;
};

void WriteTestPng(const std::string& absPath, int w, int h) {
    std::vector<uint8_t> pixels(static_cast<size_t>(w) * h * 4, 200);
    GE_CHECK(stbi_write_png(absPath.c_str(), w, h, 4, pixels.data(), w * 4) != 0);
}

} // namespace

GE_TEST(components, add_remove_and_lifecycle_hooks) {
    std::vector<std::string> log;
    Scene scene("Main");
    Node* node = scene.CreateNode("N");

    // Adding before start: OnAttach is NOT called yet.
    HookComponent* hook = node->AddComponent(std::make_unique<HookComponent>(&log));
    GE_CHECK_NOT_NULL(hook);
    GE_CHECK_EQ(hook->GetNode(), node);
    GE_CHECK_EQ(hook->ClassName(), std::string("HookComponent"));
    GE_CHECK(log.empty());

    scene.Start();
    GE_CHECK_EQ(static_cast<int>(log.size()), 1);
    GE_CHECK_EQ(log[0], std::string("attach"));

    log.clear();
    scene.Update(0.016f);
    GE_CHECK_EQ(static_cast<int>(log.size()), 1);
    GE_CHECK_EQ(log[0], std::string("update"));

    // Component added after start gets OnAttach immediately.
    HookComponent* hook2 = node->AddComponent(std::make_unique<HookComponent>(&log));
    GE_CHECK_NOT_NULL(hook2);
    GE_CHECK_EQ(static_cast<int>(log.size()), 2);
    GE_CHECK_EQ(log[1], std::string("attach"));

    // Removing a component fires OnDetach.
    log.clear();
    GE_CHECK(node->RemoveComponent(hook2));
    GE_CHECK_EQ(static_cast<int>(log.size()), 1);
    GE_CHECK_EQ(log[0], std::string("detach"));
    GE_CHECK(node->GetComponent(ComponentType::Sprite) == nullptr);

    // Scene clear detaches remaining components (node memory is freed by Clear; do not dereference).
    log.clear();
    scene.Clear();
    GE_CHECK_EQ(static_cast<int>(log.size()), 1);
    GE_CHECK_EQ(log[0], std::string("detach"));
}

GE_TEST(components, sprite_loads_texture_on_start) {
    const std::string dir = fs::JoinPath(paths::BuildTmpDir(), "unit_components");
    fs::RemoveDirectoryRecursive(dir);
    fs::CreateDirectories(dir);
    WriteTestPng(fs::JoinPath(dir, "sprite.png"), 6, 4);

    ResourceManager& rm = ResourceManager::Get();
    rm.Shutdown();
    rm.Initialize(dir);

    Scene scene("Main");
    Node* sprite = scene.CreateNode("Sprite");
    auto* comp = sprite->AddComponent(std::make_unique<SpriteComponent>());
    comp->texturePath = "sprite.png";
    comp->color = {1.0f, 0.5f, 0.25f, 1.0f};
    GE_CHECK_FALSE(comp->HasTexture()); // loads at scene Awake

    scene.Start();
    GE_CHECK(comp->HasTexture());
    GE_CHECK_NOT_NULL(comp->GetTexture());
    GE_CHECK_EQ(comp->GetTexture()->width, 6);
    GE_CHECK_EQ(comp->GetTexture()->height, 4);
    GE_CHECK_FALSE(comp->GetTexture()->IsPlaceholder());

    // Missing texture degrades to placeholder.
    Node* missing = scene.CreateNode("MissingSprite");
    auto* missingComp = missing->AddComponent(std::make_unique<SpriteComponent>());
    missingComp->texturePath = "nope.png";
    scene.Update(0.016f); // late-added node starts here
    GE_CHECK(missingComp->HasTexture());
    GE_CHECK(missingComp->GetTexture()->IsPlaceholder());

    scene.Clear();
    GE_CHECK_FALSE(comp->HasTexture()); // handle released on detach
    rm.Clear();
    fs::RemoveDirectoryRecursive(dir);
}

GE_TEST(components, registry_serialization_roundtrip) {
    GE_CHECK(ComponentRegistry::Get().Has("SpriteComponent"));
    GE_CHECK(ComponentRegistry::Get().Has("RigidBody2DComponent"));
    GE_CHECK_FALSE(ComponentRegistry::Get().Has("NoSuchComponent"));
    GE_CHECK_NULL(ComponentRegistry::Get().Create("NoSuchComponent"));

    Scene scene("Main");
    Node* body = scene.CreateNode("Body");
    auto* sp = body->AddComponent(std::make_unique<SpriteComponent>());
    sp->texturePath = "art/hero.png";
    sp->color = {0.2f, 0.4f, 0.6f, 0.8f};
    sp->size = {32.0f, 48.0f};
    sp->flipX = true;
    sp->visible = false;

    auto* mat = body->AddComponent(std::make_unique<MaterialComponent>());
    mat->shaderPath = "shaders/basic.geshader";
    mat->albedoTint = {1.0f, 0.0f, 0.0f, 1.0f};
    mat->tiling = {2.0f, 3.0f};
    mat->metallic = 0.25f;
    mat->roughness = 0.75f;

    auto* cam = scene.CreateNode("Camera")->AddComponent(std::make_unique<CameraComponent>());
    cam->orthoSize = 7.5f;
    cam->orthographic = false;
    cam->fovY = 45.0f;

    const std::string text = SceneSerializer::SaveToString(scene);
    GE_CHECK(text.find("\"type\": \"SpriteComponent\"") != std::string::npos);
    GE_CHECK(text.find("\"type\": \"MaterialComponent\"") != std::string::npos);
    GE_CHECK(text.find("\"type\": \"CameraComponent\"") != std::string::npos);
    GE_CHECK(text.find("art/hero.png") != std::string::npos);

    Scene loaded("Temp");
    ErrorCode err = ErrorCode::Ok;
    GE_CHECK(SceneSerializer::LoadFromString(loaded, text, &err));
    Node* loadedBody = loaded.FindNodeByName("Body");
    GE_CHECK_NOT_NULL(loadedBody);
    GE_CHECK_EQ(loadedBody->Components().size(), static_cast<size_t>(2));

    const auto* lsp = loadedBody->GetComponent<SpriteComponent>();
    GE_CHECK_NOT_NULL(lsp);
    GE_CHECK_EQ(lsp->texturePath, std::string("art/hero.png"));
    GE_CHECK_NEAR(lsp->color.x, 0.2f, 1e-5f);
    GE_CHECK_NEAR(lsp->color.w, 0.8f, 1e-5f);
    GE_CHECK_NEAR(lsp->size.y, 48.0f, 1e-5f);
    GE_CHECK(lsp->flipX);
    GE_CHECK_FALSE(lsp->visible);

    const auto* lmat = loadedBody->GetComponent<MaterialComponent>();
    GE_CHECK_NOT_NULL(lmat);
    GE_CHECK_EQ(lmat->shaderPath, std::string("shaders/basic.geshader"));
    GE_CHECK_NEAR(lmat->albedoTint.y, 0.0f, 1e-5f);
    GE_CHECK_NEAR(lmat->tiling.x, 2.0f, 1e-5f);
    GE_CHECK_NEAR(lmat->metallic, 0.25f, 1e-5f);
    GE_CHECK_NEAR(lmat->roughness, 0.75f, 1e-5f);

    const auto* lcam = loaded.FindNodeByName("Camera")->GetComponent<CameraComponent>();
    GE_CHECK_NOT_NULL(lcam);
    GE_CHECK_NEAR(lcam->orthoSize, 7.5f, 1e-5f);
    GE_CHECK_FALSE(lcam->orthographic);
    GE_CHECK_NEAR(lcam->fovY, 45.0f, 1e-5f);

    // Unknown component type in JSON is skipped without failing the whole load.
    const std::string withUnknown =
        "{\"format_version\":1,\"name\":\"S\",\"root\":{\"name\":\"S\",\"components\":["
        "{\"type\":\"AlienComponent\",\"x\":1},"
        "{\"type\":\"BoxCollider2D\",\"size\":[2.0,4.0],\"trigger\":true}]}}";
    Scene partial("P");
    GE_CHECK(SceneSerializer::LoadFromString(partial, withUnknown, &err));
    GE_CHECK_EQ(partial.Root()->Components().size(), static_cast<size_t>(1));
    const auto* pcol = partial.Root()->GetComponent<BoxCollider2D>();
    GE_CHECK_NOT_NULL(pcol);
    GE_CHECK_NEAR(pcol->size.x, 2.0f, 1e-5f);
    GE_CHECK(pcol->trigger);
}
