# Third-party dependencies via FetchContent (pinned versions).
# Single-header libraries are vendored under third_party/ (see third_party/README.md).
include(FetchContent)

# Optional mirror prefix for GitHub downloads (e.g. https://gh-proxy.com/).
function(ge_declare_dep name url)
  if(GE_DEPS_MIRROR)
    FetchContent_Declare(${name}
      URL "${GE_DEPS_MIRROR}${url}"
      DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
  else()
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
ge_declare_dep(SDL2 "https://github.com/libsdl-org/SDL/archive/refs/tags/release-2.30.12.tar.gz")
FetchContent_MakeAvailable(SDL2)
