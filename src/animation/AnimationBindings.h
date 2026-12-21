#pragma once

// GEngine 4.0 动画模块 Lua 绑定入口。
// LuaBindings.cpp 在 #if __has_include("animation/AnimationBindings.h") 时于
// RegisterLuaBindings 末尾调用 ge::RegisterAnimationBindings(ge, vm)。

#include <sol/sol.hpp>

namespace ge {

class LuaVM;

// 在 ge 表下注册 ge.anim.* API（play/stop/pause/resume/set_time/time/duration/
// is_playing/add_clip/current_clip/clip_count）。
void RegisterAnimationBindings(sol::table& ge, LuaVM& vm);

} // namespace ge
