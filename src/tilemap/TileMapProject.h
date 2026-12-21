#pragma once

// GEngine 4.0 tile map project data model.
//
// .getilemap is a JSON document ("format": "GEngine.TileMap", format_version 1) describing a
// tile grid, one or more atlas tilesets, ordered layers (row-major int gid arrays, 0 = empty),
// optional per-cell collision overrides and optional spawn objects. The same model is filled by
// importing Tiled .tmx / .tsx / .tmj files (see ImportTiled).
//
// Coordinate convention: row 0 is the TOP row. Tile (col, row) occupies the local rectangle
// x in [col*tileWidth, (col+1)*tileWidth], y in [-(row+1)*tileHeight, -row*tileHeight] so the
// node's local +Y axis points up (matching the legacy TileMapComponent grid).

#include "nlohmann/json.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace ge {

struct TileSetDef {
    std::string name;
    std::string image; // project-relative image path (e.g. assets/textures/tileset_demo.png)
    int tileWidth = 16;
    int tileHeight = 16;
    int columns = 0; // atlas columns (0 = unknown / derived at load time)
    int rows = 0;    // atlas rows
    int margin = 0;  // atlas border margin in pixels
    int spacing = 0; // gap between tiles in pixels
    int firstGid = 1; // global gid of the first tile of this tileset (Tiled convention)
    int imageWidth = 0;  // atlas image width in pixels (0 = unknown)
    int imageHeight = 0; // atlas image height in pixels (0 = unknown)
    std::vector<int> solidGids; // global gids that are solid by default

    int TileCount() const { return columns > 0 && rows > 0 ? columns * rows : 0; }
};

struct TileLayer {
    std::string name;
    bool visible = true;
    float opacity = 1.0f;
    std::vector<int> data; // row-major gids, size = width * height, 0 = empty
    // Per-cell collision override, same size as data:
    //   0 = inherit from the tile gid (tileset.solidGids), 1 = force solid, 2 = force non-solid.
    // Empty vector means every cell inherits.
    std::vector<uint8_t> collision;
};

struct TileObject {
    std::string name;
    float x = 0.0f; // tile-space x (pixels, Tiled convention)
    float y = 0.0f; // tile-space y (pixels, top-down)
    int gid = 0;
};

struct AtlasRect {
    int tilesetIndex = -1;
    int localId = 0; // id inside the tileset (0-based)
    int x = 0;
    int y = 0;
    int w = 0;
    int h = 0;
    float u0 = 0.0f;
    float v0 = 0.0f;
    float u1 = 1.0f;
    float v1 = 1.0f;
};

struct TileMapData {
    std::string format = "GEngine.TileMap";
    int formatVersion = 1;
    int width = 16;  // tiles horizontally
    int height = 12; // tiles vertically
    int tileWidth = 16;
    int tileHeight = 16;

    std::vector<TileSetDef> tilesets;
    std::vector<TileLayer> layers;
    std::vector<TileObject> objects;

    std::string sourcePath; // file this document was loaded from (empty for new maps)

    // ---- serialization ----
    nlohmann::json ToJson() const;
    bool FromJson(const nlohmann::json& doc, std::string* outError = nullptr);
    bool SaveToFile(const std::string& path, std::string* outError = nullptr) const;
    // Loads a .getilemap JSON file, or imports a Tiled .tmx/.tmj/.json file by extension.
    bool LoadFromFile(const std::string& path, std::string* outError = nullptr);
    bool Validate(std::string* outError = nullptr) const;

    // ---- layer / grid editing ----
    int LayerCount() const { return static_cast<int>(layers.size()); }
    int AddLayer(const std::string& name = "Layer");
    bool RemoveLayer(int index);
    bool RenameLayer(int index, const std::string& name);
    void SetLayerVisible(int index, bool visible);
    void SetLayerOpacity(int index, float opacity);

    // Resizes the grid to newWidth x newHeight, keeping the overlapping region of every layer.
    void Resize(int newWidth, int newHeight);

    int GetTile(int layer, int col, int row) const;
    bool SetTile(int layer, int col, int row, int gid);
    // value: 0 = inherit, 1 = solid, 2 = non-solid.
    bool SetCollision(int layer, int col, int row, uint8_t value);
    uint8_t GetCollisionOverride(int layer, int col, int row) const;

    // Flood fill (4-connected) on one layer; returns the number of changed cells.
    int FloodFill(int layer, int col, int row, int newGid);
    // Inclusive rectangle fill (normalizes reversed corners); returns the number of changed cells.
    int FillRect(int layer, int x0, int y0, int x1, int y1, int gid);

    // ---- atlas / collision queries ----
    int TilesetIndexForGid(int gid) const;
    bool GidToAtlas(int gid, AtlasRect& out) const;
    bool IsSolidGid(int gid) const;
    // Solid state of one cell on one layer (override wins over gid default).
    bool IsCellSolid(int layer, int col, int row) const;
    // Union over all visible/any layers: true when any layer marks the cell solid.
    bool IsCellSolidUnion(int col, int row) const;
    int CountSolidCells() const;

    // ---- Tiled import ----
    // Parses a Tiled .tmx (CSV / uncompressed base64), external .tsx, or .tmj/.json map.
    static bool ImportTiled(const std::string& path, TileMapData& out, std::string* outError = nullptr);

private:
    void EnsureLayerSize(TileLayer& layer) const;
    void EnsureCollisionSize(TileLayer& layer, bool force = false) const;
    bool ParseTmx(const std::string& path, std::string* outError);
    bool ParseTsx(const std::string& path, TileSetDef& out, std::string* outError);
    bool ParseTiledJson(const std::string& path, std::string* outError);
};

} // namespace ge
