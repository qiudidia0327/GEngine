cmake_minimum_required(VERSION 3.20)
project(GEngine VERSION 4.0.0 LANGUAGES C CXX)

# ---------------------------------------------------------------------------
# Global settings
# ---------------------------------------------------------------------------
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Debug CACHE STRING "Build type" FORCE)
endif()
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)
foreach(cfg RELEASE DEBUG RELWITHDEBINFO MINSIZEREL)
  set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_${cfg} ${CMAKE_BINARY_DIR}/bin)
endforeach()

option(GE_AGENT_MODE "Agent isolation build: pid logs, no dialogs/hot reload, headless-friendly" OFF)
option(GE_ENABLE_TESTS "Compile GE_TEST unit/integration tests into GEEditor" ON)
option(GE_ENABLE_AI "Enable AI module (stage 15)" ON)
option(GE_BUILD_CODE_EDITOR "Enable built-in Lua code editor (stage 10)" ON)
set(GE_DEPS_MIRROR "" CACHE STRING "Optional URL prefix for GitHub dependency downloads, e.g. https://gh-proxy.com/")

# Reserved Linux platform branch (16.1): GE_PLATFORM_LINUX is defined automatically for
# non-Windows builds (see ge_options) and platform/POSIX stubs exist, but Linux is not
# officially supported yet.

# ---------------------------------------------------------------------------
# Interface options target
# ---------------------------------------------------------------------------
add_library(ge_options INTERFACE)
target_include_directories(ge_options INTERFACE ${CMAKE_SOURCE_DIR}/src)
target_compile_definitions(ge_options INTERFACE
  GE_AGENT_MODE=$<BOOL:${GE_AGENT_MODE}>
  $<$<PLATFORM_ID:Windows>:GE_PLATFORM_WINDOWS=1>
  $<$<PLATFORM_ID:Windows>:NOMINMAX>
  $<$<PLATFORM_ID:Windows>:WIN32_LEAN_AND_MEAN>
  $<$<NOT:$<PLATFORM_ID:Windows>>:GE_PLATFORM_LINUX=1>
)
if(MSVC)
  target_compile_options(ge_options INTERFACE /W4 /utf-8 /permissive- /MP)
else()
  target_compile_options(ge_options INTERFACE -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers)
endif()

# ---------------------------------------------------------------------------
# Dependencies
# ---------------------------------------------------------------------------
include(cmake/Dependencies.cmake)

# ---------------------------------------------------------------------------
# Optional Vulkan headers (dynamic loading via vulkan-1.dll; no import library required)
# ---------------------------------------------------------------------------
find_path(GE_VULKAN_INCLUDE_DIR vulkan/vulkan.h HINTS ${CMAKE_SOURCE_DIR}/.toolchain/mingw64/include ${CMAKE_CXX_COMPILER}/../../include)
if(GE_VULKAN_INCLUDE_DIR)
  set(GE_HAVE_VULKAN 1)
  target_include_directories(ge_options INTERFACE ${GE_VULKAN_INCLUDE_DIR})
  target_compile_definitions(ge_options INTERFACE GE_HAVE_VULKAN=1)
  message(STATUS "GEngine: Vulkan headers found (${GE_VULKAN_INCLUDE_DIR}) - Vulkan backend enabled (runtime loaded via vulkan-1.dll)")
else()
  set(GE_HAVE_VULKAN 0)
  target_compile_definitions(ge_options INTERFACE GE_HAVE_VULKAN=0)
  message(STATUS "GEngine: Vulkan headers not found - OpenGL backend only")
endif()

