#pragma once

// GEngine 4.1 动画模块组件注册入口。
// ComponentRegistry.cpp 在 #if __has_include("animation/AnimationComponents.h") 时
// 于 RegisterBuiltins() 末尾调用 ge::RegisterAnimationComponents(reg)。

#include "components/ComponentRegistry.h"

namespace ge {

// 注册 AnimatorComponent（工厂 + JSON 往返）。定义见 components/AnimatorComponent.cpp。
void RegisterAnimationComponents(ComponentRegistry& reg);

} // namespace ge
