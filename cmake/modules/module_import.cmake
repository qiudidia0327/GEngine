# GEngine 4.2.0 "resource import enhancement" module fragment (owner: import subagent).
#
# 1) Self-contained glTF 2.0 loader + atlas slicer live in src/import/. They are compiled into
#    ge_resource so both ResourceLoaders (runtime DecodeMesh) and AssetImport (build-time Import)
#    can use them.
# 2) AssetImport.cpp (ge_build) optionally calls ge::TileMapData from the parallel tilemap module
#    (ge_scene). Link ge_build against ge_scene so the symbols resolve at final link; the call site
#    is additionally guarded by __has_include so the tree still compiles before that module lands.

target_sources(ge_resource PRIVATE
    ${CMAKE_SOURCE_DIR}/src/import/GltfLoader.cpp
    ${CMAKE_SOURCE_DIR}/src/import/AtlasSlice.cpp
)

if(TARGET ge_scene)
    target_link_libraries(ge_build PUBLIC ge_scene)
endif()
