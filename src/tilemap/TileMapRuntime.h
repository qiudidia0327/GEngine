#pragma once

// GEngine 4.1 tile map runtime renderer.
//
// DrawScene renders every active TileMapComponent in the scene:
//   - legacy columns/rows/tiles string grids (whole-texture sprites),
//   - V2 maps loaded from .getilemap/.tmx/.tmj (tileset atlas sub-rectangles with UVs),
//   - layers bottom-to-top, honoring layer.visible / layer.opacity and the node WorldMatrix.
//
// CollectQuads is a rendering-free enumeration used by unit tests and the editor 2D viewport:
// it produces world-space quads (center/size/UV/color/order) without touching the GPU.

#include "math/Math.h"

#include <string>
#include <vector>

namespace ge {

class Scene;
class Node;
class SpriteBatchRenderer;
struct TextureData;

struct TileQuad {
    const TextureData* texture = nullptr; // null for enumeration-only quads
    std::string texturePath;
    Vec2 center{0.0f, 0.0f}; // world-space center
    Vec2 size{1.0f, 1.0f};   // world-space full size
    Vec4 color{1.0f, 1.0f, 1.0f, 1.0f};
    float u0 = 0.0f;
    float v0 = 0.0f;
    float u1 = 1.0f;
    float v1 = 1.0f;
    int gid = 0;
    int layerOrder = 0; // monotonic draw order across the scene (bottom layer first)
};

class TileMapRuntime {
public:
    // Renders all tile maps in `scene` into `batch` (world-space 2D pass).
    static void DrawScene(Scene& scene, SpriteBatchRenderer& batch);

    // Enumerates quads for all active TileMapComponents in the scene (no GPU access).
    static void CollectQuads(const Scene& scene, std::vector<TileQuad>& out);

    // Enumerates quads for a single node's TileMapComponent (no GPU access).
    static void CollectQuadsForNode(const Node& node, std::vector<TileQuad>& out);
};

} // namespace ge
