#include "tilemap/TileMapBindings.h"

#include "components/TileMapComponent.h"
#include "scene/Node.h"

#include <memory>
#include <string>

namespace ge {

void RegisterTileMapBindings(sol::table& ge, LuaVM& vm) {
    (void)vm;

    // Attach (or reuse) a TileMapComponent on a node and load a .getilemap/.tmx map.
    ge.set_function("tilemap_set_map", [](Node* node, const std::string& path) -> bool {
        if (node == nullptr) return false;
        TileMapComponent* tm = node->GetComponent<TileMapComponent>();
        if (tm == nullptr) {
            tm = node->AddComponent(std::make_unique<TileMapComponent>());
        }
        if (tm == nullptr) return false;
        tm->mapPath = path;
        return tm->EnsureMapLoaded(true);
    });

    // Read a gid from a layer (0 = empty).
    ge.set_function("tilemap_get_tile", [](Node* node, int layer, int col, int row) -> int {
        TileMapComponent* tm = node != nullptr ? node->GetComponent<TileMapComponent>() : nullptr;
        if (tm == nullptr || !tm->EnsureMapLoaded()) return 0;
        return tm->map.GetTile(layer, col, row);
    });

    // Write a gid on a layer.
    ge.set_function("tilemap_set_tile",
                    [](Node* node, int layer, int col, int row, int gid) -> bool {
                        TileMapComponent* tm =
                            node != nullptr ? node->GetComponent<TileMapComponent>() : nullptr;
                        if (tm == nullptr || !tm->EnsureMapLoaded()) return false;
                        return tm->map.SetTile(layer, col, row, gid);
                    });

    // Save the loaded map document to a .getilemap file.
    ge.set_function("tilemap_save", [](Node* node, const std::string& path) -> bool {
        TileMapComponent* tm = node != nullptr ? node->GetComponent<TileMapComponent>() : nullptr;
        if (tm == nullptr || !tm->EnsureMapLoaded()) return false;
        return tm->map.SaveToFile(path);
    });

    // Enable/disable tile static collision and rebuild fixtures.
    ge.set_function("tilemap_set_collision", [](Node* node, bool enabled) -> bool {
        TileMapComponent* tm = node != nullptr ? node->GetComponent<TileMapComponent>() : nullptr;
        if (tm == nullptr) return false;
        tm->collisionEnabled = enabled;
        tm->RebuildCollision();
        return true;
    });
}

} // namespace ge
