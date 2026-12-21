#pragma once

// Vulkan implementation of the 2D SpriteBatchRenderer backend (sprites + HUD). Draws into the
// swapchain main render pass of the current VulkanContext frame. Only compiled when
// GE_HAVE_VULKAN == 1.

#include "math/Math.h"

#include <string>

namespace ge {
struct TextureData;
}

namespace ge::vksprite {

void* Create();
void Destroy(void* state);

bool Initialize(void* state);
void Shutdown(void* state);
bool IsInitialized(const void* state);

void Begin(void* state, const Mat4& viewProj, int viewportWidth, int viewportHeight,
           const Vec4& clearColor, bool clear);
void DrawSprite(void* state, const TextureData* tex, const Mat4& model, float width, float height,
                const Vec4& color, bool flipX, bool flipY, bool additive = false);
void DrawSpriteUV(void* state, const TextureData* tex, const Mat4& model, float width, float height,
                  const Vec4& color, bool flipX, bool flipY, float u0, float v0, float u1, float v1,
                  bool additive = false);
void BeginHud(void* state, int viewportWidth, int viewportHeight);
void DrawHudRect(void* state, float x, float y, float w, float h, const Vec4& color);
void DrawHudLine(void* state, float x1, float y1, float x2, float y2, float thickness,
                 const Vec4& color);
float DrawHudText(void* state, const std::string& text, float x, float y, float pixelHeight,
                  const Vec4& color);
void End(void* state);

int LastDrawCalls(const void* state);
int LastSprites(const void* state);

} // namespace ge::vksprite