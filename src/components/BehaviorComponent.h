#pragma once

#include "components/Component.h"
#include "math/Math.h"

#include <string>

namespace ge {

// GEBehavior 预设行为组件：给节点直接挑一个现成的运动行为（旋转 / 悬浮 / 巡逻 / 追逐 /
// 键盘控制 / 缩放脉冲 / 定时销毁），新手无需蓝图或脚本也能让场景动起来。
// 行为类型与参数随场景 JSON 一起序列化，运行于编辑器仿真与导出的运行时。
class BehaviorComponent : public Component {
public:
    BehaviorComponent();

    // "spin" | "bob" | "patrol" | "chase" | "keyboard_move" | "pulse" | "lifetime"
    std::string behavior = "spin";
    Vec3 axis = Vec3{0.0f, 0.0f, 1.0f}; // spin: rotation axis
    float speed = 90.0f;                // spin: deg/s; patrol / chase / keyboard_move: units/s
    float amplitude = 0.5f;             // bob: units; pulse: scale ratio (0.2 = ±20%)
    float frequency = 1.0f;             // bob / pulse: cycles per second
    float distance = 2.0f;              // patrol: travel distance to each side of the start point
    float stopDistance = 0.6f;          // chase: keep this distance to the target
    float lifetime = 2.0f;              // lifetime: seconds before the node is destroyed
    std::string targetName = "Player";  // chase: node name to follow (searched in the scene)

    void OnAttach() override;
    void OnUpdate(float dt) override;

private:
    bool m_hasBase = false;
    bool m_warnedTarget = false;
    bool m_warnedRoot = false;
    std::string m_warnedBehavior;
    Vec3 m_basePosition{};
    Vec3 m_baseScale{1.0f, 1.0f, 1.0f};
    float m_time = 0.0f;
    float m_elapsed = 0.0f;
};

} // namespace ge