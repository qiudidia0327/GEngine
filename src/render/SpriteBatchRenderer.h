#pragma once

#include "math/Math.h"

#include <memory>
#include <string>

namespace ge {

struct TextureData;

// 2D renderer: textured sprite batch for SpriteComponent plus a screen-space HUD layer
// (built-in 5x7 bitmap font + solid rectangles). Used by the standalone runtime so 2D projects
// actually render outside the editor viewport. Uses the Vulkan backend when VulkanContext is
// active, otherwise OpenGL 3.3 core. All GPU calls happen only when Initialize() succeeds on a
// live renderer context; headless runs never create a SpriteBatchRenderer.
class SpriteBatchRenderer {
public:
    SpriteBatchRenderer();
    ~SpriteBatchRenderer();
    SpriteBatchRenderer(const SpriteBatchRenderer&) = delete;
    SpriteBatchRenderer& operator=(const SpriteBatchRenderer&) = delete;

    bool Initialize();
    void Shutdown();
    bool IsInitialized() const;

    // Starts a world-space 2D pass. When clear is true the framebuffer is cleared with
    // clearColor (2D-only scenes); pass false to draw on top of an existing 3D frame.
    void Begin(const Mat4& viewProj, int viewportWidth, int viewportHeight, const Vec4& clearColor,
               bool clear);
    // World-space sprite centered on the model origin; width/height are in world units.
    void DrawSprite(const TextureData* tex, const Mat4& model, float width, float height,
                    const Vec4& color, bool flipX, bool flipY);
    // Same as DrawSprite but samples an explicit UV sub-rectangle (sprite atlas / sheet frame).
    void DrawSpriteUV(const TextureData* tex, const Mat4& model, float width, float height,
                      const Vec4& color, bool flipX, bool flipY, float u0, float v0, float u1,
                      float v1);
    // Fast path for immediate-mode world sprites (WorldDrawList): identical output to
    // DrawSpriteUV(Translation(cx, cy) * RotationZ(rotation), ...) but skips building a Mat4 and
    // transforming four points per sprite. rotation == 0 takes the axis-aligned branch.
    void DrawWorldSpriteUV(const TextureData* tex, float cx, float cy, float w, float h,
                           float rotation, const Vec4& color, bool flipX, bool flipY, float u0,
                           float v0, float u1, float v1, bool additive = false);

    // Switches to screen-space HUD coordinates (pixels, origin top-left, y down).
    void BeginHud(int viewportWidth, int viewportHeight);
    void DrawHudRect(float x, float y, float w, float h, const Vec4& color);
    // Rotated thick line in HUD pixel space (rendered as a textured-white quad).
    void DrawHudLine(float x1, float y1, float x2, float y2, float thickness, const Vec4& color);
    float DrawHudText(const std::string& text, float x, float y, float pixelHeight, const Vec4& color);
    void End();

    int LastDrawCalls() const;
    int LastSprites() const;

    // True when the built-in bitmap font contains a glyph for every printable ASCII char.
    static bool HasBuiltinFont();

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
    void* m_vk = nullptr; // ge::vksprite::State* when the Vulkan backend is active
};

} // namespace ge