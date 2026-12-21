# GEngine 4.1.0 AI module fragment (owned by the AI / MCP / inline-AI subagent).
# The base targets ge_ai / ge_editor are created in the root CMakeLists.txt before
# fragments are included, so we only append sources here.

if(TARGET ge_ai)
  target_sources(ge_ai PRIVATE
    ${CMAKE_SOURCE_DIR}/src/ai/McpMonitor.cpp
  )
endif()

if(TARGET ge_editor)
  target_sources(ge_editor PRIVATE
    ${CMAKE_SOURCE_DIR}/src/editor/code_editor/InlineAi.cpp
  )
endif()
