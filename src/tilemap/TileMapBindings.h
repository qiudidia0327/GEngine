#pragma once

// GEngine 4.1 tile map Lua bindings.
// Called from LuaBindings.cpp when tilemap/TileMapBindings.h is present:
//   ge::RegisterTileMapBindings(ge, vm);
// `ge` is the global Lua table (sol::table), `vm` is the owning LuaVM.

#include <sol/sol.hpp>

namespace ge {

class LuaVM;

void RegisterTileMapBindings(sol::table& ge, LuaVM& vm);

} // namespace ge
