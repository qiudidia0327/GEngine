#pragma once

// Vulkan implementation of the 3D SceneRenderer backend. SceneRenderer dispatches here when
// VulkanContext is active; everything lives in an opaque state block owned by SceneRenderer.
// Only compiled when GE_HAVE_VULKAN == 1 (see CMakeLists.txt).

#include "math/Math.h"

namespace ge {
class Scene;
struct RenderStats;
} // namespace ge

namespace ge::vkscene {

void* Create();
void Destroy(void* state);

bool Initialize(void* state);
void Shutdown(void* state);
bool IsInitialized(const void* state);

// Draws into the swapchain main render pass of the current VulkanContext frame. Records the
// directional shadow map pass first (before the main pass opens) and then opens the main pass
// if nobody has yet. Returns false when no Vulkan frame is active.
bool RenderIntoActiveFrame(void* state, Scene& scene, const Mat4& view, const Mat4& proj,
                           int width, int height, bool drawGrid, RenderStats* outStats,
                           const Vec4* clearColorOverride);

// Renders into an offscreen RGBA8 image synchronously and returns the ImGui texture handle
// (VkDescriptorSet registered through VulkanContext texture hooks; 0 on failure).
unsigned long long RenderToTexture(void* state, Scene& scene, const Mat4& view, const Mat4& proj,
                                   int width, int height, bool drawGrid, RenderStats* outStats,
                                   const Vec4* clearColorOverride);

void ReleasePreview(void* state);
int PreviewWidth(const void* state);
int PreviewHeight(const void* state);
RenderStats LastStats(const void* state);

} // namespace ge::vkscene