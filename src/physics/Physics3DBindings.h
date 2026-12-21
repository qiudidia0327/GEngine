#pragma once

// GEngine 4.1 3D physics Lua bindings (ge.physics3d.*).
// Called by LuaBindings.cpp at the end of RegisterLuaBindings.

#include <sol/sol.hpp>

namespace ge {

class LuaVM;

void RegisterPhysics3DBindings(sol::table& ge, LuaVM& vm);

} // namespace ge