# ---------------------------------------------------------------------------
# ge_core: log, error codes, crash handling, math, platform, renderer base, app loop
# ---------------------------------------------------------------------------
set(GE_CORE_SOURCES
  src/core/ErrorCode.cpp
  src/core/CommandLine.cpp
  src/core/Application.cpp
  src/log/Logger.cpp
  src/math/Random.cpp
  src/platform/Time.cpp
  src/platform/FileSystem.cpp
  src/platform/Paths.cpp
  src/platform/Input.cpp
  src/platform/Window.cpp
  src/platform/ImageWrite.cpp
  src/render/GLRenderer.cpp
  src/render/VulkanLoader.cpp
  src/render/VulkanContext.cpp
  src/render/VulkanRenderer.cpp
)
if(WIN32)
  list(APPEND GE_CORE_SOURCES src/platform/CrashHandlerWin.cpp src/platform/HttpClientWin.cpp src/platform/ProcessWin.cpp src/platform/DesktopWin.cpp)
else()
  list(APPEND GE_CORE_SOURCES src/platform/CrashHandlerPosix.cpp src/platform/HttpClientPosix.cpp src/platform/ProcessPosix.cpp src/platform/DesktopPosix.cpp)
endif()

add_library(ge_core STATIC ${GE_CORE_SOURCES})
target_include_directories(ge_core PUBLIC ${CMAKE_SOURCE_DIR}/third_party)
target_link_libraries(ge_core PUBLIC ge_options SDL2::SDL2-static)
if(WIN32)
  target_link_libraries(ge_core PUBLIC opengl32 dbghelp winhttp psapi shell32 ole32 uuid)
endif()

# ---------------------------------------------------------------------------
# ge_resource: resource cache, refcounting, decoders (texture/mesh/audio), async, hot reload
# ---------------------------------------------------------------------------
set(GE_RESOURCE_SOURCES
  src/resource/ResourceManager.cpp
  src/resource/ResourceLoaders.cpp
  src/render/Shader.cpp
  src/render/Material.cpp
  src/platform/MiniaudioImpl.c
)
add_library(ge_resource STATIC ${GE_RESOURCE_SOURCES})
target_include_directories(ge_resource PUBLIC ${CMAKE_SOURCE_DIR}/third_party)
target_link_libraries(ge_resource PUBLIC ge_core)

# ---------------------------------------------------------------------------
# ge_audio: miniaudio playback facade (silent mode when headless / no device)
# ---------------------------------------------------------------------------
add_library(ge_audio STATIC
  src/audio/AudioSystem.cpp
)
target_link_libraries(ge_audio PUBLIC ge_core ge_resource)

# ---------------------------------------------------------------------------
# ge_scene: Node/Transform/Scene/lifecycle/JSON, components, physics (Box2D), SceneModule
# ---------------------------------------------------------------------------
set(GE_SCENE_SOURCES
  src/components/Component.cpp
  src/components/ComponentRegistry.cpp
  src/components/SpriteComponent.cpp
  src/components/SpriteAnimationComponent.cpp
  src/components/MeshComponent.cpp
  src/components/LightComponent.cpp
  src/components/MaterialComponent.cpp
  src/components/CameraComponent.cpp
  src/components/Collider2D.cpp
  src/components/RigidBody2DComponent.cpp
  src/components/AudioSourceComponent.cpp
  src/components/BehaviorComponent.cpp
  src/components/EventSheetComponent.cpp
  src/physics/Physics2D.cpp
  src/physics/Raycast3D.cpp
  src/scene/Uid.cpp
  src/scene/Node.cpp
  src/scene/Scene.cpp
  src/scene/SceneSerializer.cpp
  src/scene/Prefab.cpp
  src/scene/ProjectTemplate.cpp
  src/scene/SceneModule.cpp
  src/render/SceneRenderer.cpp
  src/render/SpriteBatchRenderer.cpp
  src/render/RuntimeTextFont.cpp
  src/render/HudDrawList.cpp
  src/render/WorldDrawList.cpp
  src/particles/ParticleSystem.cpp
  src/benchmark/Benchmark.cpp
)
if(GE_HAVE_VULKAN)
  list(APPEND GE_SCENE_SOURCES
    src/render/SceneRendererVulkan.cpp
    src/render/SpriteBatchRendererVulkan.cpp
  )
endif()
add_library(ge_scene STATIC ${GE_SCENE_SOURCES})
target_link_libraries(ge_scene PUBLIC ge_core ge_resource ge_audio box2d)
if(WIN32)
  target_link_libraries(ge_scene PRIVATE psapi)
