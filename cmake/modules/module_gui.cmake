# GEngine GUI module fragment: custom ECS-driven retained UI framework.
# Owns src/gui/*; exposes ge_gui and links it transitively into ge_scene so SceneModule,
# ge_scripting Lua bindings and both executables (GEEditor / GERuntime) share one runtime.
set(GE_GUI_SOURCES
  src/gui/GuiEcs.cpp
  src/gui/GuiSystem.cpp
  src/gui/GuiLayout.cpp
  src/gui/GuiInput.cpp
  src/gui/GuiRender.cpp
)
add_library(ge_gui STATIC ${GE_GUI_SOURCES})
target_include_directories(ge_gui PUBLIC ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(ge_gui PUBLIC ge_core)
target_link_libraries(ge_scene PUBLIC ge_gui)
target_sources(ge_scripting PRIVATE src/gui/GuiBindings.cpp)
message(STATUS "GEngine: GUI module enabled (ECS-driven UI framework, ge.gui Lua API)")