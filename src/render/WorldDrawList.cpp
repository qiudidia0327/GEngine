#include "render/WorldDrawList.h"

#include "resource/ResourceManager.h"

#include <cstring>

namespace ge {

WorldDrawList& WorldDrawList::Get() {
    static WorldDrawList instance;
    return instance;
}

int WorldDrawList::LoadSprite(const std::string& path) {
    if (path.empty()) return -1;
    auto it = m_handleByPath.find(path);
    if (it != m_handleByPath.end()) return it->second;
    ResourceHandle<TextureData> handle = ResourceManager::Get().LoadOrNull<TextureData>(path);
    if (!handle.IsValid() || handle->width <= 0 || handle->height <= 0) return -1;
    const int id = static_cast<int>(m_textures.size());
    m_textures.push_back(std::move(handle));
    m_handleByPath.emplace(path, id);
    return id;
}

const TextureData* WorldDrawList::ResolveTexture(int handle) const {
    if (handle < 0 || handle >= static_cast<int>(m_textures.size())) return nullptr;
    return m_textures[static_cast<size_t>(handle)].Get();
}

void WorldDrawList::DrawSheet(int handle, float x, float y, float w, float h, int cols, int rows,
                              int frame, float rotation, const Vec4& color, bool flipX,
                              bool flipY) {
    if (cols <= 0 || rows <= 0 || m_sprites.size() >= kMaxSprites) return;
    const int total = cols * rows;
    if (total <= 0) return;
    frame = ((frame % total) + total) % total;
    const int col = frame % cols;
    const int row = frame / cols;
    const float uStep = 1.0f / static_cast<float>(cols);
    const float vStep = 1.0f / static_cast<float>(rows);
    // Inset half a texel to avoid atlas bleeding when filtering neighbouring frames.
    const float eps = 0.0005f;
    const float u0 = static_cast<float>(col) * uStep + eps;
    const float u1 = static_cast<float>(col + 1) * uStep - eps;
    const float v0 = static_cast<float>(row) * vStep + eps;
    const float v1 = static_cast<float>(row + 1) * vStep - eps;
    DrawSpriteUV(handle, x, y, w, h, u0, v0, u1, v1, rotation, color, flipX, flipY);
}

int WorldDrawList::DrawSheetBatch(int handle, int cols, int rows, const char* data, size_t bytes) {
    if (data == nullptr || cols <= 0 || rows <= 0) return 0;
    constexpr size_t kRecordBytes = 12 * sizeof(float);
    const int total = cols * rows;
    if (total <= 0) return 0;
    const size_t count = bytes / kRecordBytes;
    const float uStep = 1.0f / static_cast<float>(cols);
    const float vStep = 1.0f / static_cast<float>(rows);
    const float eps = 0.0005f; // half-texel inset, same as DrawSheet
    int pushed = 0;
    for (size_t i = 0; i < count; ++i) {
        if (m_sprites.size() >= kMaxSprites) break;
        float f[12];
        std::memcpy(f, data + i * kRecordBytes, kRecordBytes);
        if (f[2] <= 0.0f || f[3] <= 0.0f || f[9] <= 0.0f) continue;
        int frame = static_cast<int>(f[4]);
        frame = ((frame % total) + total) % total;
        const int col = frame % cols;
        const int row = frame / cols;
        WorldSpriteCmd& cmd = m_sprites.emplace_back();
        cmd.texHandle = handle;
        cmd.x = f[0];
        cmd.y = f[1];
        cmd.w = f[2];
        cmd.h = f[3];
        cmd.rotation = f[5];
        cmd.u0 = static_cast<float>(col) * uStep + eps;
        cmd.u1 = static_cast<float>(col + 1) * uStep - eps;
        cmd.v0 = static_cast<float>(row) * vStep + eps;
        cmd.v1 = static_cast<float>(row + 1) * vStep - eps;
        cmd.color = Vec4{f[6], f[7], f[8], f[9]};
        cmd.flipX = f[10] != 0.0f;
        cmd.flipY = f[11] != 0.0f;
        ++pushed;
    }
    return pushed;
}

void WorldDrawList::DrawSpriteUV(int handle, float x, float y, float w, float h, float u0,
                                 float v0, float u1, float v1, float rotation, const Vec4& color,
                                 bool flipX, bool flipY) {
    if (m_sprites.size() >= kMaxSprites) return;
    if (w <= 0.0f || h <= 0.0f || color.w <= 0.0f) return;
    WorldSpriteCmd cmd;
    cmd.texHandle = handle;
    cmd.x = x;
    cmd.y = y;
    cmd.w = w;
    cmd.h = h;
    cmd.rotation = rotation;
    cmd.u0 = u0;
    cmd.v0 = v0;
    cmd.u1 = u1;
    cmd.v1 = v1;
    cmd.color = color;
    cmd.flipX = flipX;
    cmd.flipY = flipY;
    m_sprites.push_back(cmd);
}

void WorldDrawList::DrawQuad(float x, float y, float w, float h, float rotation,
                             const Vec4& color) {
    DrawSpriteUV(-1, x, y, w, h, 0.0f, 0.0f, 1.0f, 1.0f, rotation, color, false, false);
}

void WorldDrawList::DrawParticle(float x, float y, float w, float h, float rotation,
                                  const Vec4& color, bool additive) {
    const std::size_t before = m_sprites.size();
    DrawSpriteUV(-1, x, y, w, h, 0.0f, 0.0f, 1.0f, 1.0f, rotation, color, false, false);
    if (m_sprites.size() > before) {
        m_sprites.back().additive = additive;
    }
}

void WorldDrawList::Clear() {
    m_sprites.clear();
}

void WorldDrawList::ClearTextureCache() {
    m_sprites.clear();
    m_handleByPath.clear();
    m_textures.clear();
}

} // namespace ge