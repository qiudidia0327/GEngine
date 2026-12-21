#pragma once

// GEngine 4.0 3D physics module component registration entry point.
// Called by ComponentRegistry::RegisterBuiltins() when this module is present.

namespace ge {

class ComponentRegistry;

void RegisterPhysics3DComponents(ComponentRegistry& reg);

} // namespace ge
