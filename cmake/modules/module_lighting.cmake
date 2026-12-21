# GEngine 4.1.0 lighting system upgrade (module_lighting)
# Owned by the lighting sub-agent. Included after the ge_scene / ge_editor targets are defined.
# Note: src/components/LightComponent.cpp is already listed in the ge_scene source list in the
# root CMakeLists.txt, so it is NOT added again here (duplicate sources would break the build).

# Data-plane global lighting settings (singleton, JSON persistence, hot reload, light collection).
target_sources(ge_scene PRIVATE
    ${CMAKE_SOURCE_DIR}/src/render/LightingSettings.cpp
)

# Editor lighting panel (embedded in the 3D viewport overlay + LightComponent inspector override).
target_sources(ge_editor PRIVATE
    ${CMAKE_SOURCE_DIR}/src/editor/lighting/LightingPanel.cpp
)
