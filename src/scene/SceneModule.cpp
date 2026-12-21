#include "scene/SceneModule.h"

#include "audio/AudioSystem.h"
#include "core/Application.h"
#include "core/ErrorCode.h"
#include "log/Logger.h"
#include "physics/Physics2D.h"
#include "platform/FileSystem.h"
#include "platform/Paths.h"
#include "platform/Window.h"
#include "render/HudDrawList.h"
#include "render/WorldDrawList.h"
#include "render/SceneRenderer.h"
#include "render/SpriteBatchRenderer.h"
#include "render/VulkanContext.h"
#include "components/SpriteComponent.h"
#include "components/TileMapComponent.h"
#include "gui/GuiSystem.h"
#include "resource/ResourceManager.h"
#include "scene/SceneSerializer.h"

// GEngine 4.1 optional modules: 3D physics stepping and the tile map runtime renderer.
#if __has_include("physics/Physics3D.h")
#include "physics/Physics3D.h"
#define GE_HAS_PHYSICS3D 1
#endif
#if __has_include("tilemap/TileMapRuntime.h")
#include "tilemap/TileMapRuntime.h"
#define GE_HAS_TILEMAP_RUNTIME 1
#endif

#include "nlohmann/json.hpp"

#include <algorithm>
#include <functional>
#include <unordered_map>
#include <vector>

