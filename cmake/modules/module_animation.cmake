# GEngine 4.1.0 animation module fragment.
# Owned by the animation editor + runtime animation system subagent.
# Appends sources to the existing engine targets (targets are created before
# cmake/modules/*.cmake are included in the root CMakeLists.txt).

# ge_scene: .geanim data model + runtime AnimatorComponent.
target_sources(ge_scene PRIVATE
  ${CMAKE_SOURCE_DIR}/src/animation/AnimationClip.cpp
  ${CMAKE_SOURCE_DIR}/src/components/AnimatorComponent.cpp
)

# ge_scripting: ge.anim.* Lua API.
target_sources(ge_scripting PRIVATE
  ${CMAKE_SOURCE_DIR}/src/animation/AnimationBindings.cpp
)

# ge_editor: Workspace::Animation timeline editor.
target_sources(ge_editor PRIVATE
  ${CMAKE_SOURCE_DIR}/src/editor/anim_editor/AnimationEditor.cpp
)
