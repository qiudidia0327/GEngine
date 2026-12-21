#include "components/AnimatorComponent.h"

#include "components/ComponentRegistry.h"
#include "components/SpriteComponent.h"
#include "core/ErrorCode.h"
#include "log/Logger.h"
#include "platform/FileSystem.h"
#include "platform/Paths.h"
#include "scene/Node.h"

#include <algorithm>
#include <cmath>

namespace ge {

using json = nlohmann::json;

AnimatorComponent::AnimatorComponent() {
    m_type = ComponentType::Unknown;
    m_className = "AnimatorComponent";
}

// 解析工程相对路径：绝对路径或当前工作目录存在时直接使用，否则相对 ProjectRoot。
namespace {
std::string ResolveClipPath(const std::string& path) {
    if (path.empty()) return path;
    if (fs::IsRegularFile(path)) return path;
    const std::string joined = fs::JoinPath(paths::ProjectRoot(), path);
    if (fs::IsRegularFile(joined)) return joined;
    return path; // 原样返回，由 LoadFromFile 判定失败
}
} // namespace

void AnimatorComponent::OnAttach() {
    if (m_attached) return;
    m_attached = true;
    LoadInitialClips();
    if (autoPlay && !playing) {
        Play(defaultClip);
    }
}

void AnimatorComponent::LoadInitialClips() {
    if (!clipPath.empty()) AddClipPath(clipPath);
    for (const std::string& p : clipPaths) {
        if (!p.empty()) AddClipPath(p);
    }
}

int AnimatorComponent::FindClipIndex(const std::string& name) const {
    if (name.empty()) return -1;
    for (int i = 0; i < static_cast<int>(m_clips.size()); ++i) {
        if (m_clips[i].name == name) return i;
    }
    return -1;
}

bool AnimatorComponent::Play(const std::string& clipName) {
    int idx = -1;
    if (!clipName.empty()) {
        idx = FindClipIndex(clipName);
        if (idx < 0) {
            GE_WARNF("animation", ErrorCode::Ok, "AnimatorComponent: clip '%s' not found",
                     clipName.c_str());
            return false;
        }
    } else if (m_current >= 0) {
        idx = m_current;
    } else if (!defaultClip.empty()) {
        idx = FindClipIndex(defaultClip);
    } else if (!m_clips.empty()) {
        idx = 0;
    }
    if (idx < 0 || idx >= static_cast<int>(m_clips.size())) return false;

    m_current = idx;
    time = 0.0f;
    playing = true;
    ApplyCurrent();
    return true;
}

void AnimatorComponent::Stop() {
    playing = false;
    time = 0.0f;
    ApplyCurrent();
}

void AnimatorComponent::Pause() { playing = false; }

void AnimatorComponent::Resume() {
    if (m_current >= 0) playing = true;
}

void AnimatorComponent::SetTime(float t) {
    if (m_current < 0) return;
    const AnimationClip& clip = m_clips[m_current];
    time = WrapAnimationTime(t, clip.duration, clip.loop || loop);
    ApplyCurrent();
}

float AnimatorComponent::Duration() const {
    if (m_current < 0 || m_current >= static_cast<int>(m_clips.size())) return 0.0f;
    return m_clips[m_current].duration;
}

std::string AnimatorComponent::CurrentClipName() const {
    if (m_current < 0 || m_current >= static_cast<int>(m_clips.size())) return std::string();
    return m_clips[m_current].name;
}

AnimationClip* AnimatorComponent::CurrentClip() {
    if (m_current < 0 || m_current >= static_cast<int>(m_clips.size())) return nullptr;
    return &m_clips[m_current];
}

const AnimationClip* AnimatorComponent::CurrentClip() const {
    if (m_current < 0 || m_current >= static_cast<int>(m_clips.size())) return nullptr;
    return &m_clips[m_current];
}

bool AnimatorComponent::AddClipPath(const std::string& path) {
    if (path.empty()) return false;
    AnimationClip clip;
    const std::string resolved = ResolveClipPath(path);
    if (!clip.LoadFromFile(resolved)) {
        GE_WARNF("animation", ErrorCode::Ok, "AnimatorComponent: failed to load clip '%s'",
                 path.c_str());
        return false;
    }
    return AddClip(clip);
}

bool AnimatorComponent::AddClip(const AnimationClip& clip) {
    if (clip.name.empty()) return false;
    const int existing = FindClipIndex(clip.name);
    if (existing >= 0) {
        m_clips[existing] = clip;
        if (m_current == existing) ApplyCurrent();
    } else {
        m_clips.push_back(clip);
        if (m_current < 0) m_current = static_cast<int>(m_clips.size()) - 1;
    }
    return true;
}

bool AnimatorComponent::RemoveClip(const std::string& name) {
    const int idx = FindClipIndex(name);
    if (idx < 0) return false;
    m_clips.erase(m_clips.begin() + idx);
    if (m_current == idx) {
        m_current = m_clips.empty() ? -1 : std::min(idx, static_cast<int>(m_clips.size()) - 1);
        if (m_current >= 0) ApplyCurrent();
    } else if (m_current > idx) {
        --m_current;
    }
    return true;
}

void AnimatorComponent::OnUpdate(float dt) {
    if (!playing || m_current < 0) return;
    if (m_current >= static_cast<int>(m_clips.size())) {
        playing = false;
        return;
    }
    AnimationClip& clip = m_clips[m_current];
    time += dt * speed;
    if (clip.loop || loop) {
        time = WrapAnimationTime(time, clip.duration, true);
    } else if (time >= clip.duration) {
        time = clip.duration;
        playing = false;
    }
    ApplyCurrent();
}

void AnimatorComponent::EvaluateAt(float t) {
    if (m_current < 0) {
        if (m_clips.empty()) return;
        m_current = 0;
    }
    const AnimationClip& clip = m_clips[m_current];
    time = WrapAnimationTime(t, clip.duration, clip.loop || loop);
    ApplyCurrent();
}

void AnimatorComponent::ApplyCurrent() {
    Node* node = GetNode();
    if (node == nullptr || m_current < 0 || m_current >= static_cast<int>(m_clips.size())) return;
    ApplyClipToNode(node, m_clips[m_current], time);
}

void AnimatorComponent::ApplyClipToNode(Node* node, const AnimationClip& clip, float time) {
    if (node == nullptr) return;
    for (const AnimTrack& track : clip.tracks) {
        Node* target = node;
        if (!track.target.empty() && track.target != "self") {
            target = node->FindChild(track.target);
            if (target == nullptr) target = node->FindDescendant(track.target);
            if (target == nullptr) continue;
        }
        switch (track.channelId) {
            case AnimChannel::Position: {
                const Vec4 v = clip.SampleVec4(track, time);
                target->SetPosition(Vec3{v.x, v.y, v.z});
                break;
            }
            case AnimChannel::Rotation: {
                const Vec4 v = clip.SampleVec4(track, time);
                target->SetRotationEuler(Vec3{v.x, v.y, v.z});
                break;
            }
            case AnimChannel::Scale: {
                const Vec4 v = clip.SampleVec4(track, time);
                target->SetScale(Vec3{v.x, v.y, v.z});
                break;
            }
            case AnimChannel::Color: {
                if (SpriteComponent* sprite = target->GetComponent<SpriteComponent>()) {
                    sprite->color = clip.SampleVec4(track, time);
                }
                break;
            }
            case AnimChannel::SpriteFrame: {
                SpriteComponent* sprite = target->GetComponent<SpriteComponent>();
                if (sprite == nullptr) break;
                int frame = -1;
                const std::string texture = clip.SampleSpriteFrame(track, time, &frame);
                if (!texture.empty()) {
                    sprite->SetTexture(texture);
                } else if (frame >= 0 && frame < static_cast<int>(clip.spriteFrames.size())) {
                    sprite->SetTexture(clip.spriteFrames[frame]);
                }
                break;
            }
        }
    }
}

void AnimatorComponent::WriteJson(json& j) const {
    j["clipPath"] = clipPath;
    json paths = json::array();
    for (const std::string& p : clipPaths) paths.push_back(p);
    j["clipPaths"] = std::move(paths);
    j["defaultClip"] = defaultClip;
    j["autoPlay"] = autoPlay;
    j["loop"] = loop;
    j["speed"] = speed;
    j["playing"] = playing;
    j["time"] = time;
}

void AnimatorComponent::ReadJson(const json& j) {
    clipPath = j.value("clipPath", std::string());
    clipPaths.clear();
    if (j.contains("clipPaths") && j["clipPaths"].is_array()) {
        for (const auto& p : j["clipPaths"]) {
            if (p.is_string()) clipPaths.push_back(p.get<std::string>());
        }
    }
    defaultClip = j.value("defaultClip", std::string());
    autoPlay = j.value("autoPlay", true);
    loop = j.value("loop", false);
    speed = j.value("speed", 1.0f);
    playing = j.value("playing", false);
    time = j.value("time", 0.0f);
}

json AnimatorComponent::ToJson() const {
    json j = json::object();
    j["type"] = "AnimatorComponent";
    WriteJson(j);
    return j;
}

void RegisterAnimationComponents(ComponentRegistry& reg) {
    reg.Register(
        "AnimatorComponent", [] { return std::make_unique<AnimatorComponent>(); },
        [](const Component& c, json& j) {
            static_cast<const AnimatorComponent&>(c).WriteJson(j);
        },
        [](Component& c, const json& j) {
            static_cast<AnimatorComponent&>(c).ReadJson(j);
        });
}

} // namespace ge