endif()

# ---------------------------------------------------------------------------
# ge_lua: Lua 5.4.7 runtime compiled from source (no CMake project upstream)
# ---------------------------------------------------------------------------
set(GE_LUA_SOURCES
  ${lua_SOURCE_DIR}/lapi.c
  ${lua_SOURCE_DIR}/lauxlib.c
  ${lua_SOURCE_DIR}/lbaselib.c
  ${lua_SOURCE_DIR}/lcode.c
  ${lua_SOURCE_DIR}/lcorolib.c
  ${lua_SOURCE_DIR}/lctype.c
  ${lua_SOURCE_DIR}/ldblib.c
  ${lua_SOURCE_DIR}/ldebug.c
  ${lua_SOURCE_DIR}/ldo.c
  ${lua_SOURCE_DIR}/ldump.c
  ${lua_SOURCE_DIR}/lfunc.c
  ${lua_SOURCE_DIR}/lgc.c
  ${lua_SOURCE_DIR}/linit.c
  ${lua_SOURCE_DIR}/liolib.c
  ${lua_SOURCE_DIR}/llex.c
  ${lua_SOURCE_DIR}/lmathlib.c
  ${lua_SOURCE_DIR}/lmem.c
  ${lua_SOURCE_DIR}/loadlib.c
  ${lua_SOURCE_DIR}/lobject.c
  ${lua_SOURCE_DIR}/lopcodes.c
  ${lua_SOURCE_DIR}/loslib.c
  ${lua_SOURCE_DIR}/lparser.c
  ${lua_SOURCE_DIR}/lstate.c
  ${lua_SOURCE_DIR}/lstring.c
  ${lua_SOURCE_DIR}/lstrlib.c
  ${lua_SOURCE_DIR}/ltable.c
  ${lua_SOURCE_DIR}/ltablib.c
  ${lua_SOURCE_DIR}/ltm.c
  ${lua_SOURCE_DIR}/lundump.c
  ${lua_SOURCE_DIR}/lutf8lib.c
  ${lua_SOURCE_DIR}/lvm.c
  ${lua_SOURCE_DIR}/lzio.c
)
add_library(ge_lua STATIC ${GE_LUA_SOURCES})
target_include_directories(ge_lua PUBLIC ${lua_SOURCE_DIR})
# The Lua VM is third-party C code: keep it optimized even in Debug builds so Lua-side
# gameplay/benchmarks reflect release behaviour (engine C++ stays fully debuggable).
if(MSVC)
  target_compile_options(ge_lua PRIVATE $<$<CONFIG:Debug>:/O2>)
else()
  target_compile_options(ge_lua PRIVATE $<$<CONFIG:Debug>:-O2>)
endif()

# ---------------------------------------------------------------------------
# ge_scripting: LuaVM + bindings + LuaApiRegistry + ScriptModule
# ---------------------------------------------------------------------------
set(GE_SCRIPTING_SOURCES
  src/scripting/LuaApiRegistry.cpp
  src/scripting/LuaVM.cpp
  src/scripting/LuaBindings.cpp
  src/scripting/ScriptModule.cpp
)
add_library(ge_scripting STATIC ${GE_SCRIPTING_SOURCES})
target_include_directories(ge_scripting PUBLIC ${GE_SOL2_INCLUDE_DIR})
target_link_libraries(ge_scripting PUBLIC ge_core ge_scene ge_audio ge_lua)
if(NOT MSVC)
  # sol2 3.3.0 headers trigger GCC 16 template-body diagnostics that are errors by default.
  target_compile_options(ge_scripting PRIVATE -Wno-template-body)
endif()

