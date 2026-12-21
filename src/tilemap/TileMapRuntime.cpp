#include "tilemap/TileMapRuntime.h"

#include "components/TileMapComponent.h"
#include "render/SpriteBatchRenderer.h"
#include "resource/ResourceHandle.h"
#include "resource/ResourceManager.h"
#include "scene/Node.h"
#include "scene/Scene.h"

#include <functional>
#include <unordered_map>

namespace ge {

namespace {

// Local tile-space center of a cell (row 0 on top, +Y up).
Vec2 TileLocalCenter(int col, int row, float tileW, float tileH) {
    return Vec2{(static_cast<float>(col) + 0.5f) * tileW,
                -(static_cast<float>(row) + 0.5f) * tileH};
}

} // namespace

void TileMapRuntime::CollectQuadsForNode(const Node& node, std::vector<TileQuad>& out) {
    const TileMapComponent* tm = node.GetComponent<TileMapComponent>();
    if (tm == nullptr || !tm->visible) return;

    // Legacy v1 grid.
    if (tm->columns > 0 && tm->rows > 0 && !tm->tiles.empty()) {
        const float cw = tm->cellSize.x > 0.0f ? tm->cellSize.x : 1.0f;
        const float ch = tm->cellSize.y > 0.0f ? tm->cellSize.y : 1.0f;
        for (int r = 0; r < tm->rows; ++r) {
            for (int c = 0; c < tm->columns; ++c) {
                const std::string& path = tm->TileAt(c, r);
                if (path.empty()) continue;
                const Vec2 local = TileLocalCenter(c, r, cw, ch);
                const Vec3 world = node.WorldMatrix().TransformPoint(Vec3{local.x, local.y, 0.0f});
                TileQuad q;
                q.texturePath = path;
                q.center = Vec2{world.x, world.y};
                q.size = Vec2{cw, ch};
                q.color = tm->color;
                q.u0 = 0.0f; q.v0 = 0.0f; q.u1 = 1.0f; q.v1 = 1.0f;
                q.layerOrder = static_cast<int>(out.size());
                out.push_back(std::move(q));
            }
        }
    }

    // V2 map project (enumeration only uses already-loaded data; no file IO / GPU).
    const TileMapData& map = tm->map;
    if (map.LayerCount() == 0) return;
    for (int li = 0; li < map.LayerCount(); ++li) {
        const TileLayer& layer = map.layers[li];
        if (!layer.visible || layer.opacity <= 0.0f) continue;
        for (int r = 0; r < map.height; ++r) {
            for (int c = 0; c < map.width; ++c) {
                const size_t idx = static_cast<size_t>(r) * map.width + c;
                if (idx >= layer.data.size()) continue;
                const int gid = layer.data[idx];
                if (gid <= 0) continue;
                AtlasRect atlas;
                if (!map.GidToAtlas(gid, atlas)) continue;
                const TileSetDef& ts = map.tilesets[atlas.tilesetIndex];
                const Vec2 local = TileLocalCenter(c, r, map.tileWidth, map.tileHeight);
                const Vec3 world = node.WorldMatrix().TransformPoint(Vec3{local.x, local.y, 0.0f});
                TileQuad q;
                q.texturePath = ts.image;
                q.center = Vec2{world.x, world.y};
                q.size = Vec2{static_cast<float>(map.tileWidth), static_cast<float>(map.tileHeight)};
                q.color = tm->color;
                q.color.w *= layer.opacity;
                q.u0 = atlas.u0; q.v0 = atlas.v0; q.u1 = atlas.u1; q.v1 = atlas.v1;
                q.gid = gid;
                q.layerOrder = static_cast<int>(out.size());
                out.push_back(std::move(q));
            }
        }
    }
}

void TileMapRuntime::CollectQuads(const Scene& scene, std::vector<TileQuad>& out) {
    const Node* root = scene.Root();
    if (root == nullptr) return;
    std::function<void(const Node*)> visit = [&](const Node* node) {
        if (node == nullptr) return;
        CollectQuadsForNode(*node, out);
        for (const auto& child : node->Children()) {
            if (child && child->IsActiveInHierarchy()) visit(child.get());
        }
    };
    visit(root);
}

void TileMapRuntime::DrawScene(Scene& scene, SpriteBatchRenderer& batch) {
    std::unordered_map<std::string, ResourceHandle<TextureData>> textureCache;

    auto drawLegacyGrid = [&](Node* node, const TileMapComponent* tm) {
        if (tm->columns <= 0 || tm->rows <= 0) return;
        const float cw = tm->cellSize.x > 0.0f ? tm->cellSize.x : 1.0f;
        const float ch = tm->cellSize.y > 0.0f ? tm->cellSize.y : 1.0f;
        for (int r = 0; r < tm->rows; ++r) {
            for (int c = 0; c < tm->columns; ++c) {
                const std::string& path = tm->TileAt(c, r);
                if (path.empty()) continue;
                auto it = textureCache.find(path);
                if (it == textureCache.end()) {
                    it = textureCache.emplace(path,
                                              ResourceManager::Get().LoadOrNull<TextureData>(path))
                             .first;
                }
                const TextureData* tex = it->second.Get();
                if (tex == nullptr) continue;
                const Vec2 local = TileLocalCenter(c, r, cw, ch);
                const Mat4 model = node->WorldMatrix() * Mat4::Translation(local.x, local.y, 0.0f);
                batch.DrawSprite(tex, model, cw, ch, tm->color, false, false);
            }
        }
    };

    auto drawV2Map = [&](Node* node, TileMapComponent* tm) {
        if (!tm->EnsureMapLoaded()) return;
        const TileMapData& map = tm->map;
        if (map.LayerCount() == 0) return;
        for (int li = 0; li < map.LayerCount(); ++li) {
            const TileLayer& layer = map.layers[li];
            if (!layer.visible || layer.opacity <= 0.0f) continue;
            for (int r = 0; r < map.height; ++r) {
                for (int c = 0; c < map.width; ++c) {
                    const size_t idx = static_cast<size_t>(r) * map.width + c;
                    if (idx >= layer.data.size()) continue;
                    const int gid = layer.data[idx];
                    if (gid <= 0) continue;
                    AtlasRect atlas;
                    if (!map.GidToAtlas(gid, atlas)) continue;
                    const TileSetDef& ts = map.tilesets[atlas.tilesetIndex];
                    auto it = textureCache.find(ts.image);
                    if (it == textureCache.end()) {
                        it = textureCache.emplace(
                                          ts.image,
                                          ResourceManager::Get().LoadOrNull<TextureData>(ts.image))
                                 .first;
                    }
                    const TextureData* tex = it->second.Get();
                    if (tex == nullptr) continue;
                    const Vec2 local = TileLocalCenter(c, r, map.tileWidth, map.tileHeight);
                    const Mat4 model = node->WorldMatrix() * Mat4::Translation(local.x, local.y, 0.0f);
                    Vec4 color = tm->color;
                    color.w *= layer.opacity;
                    batch.DrawSpriteUV(tex, model, static_cast<float>(map.tileWidth),
                                       static_cast<float>(map.tileHeight), color, false, false,
                                       atlas.u0, atlas.v0, atlas.u1, atlas.v1);
                }
            }
        }
    };

    std::function<void(Node*)> visit = [&](Node* node) {
        if (node == nullptr) return;
        if (auto* tm = node->GetComponent<TileMapComponent>()) {
            if (tm->visible && tm->color.w > 0.0f) {
                drawLegacyGrid(node, tm);
                drawV2Map(node, tm);
            }
        }
        for (const auto& child : node->Children()) {
            if (child && child->IsActiveInHierarchy()) visit(child.get());
        }
    };
    if (scene.Root() != nullptr) visit(scene.Root());
}

} // namespace ge
