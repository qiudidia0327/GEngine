#pragma once

// GEngine 4.1 运行时动画组件：持有一个或多个 AnimationClip（.geanim），
// 按 speed/loop 推进时间并把采样结果写到 owner 节点（Position/Rotation/Scale）
// 与 SpriteComponent（Color / texturePath）。编辑器预览与单元测试可直接调用 EvaluateAt。

#include "animation/AnimationClip.h"
#include "components/Component.h"

#include <string>
#include <vector>

namespace ge {

class Node;

class AnimatorComponent : public Component {
public:
    AnimatorComponent();

    // ---- 序列化字段（ComponentRegistry 往返） ----
    std::string clipPath;            // 工程相对 .geanim 路径（OnAttach 时自动加载）
    std::vector<std::string> clipPaths; // 额外片段路径（JSON 往返保留，加载时 best-effort）
    std::string defaultClip;          // 默认播放的片段名
    bool autoPlay = true;
    bool loop = false; // 强制循环覆盖；默认 false 时由 clip.loop 决定是否循环
    float speed = 1.0f;
    bool playing = false;
    float time = 0.0f;

    // ---- 生命周期 ----
    void OnAttach() override;
    void OnUpdate(float dt) override;

    // ---- 播放控制 ----
    // 播放指定片段（空串 = 当前/默认片段）；找不到片段返回 false。
    bool Play(const std::string& clipName = "");
    void Stop();   // 停止并回到首帧
    void Pause();
    void Resume();
    void SetTime(float t); // 跳转并立即求值（按 loop 包裹/夹紧）

    float Time() const { return time; }
    float Duration() const;
    bool IsPlaying() const { return playing; }
    std::string CurrentClipName() const;
    AnimationClip* CurrentClip();
    const AnimationClip* CurrentClip() const;
    int ClipCount() const { return static_cast<int>(m_clips.size()); }

    // 从工程相对/绝对路径加载片段到内存（同名替换）。
    bool AddClipPath(const std::string& path);
    // 直接加入内存片段（同名替换）。
    bool AddClip(const AnimationClip& clip);
    bool RemoveClip(const std::string& name);

    // 编辑器预览 / 测试：把当前片段在 t 时刻的值应用到 owner 节点（不改变 playing）。
    void EvaluateAt(float t);
    void ApplyCurrent();

    // ---- JSON（供 ComponentRegistry 调用） ----
    void WriteJson(nlohmann::json& j) const;
    void ReadJson(const nlohmann::json& j);
    nlohmann::json ToJson() const;

    // 把 clip 在 time 时刻的采样结果应用到 node 节点树（target 为空/self = node 自身）。
    static void ApplyClipToNode(Node* node, const AnimationClip& clip, float time);

private:
    std::vector<AnimationClip> m_clips;
    int m_current = -1;
    bool m_attached = false;

    int FindClipIndex(const std::string& name) const;
    void LoadInitialClips();
};

} // namespace ge