# ---------------------------------------------------------------------------
# ge_blueprint: graph data, node registry, interpreter VM, JSON serialization
# ---------------------------------------------------------------------------
set(GE_BLUEPRINT_SOURCES
  src/blueprint/BlueprintTypes.cpp
  src/blueprint/BlueprintGraph.cpp
  src/blueprint/BlueprintNodeRegistry.cpp
  src/blueprint/BlueprintBuiltins.cpp
  src/blueprint/BlueprintVM.cpp
  src/blueprint/BlueprintSerializer.cpp
  src/blueprint/BlueprintLuaInterop.cpp
  src/blueprint/BlueprintModule.cpp
)
add_library(ge_blueprint STATIC ${GE_BLUEPRINT_SOURCES})
target_link_libraries(ge_blueprint PUBLIC ge_core ge_scene ge_scripting)
if(NOT MSVC)
  # BlueprintLuaInterop.cpp includes LuaVMInternal.h (sol2 headers).
  target_compile_options(ge_blueprint PRIVATE -Wno-template-body)
endif()

# ---------------------------------------------------------------------------
# ge_ai: stage 15 AI agent (providers, tools, context, agent core, bridge) + 15.1 safety
# ---------------------------------------------------------------------------
if(GE_ENABLE_AI)
  set(GE_AI_SOURCES
    src/ai/AiTypes.cpp
    src/ai/AiDiff.cpp
    src/ai/AiConfig.cpp
    src/ai/AiSafety.cpp
    src/ai/MockProvider.cpp
    src/ai/OpenAICompatProvider.cpp
    src/ai/ToolRegistry.cpp
    src/ai/ContextBuilder.cpp
    src/ai/AgentCore.cpp
    src/ai/AgentBridgeServer.cpp
    src/ai/AiRuntime.cpp
  )
  add_library(ge_ai STATIC ${GE_AI_SOURCES})
  target_include_directories(ge_ai PUBLIC ${CMAKE_SOURCE_DIR}/third_party)
  target_link_libraries(ge_ai PUBLIC ge_core ge_scene ge_scripting ge_blueprint)
  if(WIN32)
    target_link_libraries(ge_ai PUBLIC ws2_32)
  endif()
endif()

# ---------------------------------------------------------------------------
# ge_build: stage 16 packaging (.gebuild/.gepak/BuildPipeline) + 16.1 asset import/update
# ---------------------------------------------------------------------------
set(GE_BUILD_SOURCES
  src/build/BuildConfig.cpp
  src/build/PakArchive.cpp
  src/build/BuildPipeline.cpp
  src/build/PeSubsystem.cpp
  src/build/AssetImport.cpp
  src/build/UpdateChecker.cpp
)
add_library(ge_build STATIC ${GE_BUILD_SOURCES})
target_link_libraries(ge_build PUBLIC ge_core ge_resource)
if(MINGW)
  # MinGW runtime DLLs (libstdc++/libgcc/libwinpthread) are bundled next to exported games.
  get_filename_component(GE_MINGW_RUNTIME_DIR "${CMAKE_CXX_COMPILER}" DIRECTORY)
  target_compile_definitions(ge_build PRIVATE GE_MINGW_RUNTIME_DIR="${GE_MINGW_RUNTIME_DIR}")
endif()
# Optional zstd compression for .gepak archives (uses the zstd bundled with the MinGW toolchain).
find_path(GE_ZSTD_INCLUDE_DIR zstd.h HINTS ${CMAKE_SOURCE_DIR}/.toolchain/mingw64/include ${CMAKE_CXX_COMPILER}/../../include)
# Prefer the static archive so exported games / GEEditor do not need libzstd.dll at runtime.
find_library(GE_ZSTD_LIBRARY NAMES zstd HINTS ${CMAKE_SOURCE_DIR}/.toolchain/mingw64/lib ${CMAKE_CXX_COMPILER}/../../lib)
set(GE_ZSTD_STATIC_ARCHIVE ${CMAKE_SOURCE_DIR}/.toolchain/mingw64/lib/libzstd.a)
if(EXISTS ${GE_ZSTD_STATIC_ARCHIVE})
  set(GE_ZSTD_LIBRARY ${GE_ZSTD_STATIC_ARCHIVE})
