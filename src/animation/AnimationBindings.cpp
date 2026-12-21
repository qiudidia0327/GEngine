#include "animation/AnimationBindings.h"

#include "components/AnimatorComponent.h"
#include "core/ErrorCode.h"
#include "log/Logger.h"
#include "scene/Node.h"
#include "scripting/LuaApiRegistry.h"
#include "scripting/LuaVM.h"

#include <string>
#include <vector>

namespace ge {

namespace {

AnimatorComponent* GetAnimator(Node* node) {
    if (!Node::IsAlive(node)) return nullptr;
    return node->GetComponent<AnimatorComponent>();
}

// ge.anim.play 等写操作在缺少 AnimatorComponent 时自动挂载一个。
AnimatorComponent* GetOrCreateAnimator(Node* node) {
    if (!Node::IsAlive(node)) return nullptr;
    AnimatorComponent* animator = node->GetComponent<AnimatorComponent>();
    if (animator == nullptr) {
        animator = node->AddComponent(std::make_unique<AnimatorComponent>());
    }
    return animator;
}

void AddAnimApi(const char* name, const char* signature, const char* description,
                std::vector<std::string> params, const char* returns) {
    LuaApiFunction fn;
    fn.name = name;
    fn.category = "animation";
    fn.signature = signature;
    fn.description = description;
    fn.params = std::move(params);
    fn.returns = returns;
    LuaApiRegistry::Get().Add(std::move(fn));
}

} // namespace

void RegisterAnimationBindings(sol::table& ge, LuaVM& vm) {
    (void)vm;
    sol::state_view lua(ge.lua_state());
    sol::table anim = lua.create_table();
    ge["anim"] = anim;

    // ge.anim.play(node[, clipName]) -> bool
    anim.set_function("play", [](Node* node, sol::optional<std::string> clipName) -> bool {
        AnimatorComponent* animator = GetOrCreateAnimator(node);
        if (animator == nullptr) return false;
        const std::string name = clipName ? *clipName : std::string();
        return animator->Play(name);
    });

    // ge.anim.stop(node) -> bool
    anim.set_function("stop", [](Node* node) -> bool {
        AnimatorComponent* animator = GetAnimator(node);
        if (animator == nullptr) return false;
        animator->Stop();
        return true;
    });

    // ge.anim.pause(node) -> bool
    anim.set_function("pause", [](Node* node) -> bool {
        AnimatorComponent* animator = GetAnimator(node);
        if (animator == nullptr) return false;
        animator->Pause();
        return true;
    });

    // ge.anim.resume(node) -> bool
    anim.set_function("resume", [](Node* node) -> bool {
        AnimatorComponent* animator = GetAnimator(node);
        if (animator == nullptr) return false;
        animator->Resume();
        return true;
    });

    // ge.anim.set_time(node, t) -> bool
    anim.set_function("set_time", [](Node* node, float t) -> bool {
        AnimatorComponent* animator = GetAnimator(node);
        if (animator == nullptr) return false;
        animator->SetTime(t);
        return true;
    });

    // ge.anim.time(node) -> float
    anim.set_function("time", [](Node* node) -> float {
        AnimatorComponent* animator = GetAnimator(node);
        return animator != nullptr ? animator->Time() : 0.0f;
    });

    // ge.anim.duration(node) -> float
    anim.set_function("duration", [](Node* node) -> float {
        AnimatorComponent* animator = GetAnimator(node);
        return animator != nullptr ? animator->Duration() : 0.0f;
    });

    // ge.anim.is_playing(node) -> bool
    anim.set_function("is_playing", [](Node* node) -> bool {
        AnimatorComponent* animator = GetAnimator(node);
        return animator != nullptr && animator->IsPlaying();
    });

    // ge.anim.add_clip(node, path) -> bool（加载工程相对 .geanim 并加入内存）
    anim.set_function("add_clip", [](Node* node, const std::string& path) -> bool {
        AnimatorComponent* animator = GetOrCreateAnimator(node);
        if (animator == nullptr) return false;
        return animator->AddClipPath(path);
    });

    // ge.anim.current_clip(node) -> string
    anim.set_function("current_clip", [](Node* node) -> std::string {
        AnimatorComponent* animator = GetAnimator(node);
        return animator != nullptr ? animator->CurrentClipName() : std::string();
    });

    // ge.anim.clip_count(node) -> int
    anim.set_function("clip_count", [](Node* node) -> int {
        AnimatorComponent* animator = GetAnimator(node);
        return animator != nullptr ? animator->ClipCount() : 0;
    });

    // ---- API 元数据（文档 / 自动补全 / AI 上下文） ----
    AddAnimApi("ge.anim.play", "ge.anim.play(node[, clipName])",
               "Play an animation clip on the node's AnimatorComponent (auto-added if missing).",
               {"node: Node", "clipName: string (optional)"}, "bool");
    AddAnimApi("ge.anim.stop", "ge.anim.stop(node)", "Stop playback and reset to the first frame.",
               {"node: Node"}, "bool");
    AddAnimApi("ge.anim.pause", "ge.anim.pause(node)", "Pause playback at the current time.",
               {"node: Node"}, "bool");
    AddAnimApi("ge.anim.resume", "ge.anim.resume(node)", "Resume paused playback.",
               {"node: Node"}, "bool");
    AddAnimApi("ge.anim.set_time", "ge.anim.set_time(node, t)", "Seek to time t (seconds) and evaluate.",
               {"node: Node", "t: number"}, "bool");
    AddAnimApi("ge.anim.time", "ge.anim.time(node)", "Current playback time in seconds.",
               {"node: Node"}, "number");
    AddAnimApi("ge.anim.duration", "ge.anim.duration(node)", "Duration of the current clip in seconds.",
               {"node: Node"}, "number");
    AddAnimApi("ge.anim.is_playing", "ge.anim.is_playing(node)", "Whether the node is currently playing.",
               {"node: Node"}, "bool");
    AddAnimApi("ge.anim.add_clip", "ge.anim.add_clip(node, path)",
               "Load a .geanim clip (project-relative path) into the node's AnimatorComponent.",
               {"node: Node", "path: string"}, "bool");
    AddAnimApi("ge.anim.current_clip", "ge.anim.current_clip(node)", "Name of the current clip.",
               {"node: Node"}, "string");
    AddAnimApi("ge.anim.clip_count", "ge.anim.clip_count(node)", "Number of clips loaded on the node.",
               {"node: Node"}, "int");
}

} // namespace ge
