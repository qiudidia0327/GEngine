# GEngine 4.2.0 Profiler module fragment: performance sampling + thread tracing.
# This file is included from CMakeLists.txt AFTER the ge_core and ge_editor targets are
# defined, so target_sources() appends to the explicit source lists.
#
#   ge_core   : src/profiler/Profiler.cpp   (singleton, ring buffers, Chrome/Summary export)
#   ge_editor : src/editor/panels/ProfilerPanel.cpp (docked "性能 / 线程追踪" panel)
#
# Unit tests are picked up automatically by the tests/unit/*.cpp glob (TestProfiler.cpp).

target_sources(ge_core PRIVATE
    ${CMAKE_SOURCE_DIR}/src/profiler/Profiler.cpp
)

target_sources(ge_editor PRIVATE
    ${CMAKE_SOURCE_DIR}/src/editor/panels/ProfilerPanel.cpp
)
