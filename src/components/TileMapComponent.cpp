#include "components/TileMapComponent.h"

#include "physics/Physics2D.h"
#include "platform/FileSystem.h"
#include "platform/Paths.h"
#include "scene/Node.h"

#include "nlohmann/json.hpp"

#include <algorithm>

namespace ge {

using json = nlohmann::json;

namespace {

json Vec2ToJson(const Vec2& v) { return json::array({v.x, v.y}); }
json Vec4ToJson(const Vec4& v) { return json::array({v.x, v.y, v.z, v.w}); }

Vec2 Vec2FromJson(const json& j, const Vec2& fallback) {
    if (!j.is_array() || j.size() < 2) return fallback;
    Vec2 v = fallback;
    if (j[0].is_number()) v.x = j[0].get<float>();
    if (j[1].is_number()) v.y = j[1].get<float>();
    return v;
}

Vec4 Vec4FromJson(const json& j, const Vec4& fallback) {
    if (!j.is_array() || j.size() < 4) return fallback;
    Vec4 v = fallback;
    if (j[0].is_number()) v.x = j[0].get<float>();
    if (j[1].is_number()) v.y = j[1].get<float>();
    if (j[2].is_number()) v.z = j[2].get<float>();
    if (j[3].is_number()) v.w = j[3].get<float>();
    return v;
}

} // namespace

TileMapComponent::TileMapComponent() { m_className = "TileMapComponent"; }

// ---------------------------------------------------------------------------
// Legacy v1 grid
// ---------------------------------------------------------------------------
const std::string& TileMapComponent::TileAt(int col, int row) const {
    static const std::string kEmpty;
    if (col < 0 || row < 0 || col >= columns || row >= rows) return kEmpty;
    const size_t index = static_cast<size_t>(row) * static_cast<size_t>(columns) +
                         static_cast<size_t>(col);
    if (index >= tiles.size()) return kEmpty;
    return tiles[index];
}

void TileMapComponent::Resize(int newColumns, int newRows) {
    if (newColumns < 1) newColumns = 1;
    if (newRows < 1) newRows = 1;
    if (newColumns == columns && newRows == rows) {
        tiles.resize(static_cast<size_t>(columns) * static_cast<size_t>(rows));
        return;
    }
    const bool hadLayout = tiles.size() == static_cast<size_t>(columns) * static_cast<size_t>(rows);
    std::vector<std::string> next(static_cast<size_t>(newColumns) * static_cast<size_t>(newRows));
    if (hadLayout) {
        const int copyCols = columns < newColumns ? columns : newColumns;
        const int copyRows = rows < newRows ? rows : newRows;
        for (int r = 0; r < copyRows; ++r) {
            for (int c = 0; c < copyCols; ++c) {
                next[static_cast<size_t>(r) * static_cast<size_t>(newColumns) +
                     static_cast<size_t>(c)] =
                    tiles[static_cast<size_t>(r) * static_cast<size_t>(columns) +
                          static_cast<size_t>(c)];
            }
        }
    }
    columns = newColumns;
    rows = newRows;
    tiles = std::move(next);
}

// ---------------------------------------------------------------------------
// V2 map loading / collision
// ---------------------------------------------------------------------------
bool TileMapComponent::EnsureMapLoaded(bool forceReload) {
    // Embedded document (editor-created / test-injected) is already available.
    if (mapPath.empty()) return map.LayerCount() > 0;

    std::string resolved = mapPath;
    if (!fs::IsRegularFile(resolved)) {
        const std::string byRoot = fs::JoinPath(paths::ProjectRoot(), mapPath);
        if (fs::IsRegularFile(byRoot)) resolved = byRoot;
    }
    if (!fs::IsRegularFile(resolved)) {
        m_mapLoaded = false;
        return false;
    }
    const int64_t mtime = fs::ModifiedTimeMs(resolved);
    if (!forceReload && m_mapLoaded && mtime == m_mapMtimeMs && map.LayerCount() > 0) return true;

    TileMapData loaded;
    std::string error;
    if (!loaded.LoadFromFile(resolved, &error)) {
        m_mapLoaded = false;
        return false;
    }
    map = std::move(loaded);
    m_mapMtimeMs = mtime;
    m_mapLoaded = true;
    return true;
}

bool TileMapComponent::SolidAt(int col, int row) {
    if (!collisionEnabled) return false;
    if (!EnsureMapLoaded()) return false;
    return map.IsCellSolidUnion(col, row);
}

void TileMapComponent::RebuildCollision() {
    Node* node = GetNode();
    if (node == nullptr) return;
    Physics2D& physics = Physics2D::Get();
    if (!physics.IsInitialized()) return;
    if (m_collisionRebuilding) return;
    m_collisionRebuilding = true;

    if (!collisionEnabled || !EnsureMapLoaded() || map.CountSolidCells() == 0) {
        physics.RemoveNodeFixtures(node, this);
        m_collisionRebuilding = false;
        return;
    }

    // Merge solid cells per row into horizontal rectangle runs (fewer fixtures, stable contacts).
    std::vector<StaticBoxRect> boxes;
    boxes.reserve(static_cast<size_t>(map.height) * map.width);
    for (int r = 0; r < map.height; ++r) {
        int c = 0;
        while (c < map.width) {
            if (!map.IsCellSolidUnion(c, r)) {
                ++c;
                continue;
            }
            const int start = c;
            while (c < map.width && map.IsCellSolidUnion(c, r)) ++c;
            const int runLength = c - start;
            const float cx = (static_cast<float>(start) + runLength * 0.5f) * map.tileWidth;
            const float cy = -(static_cast<float>(r) + 0.5f) * map.tileHeight;
            boxes.push_back(StaticBoxRect{
                Vec2{cx, cy},
                Vec2{runLength * map.tileWidth * 0.5f, map.tileHeight * 0.5f}});
        }
    }
    physics.SetNodeStaticBoxes(node, this, boxes);
    m_collisionRebuilding = false;
}

void TileMapComponent::OnAttach() { RebuildCollision(); }

void TileMapComponent::OnDetach() {
    Node* node = GetNode();
    if (node != nullptr && Physics2D::Get().IsInitialized()) {
        Physics2D::Get().RemoveNodeFixtures(node, this);
    }
}

// ---------------------------------------------------------------------------
// JSON serialization (new fields + legacy v1 fields)
// ---------------------------------------------------------------------------
void WriteTileMapComponentFields(const TileMapComponent& component, json& j) {
    // Legacy v1 grid.
    j["columns"] = component.columns;
    j["rows"] = component.rows;
    j["cellSize"] = Vec2ToJson(component.cellSize);
    j["color"] = Vec4ToJson(component.color);
    j["visible"] = component.visible;
    j["tiles"] = component.tiles;

    // V2 map project.
    j["mapPath"] = component.mapPath;
    j["collisionEnabled"] = component.collisionEnabled;
    // Embed the map document when it has no external file (editor-created unsaved maps),
    // so scenes remain self-contained. External maps are referenced by mapPath only.
    if (component.mapPath.empty() && component.map.LayerCount() > 0) {
        j["mapData"] = component.map.ToJson();
    }
}

void ReadTileMapComponentFields(TileMapComponent& component, const json& j) {
    // Legacy v1 fields (old scenes keep loading).
    component.columns = j.value("columns", component.columns);
    component.rows = j.value("rows", component.rows);
    if (j.contains("cellSize")) component.cellSize = Vec2FromJson(j["cellSize"], component.cellSize);
    if (j.contains("color")) component.color = Vec4FromJson(j["color"], component.color);
    component.visible = j.value("visible", component.visible);
    if (j.contains("tiles") && j["tiles"].is_array()) {
        component.tiles.clear();
        for (const auto& cell : j["tiles"]) {
            component.tiles.push_back(cell.is_string() ? cell.get<std::string>() : std::string());
        }
        component.Resize(component.columns, component.rows);
    }

    // V2 fields.
    component.mapPath = j.value("mapPath", std::string());
    component.collisionEnabled = j.value("collisionEnabled", false);
    if (j.contains("mapData") && j["mapData"].is_object()) {
        TileMapData embedded;
        std::string error;
        if (embedded.FromJson(j["mapData"], &error)) {
            component.map = std::move(embedded);
            component.m_mapLoaded = true;
            component.m_mapMtimeMs = 0;
        }
    }
}

} // namespace ge
