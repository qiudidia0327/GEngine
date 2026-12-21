#include "components/EventSheetComponent.h"

#include "audio/AudioSystem.h"
#include "core/ErrorCode.h"
#include "log/Logger.h"
#include "platform/Input.h"
#include "resource/Resource.h"
#include "resource/ResourceHandle.h"
#include "resource/ResourceManager.h"
#include "scene/Node.h"
#include "scene/Scene.h"

#include <algorithm>
#include <cmath>

namespace ge {

EventSheetComponent::EventSheetComponent() {
    m_className = "EventSheetComponent";
}

void EventSheetComponent::OnAttach() {
    m_startFired = false;
    m_timers.assign(rules.size(), 0.0f);
    m_wasNear.assign(rules.size(), 0);
    m_warned.clear();
}

void EventSheetComponent::WarnOnce(const std::string& message) {
    if (std::find(m_warned.begin(), m_warned.end(), message) != m_warned.end()) return;
    if (m_warned.size() >= 64) m_warned.erase(m_warned.begin());
    m_warned.push_back(message);
    GE_WARNF("sheet", ErrorCode::InvalidArgument, "EventSheet on '%s': %s",
             m_node != nullptr ? m_node->Name().c_str() : "?", message.c_str());
}

Node* EventSheetComponent::ResolveTarget(const std::string& target, const SheetAction& action) {
    if (m_node == nullptr) return nullptr;
    if (target.empty() || target == "self") return m_node;
    Scene* scene = m_node->GetScene();
    if (target == "root") return scene != nullptr ? scene->Root() : nullptr;
    Node* found = scene != nullptr ? scene->FindNodeByName(target) : nullptr;
    if (found == nullptr && m_node->Parent() != nullptr) found = m_node->Parent()->FindChild(target);
    if (found == nullptr) {
        WarnOnce("target node '" + target + "' was not found (action '" + action.type + "')");
    }
    return found;
}

void EventSheetComponent::RunActions(const SheetRule& rule, bool continuous, float dt) {
    if (m_node == nullptr) return;
    for (const SheetAction& a : rule.actions) {
        if (a.type == "print") {
            GE_INFOF("sheet", ErrorCode::Ok, "[%s] %s", m_node->Name().c_str(), a.text.c_str());
        } else if (a.type == "move") {
            Node* t = ResolveTarget(a.target, a);
            if (t == nullptr) continue;
            const float k = continuous ? dt : 1.0f;
            t->SetPosition(t->Position() + Vec3{a.x, a.y, a.z} * k);
        } else if (a.type == "rotate") {
            Node* t = ResolveTarget(a.target, a);
            if (t == nullptr) continue;
            const float k = continuous ? dt : 1.0f;
            t->SetRotationEuler(t->RotationEuler() + Vec3{a.x, a.y, a.z} * k);
        } else if (a.type == "set_position") {
            Node* t = ResolveTarget(a.target, a);
            if (t != nullptr) t->SetPosition(Vec3{a.x, a.y, a.z});
        } else if (a.type == "set_active") {
            Node* t = ResolveTarget(a.target, a);
            if (t != nullptr) t->SetActive(a.x >= 0.5f);
        } else if (a.type == "destroy") {
            Node* t = ResolveTarget(a.target, a);
            Scene* scene = m_node->GetScene();
            if (t == nullptr || scene == nullptr) continue;
            if (t == scene->Root()) {
                WarnOnce("'destroy' cannot remove the scene root");
            } else {
                scene->DestroyNode(t);
            }
        } else if (a.type == "play_sound") {
            if (a.text.empty()) {
                WarnOnce("'play_sound' has no audio path");
                continue;
            }
            AudioSystem& audio = AudioSystem::Get();
            if (!audio.IsInitialized()) {
                WarnOnce("'play_sound' skipped: AudioSystem is not initialized");
                continue;
            }
            ResourceHandle<AudioData> clip = ResourceManager::Get().Load<AudioData>(a.text);
            if (!clip.IsValid()) {
                WarnOnce("'play_sound' cannot load '" + a.text + "'");
                continue;
            }
            audio.PlayShared(a.text, *clip.Get(), false, 1.0f);
        } else {
            WarnOnce("unknown action '" + a.type + "' (ignored)");
        }
    }
}

void EventSheetComponent::OnUpdate(float dt) {
    if (m_node == nullptr) return;
    if (m_timers.size() != rules.size()) m_timers.resize(rules.size(), 0.0f);
    if (m_wasNear.size() != rules.size()) m_wasNear.resize(rules.size(), 0);

    Input& input = Input::Get();
    bool sawStartRule = false;
    for (size_t i = 0; i < rules.size(); ++i) {
        const SheetRule& rule = rules[i];
        if (rule.event == "start") sawStartRule = true;
        if (!rule.enabled) continue;

        if (rule.event == "start") {
            if (!m_startFired) RunActions(rule, false, 0.0f);
        } else if (rule.event == "update") {
            RunActions(rule, true, dt);
        } else if (rule.event == "key_pressed" || rule.event == "key_down") {
            const Key key = Input::KeyFromName(rule.param);
            if (key == Key::Unknown) {
                WarnOnce("unknown key name '" + rule.param + "'");
                continue;
            }
            const bool fire =
                rule.event == "key_pressed" ? input.KeyPressed(key) : input.KeyDown(key);
            if (fire) RunActions(rule, rule.event == "key_down", dt);
        } else if (rule.event == "timer") {
            const float interval = rule.value > 0.01f ? rule.value : 1.0f;
            m_timers[i] += dt;
            if (m_timers[i] >= interval) {
                m_timers[i] = std::fmod(m_timers[i], interval);
                RunActions(rule, false, 0.0f);
            }
        } else if (rule.event == "near") {
            Scene* scene = m_node->GetScene();
            Node* other = scene != nullptr ? scene->FindNodeByName(rule.param) : nullptr;
            if (other == nullptr || other == m_node) {
                m_wasNear[i] = 0;
                if (other == nullptr) WarnOnce("'near' node '" + rule.param + "' was not found");
                continue;
            }
            const float radius = rule.value > 0.0f ? rule.value : 1.0f;
            // Compare world positions so parents with offsets/rotations do not skew the check.
            const bool inside =
                m_node->WorldPosition().Distance(other->WorldPosition()) <= radius;
            if (inside && !m_wasNear[i]) RunActions(rule, false, 0.0f); // edge triggered
            m_wasNear[i] = inside ? 1 : 0;
        } else {
            WarnOnce("unknown event '" + rule.event + "' (ignored)");
        }
    }
    if (sawStartRule) m_startFired = true;
}

} // namespace ge