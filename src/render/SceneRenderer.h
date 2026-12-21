#pragma once

#include "math/Math.h"

#include <memory>

namespace ge {

class Scene;

// Per-frame render statistics (used by the editor 3D viewport overlay and performance checks).
struct RenderStats {
    int drawCalls = 0;
    int triangles = 0;
    int meshes = 0;
    int culled = 0;
    int lights = 0;
};

// View-frustum extracted from a view-projection matrix (Gribb-Hartmann), used for AABB culling.
struct Frustum {
    float planes[6][4]{}; // ax + by + cz + d >= 0 means inside (normalized normals)

    static Frustum FromViewProj(const Mat4& viewProj);
    bool IntersectsAABB(const Vec3& mn, const Vec3& mx) const;
};

// Scene renderer used by the standalone runtime and the editor 3D viewport. Picks the Vulkan
// backend when VulkanContext is active (GE_HAVE_VULKAN builds) and otherwise the OpenGL 3.3 core
// backend. Features (both backends): lit meshes (MeshComponent + MaterialComponent, directional +
// up to 4 point lights, fog, rim), GPU mesh buffer cache, frustum culling, transparency sorting,
// directional shadow map, grid rendering and offscreen preview for the editor viewport.
// All GPU calls happen only when Initialize() succeeds on a live renderer context; headless runs
// never create a SceneRenderer.
class SceneRenderer {
public:
    SceneRenderer();
    ~SceneRenderer();
    SceneRenderer(const SceneRenderer&) = delete;
    SceneRenderer& operator=(const SceneRenderer&) = delete;

    bool Initialize();
    void Shutdown();
    bool IsInitialized() const;
    // True when this renderer drives the Vulkan backend (Scene3DViewport flips its preview UVs).
    bool UsingVulkan() const;

    // Renders into the currently bound framebuffer (viewport set to width x height).
    bool RenderScene(Scene& scene, const Mat4& view, const Mat4& proj, int width, int height,
                     bool drawGrid, RenderStats* outStats = nullptr,
                     const Vec4* clearColorOverride = nullptr);

    // Finds the primary active CameraComponent and builds view/proj/clearColor.
    static bool ComputeSceneCamera(Scene& scene, float aspect, Mat4& outView, Mat4& outProj,
                                   Vec4& outClearColor);

    // Offscreen render for the editor 3D viewport; returns the texture id ready for ImGui
    // (GL texture name on OpenGL, ImGui descriptor-set handle on Vulkan; 0 on failure). On
    // OpenGL the texture is vertically flipped for ImGui (uv0(0,1), uv1(1,0)); Vulkan returns
    // an upright image (uv0(0,0), uv1(1,1)).
    unsigned long long RenderToTexture(Scene& scene, const Mat4& view, const Mat4& proj, int width,
                                       int height, bool drawGrid, RenderStats* outStats = nullptr,
                                       const Vec4* clearColorOverride = nullptr);
    void ReleasePreview();
    int PreviewWidth() const;
    int PreviewHeight() const;
    RenderStats LastStats() const;

    // Orbit camera helpers for editor viewports.
    static Mat4 BuildOrbitView(const Vec3& target, float yawDeg, float pitchDeg, float distance);
    static Mat4 BuildPerspective(float fovYDeg, float aspect, float nearZ, float farZ);
    // True for orthographic projections (2D cameras). The procedural 3D gradient sky must be
    // skipped for these so the camera clearColor (and 2D sprites) are not covered by sky.
    static bool IsOrthographicProjection(const Mat4& proj);

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
    void* m_vk = nullptr; // ge::vkscene::State* when the Vulkan backend is active
};

} // namespace ge