endif()
if(GE_ZSTD_INCLUDE_DIR AND GE_ZSTD_LIBRARY)
  target_compile_definitions(ge_build PRIVATE GE_HAVE_ZSTD=1)
  target_include_directories(ge_build PRIVATE ${GE_ZSTD_INCLUDE_DIR})
  target_link_libraries(ge_build PUBLIC ${GE_ZSTD_LIBRARY})
  message(STATUS "GEngine: zstd found (${GE_ZSTD_LIBRARY}) - .gepak compression enabled")
else()
  message(STATUS "GEngine: zstd not found - .gepak archives stay uncompressed")
endif()

# ---------------------------------------------------------------------------
# ge_imgui: Dear ImGui (docking) + SDL2 / OpenGL3 backends
# ---------------------------------------------------------------------------
set(GE_IMGUI_SOURCES
  ${GE_IMGUI_DIR}/imgui.cpp
  ${GE_IMGUI_DIR}/imgui_draw.cpp
  ${GE_IMGUI_DIR}/imgui_tables.cpp
  ${GE_IMGUI_DIR}/imgui_widgets.cpp
  ${GE_IMGUI_DIR}/imgui_demo.cpp
  ${GE_IMGUI_DIR}/backends/imgui_impl_sdl2.cpp
  ${GE_IMGUI_DIR}/backends/imgui_impl_opengl3.cpp
)
if(GE_HAVE_VULKAN)
  list(APPEND GE_IMGUI_SOURCES ${GE_IMGUI_DIR}/backends/imgui_impl_vulkan.cpp)
  # The Vulkan ImGui backend resolves its entry points through ImGui_ImplVulkan_LoadFunctions
  # (no link-time dependency on vulkan-1.lib).
  set_source_files_properties(${GE_IMGUI_DIR}/backends/imgui_impl_vulkan.cpp
    PROPERTIES COMPILE_DEFINITIONS "IMGUI_IMPL_VULKAN_NO_PROTOTYPES=1")
endif()
add_library(ge_imgui STATIC ${GE_IMGUI_SOURCES})
target_include_directories(ge_imgui PUBLIC ${GE_IMGUI_DIR} ${GE_IMGUI_DIR}/backends)
target_link_libraries(ge_imgui PUBLIC ge_options SDL2::SDL2-static)
if(WIN32)
  target_link_libraries(ge_imgui PUBLIC opengl32)
endif()

# ---------------------------------------------------------------------------
# ge_editor: Godot-style shell, theme, shortcuts, undo, i18n, panels
# ---------------------------------------------------------------------------
set(GE_EDITOR_LIB_SOURCES
  src/editor/theme/GodotTheme.cpp
  src/editor/shortcuts/ShortcutManager.cpp
  src/editor/undo/UndoStack.cpp
  src/editor/i18n/I18n.cpp
  src/editor/shell/EditorContext.cpp
  src/editor/shell/EditorShell.cpp
  src/editor/panels/Panels.cpp
  src/editor/panels/SheetWorkspace.cpp
  src/editor/blueprint_editor/BlueprintEditor.cpp
  src/editor/blueprint_editor/BlueprintEditorDraw.cpp
  src/editor/scene_editor/SceneEditor.cpp
  src/editor/scene_editor/SceneEditorDraw.cpp
  src/editor/code_editor/CodeEditorBuffer.cpp
  src/editor/code_editor/LuaCompletion.cpp
  src/editor/ai_facade/AiEditorFacade.cpp
  src/editor/ai_panel/AiPanel.cpp
  src/editor/onboarding/Onboarding.cpp
  src/editor/panels/ExtraPanels.cpp
  src/editor/panels/FileManagerPanel.cpp
  src/editor/scene_editor/Scene3DViewport.cpp
  src/editor/scene_editor/Scene3DPicking.cpp
  src/editor/ui/Widgets.cpp
  src/editor/welcome/WelcomeScreen.cpp
  src/editor/EditorModules.cpp
)
if(GE_BUILD_CODE_EDITOR)
  list(APPEND GE_EDITOR_LIB_SOURCES
    src/editor/code_editor/CodeEditor.cpp
    src/editor/code_editor/MultiTabCodeEditor.cpp
    ${GE_TEXT_EDITOR_DIR}/TextEditor.cpp
  )
