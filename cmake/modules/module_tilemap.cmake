# GEngine 4.1.0 TileMap module fragment.
# Data model + Tiled import (ge_scene), runtime atlas renderer + component V2 (ge_scene),
# Lua bindings (ge_scripting) and the editor workspace (ge_editor).
target_sources(ge_scene PRIVATE
    ${CMAKE_SOURCE_DIR}/src/tilemap/TileMapProject.cpp
    ${CMAKE_SOURCE_DIR}/src/tilemap/TileMapRuntime.cpp
    ${CMAKE_SOURCE_DIR}/src/components/TileMapComponent.cpp
)

target_sources(ge_scripting PRIVATE
    ${CMAKE_SOURCE_DIR}/src/tilemap/TileMapBindings.cpp
)

target_sources(ge_editor PRIVATE
    ${CMAKE_SOURCE_DIR}/src/editor/tilemap_editor/TileMapEditor.cpp
)
