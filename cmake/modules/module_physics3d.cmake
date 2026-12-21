# GEngine 4.1.0 3D physics module (self-contained CPU physics, no third-party dependency).
# Included by the top-level CMakeLists.txt via file(GLOB cmake/modules/*.cmake).

target_sources(ge_scene PRIVATE
  src/physics/Physics3D.cpp
  src/physics/Physics3DComponents.cpp
  src/components/RigidBody3DComponent.cpp
  src/components/Collider3DComponent.cpp
  src/components/CharacterController3D.cpp
)

target_sources(ge_scripting PRIVATE
  src/physics/Physics3DBindings.cpp
)

target_sources(ge_editor PRIVATE
  src/editor/physics3d/Physics3DInspector.cpp
)
