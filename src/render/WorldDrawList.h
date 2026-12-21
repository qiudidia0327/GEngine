#pragma once

#include "math/Math.h"
#include "resource/Resource.h"
#include "resource/ResourceHandle.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace ge {

// Per-frame immediate-mode world-space sprite queue.
// Scripts enqueue sprites through ge.draw_sheet / ge.draw_sprite_uv / ge.draw_quad; the runtime
// 2D renderer draws them (batched by texture inside SpriteBatchRenderer) after scene sprites and
// before the screen-space HUD, then clears the queue. Designed for horde-scale rendering:
// thousands of sprites sharing one atlas become a single vertex batch / draw call.
struct WorldSpriteCmd {
    int texHandle = -1; // -1 = untextured white quad; >= 0 = index into WorldDrawList textures
    float x = 0.0f;
    float y = 0.0f;
    float w = 1.0f;
    float h = 1.0f;
    float rotation = 0.0f;
    float u0 = 0.0f;
    float v0 = 0.0f;
    float u1 = 1.0f;
    float v1 = 1.0f;
    Vec4 color{1.0f, 1.0f, 1.0f, 1.0f};
    bool flipX = false;
    bool flipY = false;
    bool additive = false;
};

class WorldDrawList {
public:
    static WorldDrawList& Get();

    // Loads (or reuses) a texture by project-relative path and returns an integer sprite handle.
    // Returns -1 if the texture cannot be loaded. Handles stay valid until ClearTextureCache().
    int LoadSprite(const std::string& path);
    // Handle 0 is reserved for an untextured white quad; returns nullptr for invalid handles.
    const TextureData* ResolveTexture(int handle) const;
    int TextureCount() const { return static_cast<int>(m_textures.size()); }

    void DrawSheet(int handle, float x, float y, float w, float h, int cols, int rows, int frame,
                   float rotation, const Vec4& color, bool flipX, bool flipY);
    // Bulk variant of DrawSheet for horde-scale scenes: `data` holds `bytes / 48` little-endian
    // float32 records of 12 values each:
    //   x, y, w, h, frame, rotation, r, g, b, a, flipX, flipY
    // (a trailing partial record is ignored). Returns the number of sprites enqueued. One call
    // replaces thousands of per-sprite Lua->C++ crossings.
    int DrawSheetBatch(int handle, int cols, int rows, const char* data, size_t bytes);
    void DrawSpriteUV(int handle, float x, float y, float w, float h, float u0, float v0, float u1,
                      float v1, float rotation, const Vec4& color, bool flipX, bool flipY);
    void DrawQuad(float x, float y, float w, float h, float rotation, const Vec4& color);
    // Untextured colored particle quad. additive=true uses premultiplied-style
    // additive blending in the renderer (SRC_ALPHA, ONE).
    void DrawParticle(float x, float y, float w, float h, float rotation, const Vec4& color,
                      bool additive);

    const std::vector<WorldSpriteCmd>& Sprites() const { return m_sprites; }
    size_t CommandCount() const { return m_sprites.size(); }
    void Clear();
    // Drops cached texture handles and any queued commands (call on scene/project switches).
    void ClearTextureCache();

private:
    static constexpr size_t kMaxSprites = 32768; // guard against runaway scripts
    std::vector<WorldSpriteCmd> m_sprites;
    std::unordered_map<std::string, int> m_handleByPath;
    std::vector<ResourceHandle<TextureData>> m_textures;
};

} // namespace ge