endif()
add_library(ge_editor STATIC ${GE_EDITOR_LIB_SOURCES})
target_compile_definitions(ge_editor PUBLIC GE_BUILD_CODE_EDITOR=$<BOOL:${GE_BUILD_CODE_EDITOR}> GE_ENABLE_AI=$<BOOL:${GE_ENABLE_AI}>)
if(GE_BUILD_CODE_EDITOR)
  target_include_directories(ge_editor PUBLIC ${GE_TEXT_EDITOR_DIR})
  if(NOT MSVC)
    # Third-party widget: silence its own warnings so our -Wall -Wextra output stays clean.
    set_source_files_properties(${GE_TEXT_EDITOR_DIR}/TextEditor.cpp PROPERTIES COMPILE_OPTIONS "-w")
  endif()
endif()
target_link_libraries(ge_editor PUBLIC ge_imgui ge_core ge_resource ge_audio ge_scene ge_scripting ge_blueprint ge_build)
if(GE_ENABLE_AI)
  target_link_libraries(ge_editor PUBLIC ge_ai)
endif()

# ---------------------------------------------------------------------------
# Build-time editor font glyph coverage
# Scan src/, assets/i18n/ and templates/ for every codepoint that may be shown,
# generating font_glyphs_generated.h. This fixes '?' tofu for rare characters
# in hard-coded labels / template metadata that are outside ImGui's 2500
# common Chinese table. The generator is stdlib-only Python.
# ---------------------------------------------------------------------------
set(GE_GLYPH_GEN_DIR ${CMAKE_BINARY_DIR}/generated)
set(GE_GLYPH_GEN_HEADER ${GE_GLYPH_GEN_DIR}/font_glyphs_generated.h)
file(GLOB_RECURSE GE_GLYPH_INPUTS CONFIGURE_DEPENDS
  ${CMAKE_SOURCE_DIR}/src/*.cpp ${CMAKE_SOURCE_DIR}/src/*.cc ${CMAKE_SOURCE_DIR}/src/*.cxx
  ${CMAKE_SOURCE_DIR}/src/*.h ${CMAKE_SOURCE_DIR}/src/*.hpp ${CMAKE_SOURCE_DIR}/src/*.inl ${CMAKE_SOURCE_DIR}/src/*.hxx
  ${CMAKE_SOURCE_DIR}/assets/i18n/*.json
  ${CMAKE_SOURCE_DIR}/templates/*.json ${CMAKE_SOURCE_DIR}/templates/*.geproj
  ${CMAKE_SOURCE_DIR}/templates/*.gescene ${CMAKE_SOURCE_DIR}/templates/*.gelua
  ${CMAKE_SOURCE_DIR}/templates/*.lua ${CMAKE_SOURCE_DIR}/templates/*.txt
  ${CMAKE_SOURCE_DIR}/templates/*.md ${CMAKE_SOURCE_DIR}/templates/*.cfg)
find_program(GE_PYTHON_EXE NAMES python python3 py)
if(GE_PYTHON_EXE)
  add_custom_command(
    OUTPUT ${GE_GLYPH_GEN_HEADER}
    COMMAND ${CMAKE_COMMAND} -E make_directory ${GE_GLYPH_GEN_DIR}
    COMMAND ${GE_PYTHON_EXE} ${CMAKE_SOURCE_DIR}/scripts/collect_font_glyphs.py
            --root ${CMAKE_SOURCE_DIR} --out ${GE_GLYPH_GEN_HEADER}
    DEPENDS ${GE_GLYPH_INPUTS} ${CMAKE_SOURCE_DIR}/scripts/collect_font_glyphs.py
    COMMENT "Collecting editor font glyph codepoints"
    VERBATIM)
  add_custom_target(ge_font_glyphs DEPENDS ${GE_GLYPH_GEN_HEADER})
  add_dependencies(ge_editor ge_font_glyphs)
  # PUBLIC so the in-editor test TUs (compiled into GEEditor) can include the
  # generated codepoint table; the header is a build artifact, not an API.
  target_include_directories(ge_editor PUBLIC ${GE_GLYPH_GEN_DIR})
else()
  message(WARNING "[font] Python not found; generated glyph header skipped (runtime common/i18n sets only).")
endif()

# Platform abstraction (16.1): Windows-only APIs live in platform/ (CrashHandlerWin,
# HttpClientWin, ProcessWin, GLHeaders). GE_PLATFORM_LINUX is reserved: POSIX stubs exist
# but Linux is not officially supported yet.
if(WIN32)
  message(STATUS "[ge_platform] Windows platform layer (WinHTTP / MiniDump / Job Objects)")
elseif(UNIX AND NOT APPLE)
  message(STATUS "[ge_platform] GE_PLATFORM_LINUX reserved branch (POSIX stubs, not officially supported)")
endif()

# ---------------------------------------------------------------------------
# GEngine 4.0 module fragments
# Each feature module owns cmake/modules/<module>.cmake and appends its sources to the
# engine library targets (ge_scene / ge_scripting / ge_editor / ...) or defines helper
# targets (e.g. GEngine-CLI). Fragments are optional: removing one disables the module.
# ---------------------------------------------------------------------------
file(GLOB GE_MODULE_FRAGMENTS CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/cmake/modules/*.cmake")
foreach(_ge_mod ${GE_MODULE_FRAGMENTS})
  message(STATUS "GEngine: including module fragment ${_ge_mod}")
  include(${_ge_mod})
endforeach()

# ---------------------------------------------------------------------------
# GEEditor executable
# ---------------------------------------------------------------------------
set(GE_EDITOR_SOURCES
  src/editor/main_editor.cpp
)

if(GE_ENABLE_TESTS)
  file(GLOB_RECURSE GE_TEST_SOURCES CONFIGURE_DEPENDS
    ${CMAKE_SOURCE_DIR}/tests/GE_Test.cpp
    ${CMAKE_SOURCE_DIR}/tests/unit/*.cpp
    ${CMAKE_SOURCE_DIR}/tests/integration/*.cpp)
  list(APPEND GE_EDITOR_SOURCES ${GE_TEST_SOURCES})
endif()

add_executable(GEEditor ${GE_EDITOR_SOURCES})
target_include_directories(GEEditor PRIVATE ${CMAKE_SOURCE_DIR}/tests)
target_compile_definitions(GEEditor PRIVATE GE_ENABLE_TESTS=$<BOOL:${GE_ENABLE_TESTS}>)
# MCP protocol process test needs the Python interpreter and server script.
# Normalize to forward slashes so C++ string literals do not see backslash escapes.
file(TO_CMAKE_PATH "${GE_PYTHON_EXE}" GE_PYTHON_EXE_FWD)
target_compile_definitions(GEEditor PRIVATE
  GE_MCP_SERVER_PATH="${CMAKE_SOURCE_DIR}/tools/mcp/ge_mcp.py"
  GE_PYTHON_EXE_PATH="${GE_PYTHON_EXE_FWD}")
target_link_libraries(GEEditor PRIVATE ge_editor ge_core ge_resource ge_audio ge_scene ge_scripting ge_blueprint ge_build)

# ---------------------------------------------------------------------------
# GERuntime executable (packaged game runtime: no editor / ImGui / AI modules)
# ---------------------------------------------------------------------------
add_executable(GERuntime src/runtime/main_runtime.cpp)
target_link_libraries(GERuntime PRIVATE ge_core ge_resource ge_audio ge_scene ge_scripting ge_blueprint ge_build)
# Export tests spawn GERuntime from next to GEEditor.exe, so build it together.
add_dependencies(GEEditor GERuntime)

if(GE_ENABLE_TESTS)
  add_custom_target(ge_tests COMMENT "GE_TEST suite is built into GEEditor")
endif()

# Convenience: copy runtime assets marker next to binary
add_custom_command(TARGET GEEditor POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_BINARY_DIR}/logs
  COMMENT "Ensuring logs directory exists")
