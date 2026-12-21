# ---------------------------------------------------------------------------
# GEngine-CLI module fragment (owned by the GEngine-CLI agent)
#
# This fragment is included from the top-level CMakeLists.txt BEFORE the
# GEEditor / GERuntime executable targets are defined. Only targets already
# defined above this point may be referenced here (ge_core / ge_resource /
# ge_build / ...).
#
# CliCore.cpp / CliProcess.cpp are added to ge_build (an already-defined static
# library) so that:
#   1. GEngine-CLI links ge_build and shares the exact same object code;
#   2. tests/unit/TestCli.cpp (globbed into GEEditor) can call ge::cli::*
#      directly, because GEEditor links ge_build.
# ---------------------------------------------------------------------------

set(GE_CLI_CORE_SOURCES
  ${CMAKE_SOURCE_DIR}/src/cli/CliCore.cpp
  ${CMAKE_SOURCE_DIR}/src/cli/CliProcess.cpp
)

target_sources(ge_build PRIVATE ${GE_CLI_CORE_SOURCES})

# CliCore.cpp lives in ge_build (shared with GEEditor tests), so the CLI version
# macros must be visible there too.
target_compile_definitions(ge_build PRIVATE
  GE_CLI_VERSION="4.2.0"
  GE_CLI_BUILD_TYPE="${CMAKE_BUILD_TYPE}"
)

if(WIN32)
  # CliProcess.cpp uses Winsock2 for the doctor MCP HTTP health check.
  target_link_libraries(ge_build PUBLIC ws2_32)
endif()

# GEngine-CLI executable. Output directory inherits the global
# CMAKE_RUNTIME_OUTPUT_DIRECTORY = ${CMAKE_BINARY_DIR}/bin (same as GEEditor).
add_executable(GEngine-CLI
  ${CMAKE_SOURCE_DIR}/src/cli/main.cpp
)

target_link_libraries(GEngine-CLI PRIVATE ge_build)

target_compile_features(GEngine-CLI PRIVATE cxx_std_17)

target_compile_definitions(GEngine-CLI PRIVATE
  GE_CLI_VERSION="4.2.0"
  GE_CLI_BUILD_TYPE="${CMAKE_BUILD_TYPE}"
  GE_CLI_EXE_PATH="${CMAKE_BINARY_DIR}/bin/GEngine-CLI.exe"
)
