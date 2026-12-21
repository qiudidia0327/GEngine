#pragma once

// GEngine 4.0 TileMapComponent V2.
//
// Two coexisting modes:
//   1. Legacy v1 grid: columns/rows/cellSize/color/visible/tiles (string texture paths),
//      fully readable/writable by old scenes.
//   2. V2 map project: mapPath points at a .getilemap / .tmx / .tmj file (TileMapData),
//      rendered with atlas UVs by TileMapRuntime and optionally colliding as merged static
//      box fixtures via Physics2D.
//
// The GE_TILEMAP_COMPONENT_V2 define makes ComponentRegistry.cpp route JSON through
// WriteTileMapComponentFields / ReadTileMapComponentFields (implemented in TileMapComponent.cpp).

#define GE_TILEMAP_COMPONENT_V2 1

#include "components/Component.h"
#include "math/Math.h"
#include "tilemap/TileMapProject.h"

#include <string>
#include <vector>

namespace ge {

class TileMapComponent : public Component {
public:
    TileMapComponent();

    // ---- legacy v1 grid (row-major texture path strings) ----
    int columns = 4;
    int rows = 3;
    Vec2 cellSize{1.0f, 1.0f};
    Vec4 color{1.0f, 1.0f, 1.0f, 1.0f};
    bool visible = true;
    std::vector<std::string> tiles;

    // Returns the tile path at (col,row) or an empty string when out of range / blank.
    const std::string& TileAt(int col, int row) const;
    // Resizes the grid to newColumns x newRows, keeping the overlapping region.
    void Resize(int newColumns, int newRows);

    // ---- V2 map project ----
    // Project-relative path to a .getilemap / .tmx / .tmj map file. Empty when the embedded
    // `map` data is used directly (editor unsaved document).
    std::string mapPath;
    // Loaded map document (populated by EnsureMapLoaded or by the editor).
    TileMapData map;
    // When true and the map has solid cells, static box fixtures are attached to the node body.
    bool collisionEnabled = false;

    // Loads mapPath (cached by file mtime); forceReload bypasses the cache. Returns false when
    // no map is available.
    bool EnsureMapLoaded(bool forceReload = false);
    // Solid state of a tile cell (union across map layers); false when collision is disabled.
    bool SolidAt(int col, int row);
    // Rebuilds the node's tile static fixtures from the current map (called on attach and after
    // map edits). Safe to call repeatedly; removes tile fixtures when nothing is solid.
    void RebuildCollision();

    void OnAttach() override;
    void OnDetach() override;

private:
    int64_t m_mapMtimeMs = 0;
    bool m_mapLoaded = false;
    bool m_collisionRebuilding = false;

    friend void WriteTileMapComponentFields(const TileMapComponent&, nlohmann::json&);
    friend void ReadTileMapComponentFields(TileMapComponent&, const nlohmann::json&);
};

// ComponentRegistry serialization hooks (declared here, implemented in TileMapComponent.cpp).
void WriteTileMapComponentFields(const TileMapComponent& component, nlohmann::json& j);
void ReadTileMapComponentFields(TileMapComponent& component, const nlohmann::json& j);

} // namespace ge
