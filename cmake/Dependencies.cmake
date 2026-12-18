# Third-party dependencies via FetchContent (pinned versions).
# Single-header libraries are vendored under third_party/ (see third_party/README.md).
include(FetchContent)

# Optional local dependency cache (e.g. .toolchain/deps_cache, gitignored):
#  - <cache>/<Name>/            -> pre-populated source tree for dependency <Name>
#  - <cache>/<archive-filename> -> pre-downloaded archive matching the URL basename
# Optional mirror prefix for GitHub downloads (e.g. https://gh-proxy.com/).
set(GE_DEPS_CACHE_DIR "${CMAKE_SOURCE_DIR}/.toolchain/deps_cache" CACHE PATH
    "Optional local cache for dependency sources/archives (offline or slow network)")

function(ge_declare_dep name url)
  string(TOUPPER ${name} name_upper)
  if(GE_DEPS_CACHE_DIR AND IS_DIRECTORY "${GE_DEPS_CACHE_DIR}/${name}")
    message(STATUS "[ge_deps] ${name}: using cached source tree ${GE_DEPS_CACHE_DIR}/${name}")
    set(FETCHCONTENT_SOURCE_DIR_${name_upper} "${GE_DEPS_CACHE_DIR}/${name}" CACHE PATH "" FORCE)
    return()
  endif()
  get_filename_component(archive_name "${url}" NAME)
  if(GE_DEPS_CACHE_DIR AND EXISTS "${GE_DEPS_CACHE_DIR}/${archive_name}")
    message(STATUS "[ge_deps] ${name}: using cached archive ${GE_DEPS_CACHE_DIR}/${archive_name}")
    FetchContent_Declare(${name}
      URL "${GE_DEPS_CACHE_DIR}/${archive_name}"
      DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
  elseif(GE_DEPS_MIRROR)
    message(STATUS "[ge_deps] ${name}: downloading via mirror ${GE_DEPS_MIRROR}")
    FetchContent_Declare(${name}
      URL "${GE_DEPS_MIRROR}${url}"
      DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
  else()
    message(STATUS "[ge_deps] ${name}: downloading ${url}")
    FetchContent_Declare(${name}
      URL "${url}"
      DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
  endif()
endfunction()

# ---- SDL2 2.30.x (window / input / events) ----
set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON CACHE BOOL "" FORCE)
set(SDL_TEST OFF CACHE BOOL "" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
set(SDL_DISABLE_INSTALL ON CACHE BOOL "" FORCE)
set(SDL_DISABLE_INSTALL_DOCS ON CACHE BOOL "" FORCE)
ge_declare_dep(SDL2 "https://github.com/libsdl-org/SDL/releases/download/release-2.30.12/SDL2-2.30.12.tar.gz")
FetchContent_MakeAvailable(SDL2)

# ---- Box2D 2.4.1 (2D physics) ----
set(BOX2D_BUILD_UNIT_TESTS OFF CACHE BOOL "" FORCE)
set(BOX2D_BUILD_TESTBED OFF CACHE BOOL "" FORCE)
set(BOX2D_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(BOX2D_BUILD_SHARED OFF CACHE BOOL "" FORCE)
set(BOX2D_BUILD_STATIC ON CACHE BOOL "" FORCE)
ge_declare_dep(box2d "https://github.com/erincatto/box2d/archive/refs/tags/v2.4.1.tar.gz")
FetchContent_MakeAvailable(box2d)

# ---- Lua 5.4.7 (scripting runtime; compiled directly by ge_lua, repo has no CMakeLists) ----
if(GE_DEPS_CACHE_DIR AND IS_DIRECTORY "${GE_DEPS_CACHE_DIR}/Lua")
  set(lua_SOURCE_DIR "${GE_DEPS_CACHE_DIR}/Lua" CACHE PATH "" FORCE)
  message(STATUS "[ge_deps] Lua: using cached source tree ${lua_SOURCE_DIR}")
else()
  ge_declare_dep(Lua "https://github.com/lua/lua/archive/refs/tags/v5.4.7.tar.gz")
  FetchContent_MakeAvailable(Lua) # no CMakeLists.txt upstream: populates only
endif()

# ---- sol2 3.3.0 (header-only C++ <-> Lua binding; CMake subdirectory skipped) ----
if(GE_DEPS_CACHE_DIR AND IS_DIRECTORY "${GE_DEPS_CACHE_DIR}/sol2/include/sol")
  set(GE_SOL2_INCLUDE_DIR "${GE_DEPS_CACHE_DIR}/sol2/include" CACHE PATH "" FORCE)
  message(STATUS "[ge_deps] sol2: using cached headers ${GE_SOL2_INCLUDE_DIR}")
else()
  if(GE_DEPS_MIRROR)
    FetchContent_Declare(sol2
      URL "${GE_DEPS_MIRROR}https://github.com/ThePhD/sol2/archive/refs/tags/v3.3.0.tar.gz"
      SOURCE_SUBDIR "ge_no_build"
      DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
  else()
    FetchContent_Declare(sol2
      URL "https://github.com/ThePhD/sol2/archive/refs/tags/v3.3.0.tar.gz"
      SOURCE_SUBDIR "ge_no_build"
      DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
  endif()
  FetchContent_MakeAvailable(sol2)
  set(GE_SOL2_INCLUDE_DIR "${sol2_SOURCE_DIR}/include" CACHE PATH "" FORCE)
endif()

# ---- Dear ImGui docking branch (v1.91.9b-docking); sources compiled into ge_imgui ----
if(GE_DEPS_CACHE_DIR AND IS_DIRECTORY "${GE_DEPS_CACHE_DIR}/imgui")
  set(GE_IMGUI_DIR "${GE_DEPS_CACHE_DIR}/imgui" CACHE PATH "" FORCE)
  message(STATUS "[ge_deps] imgui: using cached source ${GE_IMGUI_DIR}")
else()
  if(GE_DEPS_MIRROR)
    FetchContent_Declare(imgui
      URL "${GE_DEPS_MIRROR}https://github.com/ocornut/imgui/archive/refs/tags/v1.91.9b-docking.tar.gz"
      SOURCE_SUBDIR "ge_no_build"
      DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
  else()
    FetchContent_Declare(imgui
      URL "https://github.com/ocornut/imgui/archive/refs/tags/v1.91.9b-docking.tar.gz"
      SOURCE_SUBDIR "ge_no_build"
      DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
  endif()
  FetchContent_MakeAvailable(imgui)
  set(GE_IMGUI_DIR "${imgui_SOURCE_DIR}" CACHE PATH "" FORCE)
endif()

# ---- ImGuiColorTextEdit (Lua code editor control; classic std::regex fork, MIT) ----
if(GE_DEPS_CACHE_DIR AND EXISTS "${GE_DEPS_CACHE_DIR}/ImGuiColorTextEdit/TextEditor.h")
  set(GE_TEXT_EDITOR_DIR "${GE_DEPS_CACHE_DIR}/ImGuiColorTextEdit" CACHE PATH "" FORCE)
  message(STATUS "[ge_deps] ImGuiColorTextEdit: using cached source ${GE_TEXT_EDITOR_DIR}")
else()
  if(GE_DEPS_MIRROR)
    FetchContent_Declare(ImGuiColorTextEdit
      URL "${GE_DEPS_MIRROR}https://github.com/BalazsJako/ImGuiColorTextEdit/archive/refs/heads/master.tar.gz"
      SOURCE_SUBDIR "ge_no_build"
      DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
  else()
    FetchContent_Declare(ImGuiColorTextEdit
      URL "https://github.com/BalazsJako/ImGuiColorTextEdit/archive/refs/heads/master.tar.gz"
      SOURCE_SUBDIR "ge_no_build"
      DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
  endif()
  FetchContent_MakeAvailable(ImGuiColorTextEdit)
  set(GE_TEXT_EDITOR_DIR "${ImGuiColorTextEdit_SOURCE_DIR}" CACHE PATH "" FORCE)
endif()
