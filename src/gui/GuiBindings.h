#pragma once

// GEngine GUI module Lua bindings entry point.
// LuaBindings.cpp calls ge::RegisterGuiBindings(ge, vm) at the end of RegisterLuaBindings
// when gui/GuiBindings.h is available.

#include <sol/sol.hpp>

namespace ge {

class LuaVM;

// Registers the ge.gui.* table (entity creation, layout/style mutation, polled events).
// Lua callbacks are intentionally not stored in C++ components: scripts poll ge.gui.poll()
// each OnUpdate so widget entities never outlive the Lua state that created them.
void RegisterGuiBindings(sol::table& ge, LuaVM& vm);

} // namespace ge