namespace ge {

SceneModule::SceneModule(std::string scenePath) : m_requestedScenePath(std::move(scenePath)) {}

SceneModule::~SceneModule() = default;

bool SceneModule::OnInitialize(Application& app) {
    const bool headless = app.IsHeadless();
    m_app = &app;

    ResourceManager& resources = ResourceManager::Get();
    resources.Initialize(paths::ProjectRoot());
    // Hot reload is an editor-only feature: enabled for interactive editor runs, disabled in
    // headless/agent/benchmark runs.
    resources.SetHotReloadEnabled(!headless && !app.IsAgentMode());

    Physics2D::Get().Initialize(Vec2{0.0f, -9.81f});
    AudioSystem::Get().Initialize(!headless);

    // Determine scene to load: explicit --scene, else the project's start_scene from
    // project.geproj (templates/new projects), else the default example scene if present.
    std::string scenePath = m_requestedScenePath;
    if (scenePath.empty()) {
        const std::string projectFile = fs::JoinPath(paths::ProjectRoot(), "project.geproj");
        if (fs::Exists(projectFile)) {
            std::string text;
            if (fs::ReadTextFile(projectFile, text)) {
                const nlohmann::json doc = nlohmann::json::parse(text, nullptr, false);
                if (!doc.is_discarded() && doc.is_object() && doc.contains("start_scene") &&
                    doc["start_scene"].is_string()) {
                    const std::string rel = doc["start_scene"].get<std::string>();
                    if (!rel.empty()) scenePath = fs::JoinPath(paths::ProjectRoot(), rel);
                }
            }
        }
    }
    if (scenePath.empty()) {
        const std::string example = fs::JoinPath(paths::AssetsDir(), "scenes/smoke.gescene");
        if (fs::Exists(example)) scenePath = example;
    }

    m_scene = std::make_unique<Scene>("Main");
    if (!scenePath.empty()) {
        std::string resolved = scenePath;
        if (!fs::Exists(resolved)) {
            // Try relative to project root.
            resolved = fs::JoinPath(paths::ProjectRoot(), scenePath);
        }
        if (fs::Exists(resolved)) {
            ErrorCode err = ErrorCode::Ok;
            if (SceneSerializer::LoadFromFile(*m_scene, resolved, &err)) {
                m_loadedPath = resolved;
            } else {
                GE_WARNF("scene", ErrorCode::SceneParseFailed,
                         "Failed to load scene '%s' (code %d); using empty scene", resolved.c_str(),
                         ToInt(err));
            }
        } else {
            GE_WARNF("scene", ErrorCode::SceneFileNotFound,
                     "Scene file '%s' not found; using empty scene", resolved.c_str());
        }
    }

    m_initialized = true;
    gui::GuiSystem::Get().Clear();
    // Standalone runtime (GERuntime / --runtime): draw the 3D scene into the window each frame.
    // The editor renders 3D through the orbit Scene3D viewport FBO instead.
    m_runtimeRender = !headless && app.Options().noEditor;
    if (m_runtimeRender) {
        m_sceneRenderer = std::make_unique<SceneRenderer>();
        if (!m_sceneRenderer->Initialize()) {
            GE_WARN("render", ErrorCode::GLContextFailed,
                    "3D runtime renderer init failed; scene will not be drawn");
            m_sceneRenderer.reset();
        }
        m_spriteBatch = std::make_unique<SpriteBatchRenderer>();
        if (!m_spriteBatch->Initialize()) {
            GE_WARN("render", ErrorCode::GLContextFailed,
                    "2D runtime sprite renderer init failed; sprites/HUD will not be drawn");
            m_spriteBatch.reset();
        }
    }
    GE_INFOF("scene", ErrorCode::Ok, "SceneModule ready (scene='%s', nodes=%llu, headless=%d)",
             m_scene->Name().c_str(), static_cast<unsigned long long>(m_scene->NodeCount()),
             headless ? 1 : 0);
    return true;
}

void SceneModule::OnShutdown() {
    if (!m_initialized) return;
    gui::GuiSystem::Get().Clear();
    if (m_sceneRenderer) {
        m_sceneRenderer->Shutdown();
        m_sceneRenderer.reset();
    }
    if (m_spriteBatch) {
        m_spriteBatch->Shutdown();
        m_spriteBatch.reset();
    }
    HudDrawList::Get().Clear();
    WorldDrawList::Get().ClearTextureCache();
    m_app = nullptr;
    if (m_scene) m_scene->Clear();
    AudioSystem::Get().Shutdown();
    Physics2D::Get().Shutdown();
#if defined(GE_HAS_PHYSICS3D) && GE_HAS_PHYSICS3D
    Physics3D::Get().Shutdown();
#endif
    ResourceManager::Get().Shutdown();
    m_initialized = false;
}

void SceneModule::SetScene(std::unique_ptr<Scene> scene) {
    if (m_scene) m_scene->Clear();
    gui::GuiSystem::Get().Clear();
    Physics2D::Get().Clear();
#if defined(GE_HAS_PHYSICS3D) && GE_HAS_PHYSICS3D
    Physics3D::Get().Clear();
#endif
    m_scene = std::move(scene);
    if (!m_scene) m_scene = std::make_unique<Scene>("Main");
    ++m_sceneGeneration;
}

bool SceneModule::LoadSceneFile(const std::string& scenePath) {
    if (!m_scene) return false;
    std::string resolved = scenePath;
    if (!fs::IsRegularFile(resolved)) resolved = fs::JoinPath(paths::ProjectRoot(), scenePath);
    if (!fs::IsRegularFile(resolved)) {
        GE_WARNF("scene", ErrorCode::SceneFileNotFound, "Scene file not found: '%s'",
                 scenePath.c_str());
        return false;
    }
    Physics2D::Get().Clear();
#if defined(GE_HAS_PHYSICS3D) && GE_HAS_PHYSICS3D
    Physics3D::Get().Clear();
#endif
    m_scene->Clear();
    gui::GuiSystem::Get().Clear();
    m_simPaused = false;
    ErrorCode err = ErrorCode::Ok;
    const bool ok = SceneSerializer::LoadFromFile(*m_scene, resolved, &err);
    if (!ok) {
        GE_WARNF("scene", ErrorCode::SceneParseFailed, "Failed to load scene '%s' (code %d)",
                 resolved.c_str(), ToInt(err));
    } else {
        m_loadedPath = resolved;
        m_requestedScenePath = resolved;
        GE_INFOF("scene", ErrorCode::Ok, "Loaded scene '%s'", resolved.c_str());
    }
    ++m_sceneGeneration;
    return ok;
}

bool SceneModule::RequestSceneLoad(const std::string& scenePath) {
    std::string resolved = scenePath;
    if (!fs::IsRegularFile(resolved)) resolved = fs::JoinPath(paths::ProjectRoot(), scenePath);
    if (!fs::IsRegularFile(resolved)) {
        GE_WARNF("scene", ErrorCode::SceneFileNotFound, "ge.load_scene: scene not found: '%s'",
                 scenePath.c_str());
        return false;
    }
    m_pendingScenePath = resolved; // applied at the start of the next SceneModule::OnUpdate
    return true;
}

void SceneModule::OnFixedUpdate(float fixedDt) {
    if (!m_initialized || !m_scene || !m_simEnabled || m_simPaused) return;
    // Physics advances on the fixed timestep, independent from frame rate.
    Physics2D::Get().Step(fixedDt);
#if defined(GE_HAS_PHYSICS3D) && GE_HAS_PHYSICS3D
    Physics3D::Get().Step(*m_scene, fixedDt);
#endif
    m_scene->FixedUpdate(fixedDt);
}

void SceneModule::OnUpdate(float dt) {
    if (!m_initialized || !m_scene || !m_simEnabled || m_simPaused) return;
    if (!m_pendingScenePath.empty()) {
        const std::string pending = m_pendingScenePath;
        m_pendingScenePath.clear();
        LoadSceneFile(pending);
    }
    m_scene->Update(dt);
    AudioSystem::Get().Update();
    if (gui::GuiSystem::Get().EntityCount() > 0) {
        if (m_app != nullptr) {
            Window* window = m_app->GetWindow();
            if (window != nullptr && window->Width() > 0 && window->Height() > 0) {
                gui::GuiSystem::Get().SetViewport(window->Width(), window->Height());
            }
        }
        gui::GuiSystem::Get().UpdateFromInput(dt);
    }
}

void SceneModule::OnRender(float dt) {
    (void)dt;
    if (!m_initialized || !m_scene) return;
    m_scene->Render();
    if (m_preRenderHook) m_preRenderHook(*m_scene);
    if (!m_runtimeRender || m_app == nullptr) {
        // Editor viewport draws its own 2D/3D preview; just drop queued 2D/HUD commands.
        HudDrawList::Get().Clear();
        WorldDrawList::Get().Clear();
        return;
    }
    Window* window = m_app->GetWindow();
    if (window == nullptr) {
        HudDrawList::Get().Clear();
        WorldDrawList::Get().Clear();
        return;
    }
    const int w = window->Width();
    const int h = window->Height();
    if (w <= 0 || h <= 0) {
        HudDrawList::Get().Clear();
        WorldDrawList::Get().Clear();
        return;
    }
    HudDrawList::Get().SetViewportSize(w, h);
    const float aspect = static_cast<float>(w) / static_cast<float>(h);
    Mat4 view;
    Mat4 proj;
    Vec4 clear{0.045f, 0.055f, 0.075f, 1.0f};
    const bool hasCamera = SceneRenderer::ComputeSceneCamera(*m_scene, aspect, view, proj, clear);
    Mat4 view3d = view;
    Mat4 proj3d = proj;
    if (!hasCamera) {
        // 3D fallback framing when the scene has no camera at all.
        view3d = SceneRenderer::BuildOrbitView(Vec3{0.0f, 1.5f, 0.0f}, 35.0f, -20.0f, 11.0f);
        proj3d = SceneRenderer::BuildPerspective(60.0f, aspect, 0.1f, 300.0f);
    }
    // The swapchain frame is opened by Application::StepFrame (renderer->BeginFrame) before
    // module OnRender runs and submitted/presented after it (renderer->EndFrame). On Vulkan the
    // 3D renderer records its shadow pass first and then opens the main render pass (cleared
    // with the camera clear color); the 2D sprite batch reuses that pass or opens it lazily.
    VulkanContext& vk = VulkanContext::Get();
    const bool usingVulkan = vk.IsActive();
    if (usingVulkan && !vk.IsInFrame()) {
        HudDrawList::Get().Clear();
        WorldDrawList::Get().Clear();
        return;
    }
    if (usingVulkan) {
        const float clearArr[4] = {clear.x, clear.y, clear.z, clear.w};
        vk.SetFrameClearColor(clearArr);
    }
    bool drew3d = false;
    if (m_sceneRenderer) {
        drew3d = m_sceneRenderer->RenderScene(*m_scene, view3d, proj3d, w, h, false, nullptr, &clear);
    }
    if (m_spriteBatch) {
        Mat4 view2 = view;
        Mat4 proj2 = proj;
        if (!hasCamera) {
            // Default orthographic framing (5 world units half-height) for camera-less 2D scenes.
            const float halfH = 5.0f;
            const float halfW = halfH * aspect;
            view2 = Mat4::Identity();
            proj2 = Mat4::Ortho(-halfW, halfW, -halfH, halfH, -100.0f, 100.0f);
        }
        m_spriteBatch->Begin(proj2 * view2, w, h, clear, !drew3d);
        if (m_scene->Root() != nullptr) {
            struct SpriteDraw {
                float z;
                int order;
                const Node* node;
                const SpriteComponent* sprite;
            };
            std::vector<SpriteDraw> draws;
            int order = 0;
            std::function<void(Node*)> collect = [&](Node* node) {
                if (node == nullptr) return;
                if (const auto* sprite = node->GetComponent<SpriteComponent>()) {
                    if (sprite->visible && sprite->color.w > 0.0f) {
                        draws.push_back(SpriteDraw{node->WorldPosition().z, order, node, sprite});
                    }
                }
                ++order;
                for (const auto& child : node->Children()) {
                    if (child && child->IsActiveInHierarchy()) collect(child.get());
                }
            };
            collect(m_scene->Root());
            // Painter's order: lower z first, then scene traversal order.
            std::stable_sort(draws.begin(), draws.end(),
                             [](const SpriteDraw& a, const SpriteDraw& b) {
                                 if (a.z != b.z) return a.z < b.z;
                                 return a.order < b.order;
                             });
            for (const auto& d : draws) {
                const TextureData* tex = d.sprite->GetTexture();
                float sw = d.sprite->size.x;
                float sh = d.sprite->size.y;
                // 0 size = native texture size (100 pixels per world unit).
                if (sw <= 0.0f) sw = (tex != nullptr && tex->width > 0) ? tex->width / 100.0f : 1.0f;
                if (sh <= 0.0f) sh = (tex != nullptr && tex->height > 0) ? tex->height / 100.0f : 1.0f;
                m_spriteBatch->DrawSprite(tex, d.node->WorldMatrix(), sw, sh, d.sprite->color,
                                          d.sprite->flipX, d.sprite->flipY);
            }
            // TileMapComponent grids: each non-empty cell is a textured sprite centered in its
            // cell (row 0 on top). Drawn beneath the regular sprite layer.
#if defined(GE_HAS_TILEMAP_RUNTIME) && GE_HAS_TILEMAP_RUNTIME
            // GEngine 4.1 tile map runtime: legacy rows/cols/tiles grids plus tileset-atlas
            // maps loaded from map project files (.getilemap / Tiled).
            TileMapRuntime::DrawScene(*m_scene, *m_spriteBatch);
#else
            {
                std::unordered_map<std::string, ResourceHandle<TextureData>> tileTex;
                std::function<void(Node*)> drawTiles = [&](Node* node) {
                    if (node == nullptr) return;
                    if (const auto* tm = node->GetComponent<TileMapComponent>()) {
                        if (tm->visible && tm->color.w > 0.0f) {
                            for (int r = 0; r < tm->rows; ++r) {
                                for (int c = 0; c < tm->columns; ++c) {
                                    const std::string& path = tm->TileAt(c, r);
                                    if (path.empty()) continue;
                                    auto it = tileTex.find(path);
                                    if (it == tileTex.end()) {
                                        it = tileTex
                                                 .emplace(path, ResourceManager::Get()
                                                                    .LoadOrNull<TextureData>(path))
                                                 .first;
                                    }
                                    const TextureData* tex = it->second.Get();
                                    float cw = tm->cellSize.x > 0.0f ? tm->cellSize.x : 1.0f;
                                    float ch = tm->cellSize.y > 0.0f ? tm->cellSize.y : 1.0f;
                                    const float ox = (static_cast<float>(c) + 0.5f) * cw;
                                    const float oy = -(static_cast<float>(r) + 0.5f) * ch;
                                    const Mat4 model =
                                        node->WorldMatrix() * Mat4::Translation(ox, oy, 0.0f);
                                    m_spriteBatch->DrawSprite(tex, model, cw, ch, tm->color, false,
                                                              false);
                                }
                            }
                        }
                    }
                    for (const auto& child : node->Children()) {
                        if (child && child->IsActiveInHierarchy()) drawTiles(child.get());
                    }
                };
                drawTiles(m_scene->Root());
            }
#endif
        }
        // Immediate-mode world sprites (ge.draw_sheet / ge.draw_sprite_uv / ge.draw_quad).
        // Submitted in script order; SpriteBatchRenderer merges consecutive sprites sharing a
        // texture into one draw call, so grouping draws by atlas keeps huge hordes cheap.
        {
            const WorldDrawList& world = WorldDrawList::Get();
            for (const auto& cmd : world.Sprites()) {
                const TextureData* tex =
                    cmd.texHandle < 0 ? nullptr : world.ResolveTexture(cmd.texHandle);
                // Fast path: no per-sprite Mat4 construction / TransformPoint. The axis-aligned
                // branch is taken by almost every horde sprite; rotated ones cost one sin/cos.
                m_spriteBatch->DrawWorldSpriteUV(tex, cmd.x, cmd.y, cmd.w, cmd.h, cmd.rotation,
                                                 cmd.color, cmd.flipX, cmd.flipY, cmd.u0, cmd.v0,
                                                 cmd.u1, cmd.v1, cmd.additive);
            }
        }
        // Screen-space HUD layer (ge.draw_rect / ge.draw_text) plus the ECS-driven GUI framework.
        gui::GuiSystem::Get().SetViewport(w, h);
        if (gui::GuiSystem::Get().EntityCount() > 0) {
            gui::GuiSystem::Get().RenderToHud(HudDrawList::Get());
        }
        m_spriteBatch->BeginHud(w, h);
        for (const auto& rect : HudDrawList::Get().Rects()) {
            m_spriteBatch->DrawHudRect(rect.x, rect.y, rect.w, rect.h, rect.color);
        }
        for (const auto& line : HudDrawList::Get().Lines()) {
            m_spriteBatch->DrawHudLine(line.x1, line.y1, line.x2, line.y2, line.thickness,
                                       line.color);
        }
        for (const auto& text : HudDrawList::Get().Texts()) {
            m_spriteBatch->DrawHudText(text.text, text.x, text.y, text.size, text.color);
        }
        m_spriteBatch->End();
    }
    if (usingVulkan && vk.IsInMainPass()) vk.EndMainPass();
    HudDrawList::Get().Clear();
    WorldDrawList::Get().Clear();
}

void SceneModule::ResetScene() {
    if (!m_scene) return;
    m_simPaused = false;
    Physics2D::Get().Clear();
#if defined(GE_HAS_PHYSICS3D) && GE_HAS_PHYSICS3D
    Physics3D::Get().Clear();
#endif
    m_scene->Clear();
    if (!m_loadedPath.empty() && fs::Exists(m_loadedPath)) {
        ErrorCode err = ErrorCode::Ok;
        if (!SceneSerializer::LoadFromFile(*m_scene, m_loadedPath, &err)) {
            GE_WARNF("scene", ErrorCode::SceneParseFailed,
                     "Failed to reload scene '%s' on reset (code %d)", m_loadedPath.c_str(),
                     ToInt(err));
        }
    }
    ++m_sceneGeneration;
}

bool SceneModule::OpenProject(const std::string& projectDir) {
    const std::string root = fs::Normalize(fs::Absolute(projectDir));
    const std::string projectFile = fs::JoinPath(root, "project.geproj");
    if (root.empty() || !fs::IsRegularFile(projectFile)) {
        GE_WARNF("scene", ErrorCode::SceneFileNotFound, "Project file not found: '%s'",
                 projectFile.c_str());
        return false;
    }
    std::string startRel = "assets/scenes/main.gescene";
    std::string text;
    if (fs::ReadTextFile(projectFile, text)) {
        const nlohmann::json doc = nlohmann::json::parse(text, nullptr, false);
        if (!doc.is_discarded() && doc.is_object() && doc.contains("start_scene") &&
            doc["start_scene"].is_string()) {
            const std::string rel = doc["start_scene"].get<std::string>();
            if (!rel.empty()) startRel = rel;
        }
    }
    std::string scenePath = fs::JoinPath(root, startRel);
    if (!fs::IsRegularFile(scenePath)) {
        scenePath = fs::JoinPath(root, "assets/scenes/main.gescene");
    }
    if (!fs::IsRegularFile(scenePath)) {
        GE_WARNF("scene", ErrorCode::SceneFileNotFound,
                 "Start scene not found in project '%s' (tried '%s')", root.c_str(), startRel.c_str());
        return false;
    }
    paths::SetProjectRoot(root);
    WorldDrawList::Get().ClearTextureCache();
    ResourceManager& resources = ResourceManager::Get();
    resources.Initialize(root);
    resources.Clear();
    Physics2D::Get().Clear();
#if defined(GE_HAS_PHYSICS3D) && GE_HAS_PHYSICS3D
    Physics3D::Get().Clear();
#endif
    m_simPaused = false;
    ErrorCode err = ErrorCode::Ok;
    if (!SceneSerializer::LoadFromFile(*m_scene, scenePath, &err)) {
        GE_WARNF("scene", ErrorCode::SceneParseFailed, "Failed to load scene '%s' (code %d)",
                 scenePath.c_str(), ToInt(err));
        return false;
    }
    m_loadedPath = scenePath;
    m_requestedScenePath = scenePath;
    ++m_sceneGeneration;
    GE_INFOF("scene", ErrorCode::Ok, "Opened project '%s' (scene='%s')", root.c_str(),
             scenePath.c_str());
    return true;
}

void RegisterDefaultEngineModules(Application& app) {
    app.RegisterModule(std::make_unique<SceneModule>(app.Options().scenePath));
}

} // namespace ge
