#pragma once

// GEngine 4.0 tile map component registration hook.
//
// TileMapComponent itself is registered by ComponentRegistry::RegisterBuiltins() when
// GE_TILEMAP_COMPONENT_V2 is defined (the registry routes JSON through
// WriteTileMapComponentFields / ReadTileMapComponentFields). This hook is invoked from
// ComponentRegistry.cpp at the end of RegisterBuiltins() and is reserved for additional
// tile-map components; it is currently a no-op so the module stays self-contained.

#include "components/ComponentRegistry.h"

namespace ge {

inline void RegisterTileMapComponents(ComponentRegistry& registry) {
    (void)registry;
}

} // namespace ge
