#pragma once

#include "components/Component.h"

#include <string>
#include <vector>

namespace ge {

// One action of a GESheet rule (the "然后…" part).
struct SheetAction {
    // "print" | "move" | "rotate" | "set_position" | "set_active" | "destroy" | "play_sound"
    std::string type = "print";
    std::string target; // node name; empty or "self" = the node owning this sheet, "root" = scene root
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    std::string text; // print: message; play_sound: audio path
};

// One rule of a GESheet (the "当…就…" line).
struct SheetRule {
    // "start" | "update" | "key_pressed" | "key_down" | "timer" | "near"
    std::string event = "start";
    std::string param;  // key name (key_pressed / key_down) or node name (near)
    float value = 1.0f; // timer: interval in seconds; near: trigger radius in world units
    bool enabled = true;
    std::vector<SheetAction> actions;
};

// GESheet 事件表组件：把"当 [事件] 时，就 [动作…]"的表单式逻辑挂在节点上，随场景 JSON 保存。
// 运行于编辑器仿真与导出的运行时（Scene::Update → Component::OnUpdate）。
class EventSheetComponent : public Component {
public:
    EventSheetComponent();

    std::vector<SheetRule> rules;

    void OnAttach() override;
    void OnUpdate(float dt) override;

    // Executes every action of one rule. `continuous` = true for per-frame / held-key events
    // (move & rotate treat the numbers as "per second"); one-shot events apply them immediately.
    void RunActions(const SheetRule& rule, bool continuous, float dt);

private:
    Node* ResolveTarget(const std::string& target, const SheetAction& action);
    void WarnOnce(const std::string& message);

    bool m_startFired = false;
    std::vector<float> m_timers;
    std::vector<unsigned char> m_wasNear;
    std::vector<std::string> m_warned;
};

} // namespace ge