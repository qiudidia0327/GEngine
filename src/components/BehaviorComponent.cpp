#include "components/BehaviorComponent.h"

#include "core/ErrorCode.h"
#include "log/Logger.h"
#include "platform/Input.h"
#include "scene/Node.h"
#include "scene/Scene.h"

#include <algorithm>
#include <cmath>

namespace ge {

BehaviorComponent::BehaviorComponent() {
    m_className = "BehaviorComponent";
}

void BehaviorComponent::OnAttach() {
    if (m_node != nullptr) {
        m_basePosition = m_node->Position();
        m_baseScale = m_node->Scale();
    }
    m_hasBase = true;
    m_time = 0.0f;
    m_elapsed = 0.0f;
    m_warnedTarget = false;
    m_warnedRoot = false;
}

void BehaviorComponent::OnUpdate(float dt) {
    if (m_node == nullptr) return;
    // Robustness: a component enabled after the scene started may not have seen OnAttach.
    if (!m_hasBase) OnAttach();
    m_time += dt;

    if (behavior == "spin") {
        m_node->SetRotationEuler(m_node->RotationEuler() + axis * (speed * dt));
    } else if (behavior == "bob") {
        Vec3 p = m_basePosition;
        p.y += std::sin(m_time * frequency * kTwoPi) * amplitude;
        m_node->SetPosition(p);
    } else if (behavior == "patrol") {
        const float d = std::max(distance, 0.001f);
        const float phase = m_time * std::max(speed, 0.0f) / d;
        Vec3 p = m_basePosition;
        p.x += std::sin(phase) * d;
        m_node->SetPosition(p);
    } else if (behavior == "chase") {
        Scene* scene = m_node->GetScene();
        Node* target = scene != nullptr ? scene->FindNodeByName(targetName) : nullptr;
        if (target == nullptr && m_node->Parent() != nullptr) {
            target = m_node->Parent()->FindChild(targetName);
        }
        if (target == nullptr || target == m_node) {
            if (!m_warnedTarget) {
                m_warnedTarget = true;
                GE_WARNF("behavior", ErrorCode::InvalidArgument,
                         "BehaviorComponent on '%s': chase target '%s' was not found in the scene",
                         m_node->Name().c_str(), targetName.c_str());
            }
            return;
        }
        // World-space distance so nodes nested under transformed parents still chase correctly.
        Vec3 to = target->WorldPosition() - m_node->WorldPosition();
        to.z = 0.0f;
        const float dist = to.Length();
        if (dist <= stopDistance || dist < 1e-4f) return;
        const float step = std::min(std::max(speed, 0.0f) * dt, dist - stopDistance);
        Vec3 delta = to * (step / dist);
        // Express the world-space step in the node's parent-local space before SetPosition.
        if (Node* parent = m_node->Parent()) {
            delta = parent->WorldMatrix().Inverse().TransformDirection(delta);
        }
        m_node->SetPosition(m_node->Position() + delta);
    } else if (behavior == "keyboard_move") {
        Input& input = Input::Get();
        float x = 0.0f;
        float y = 0.0f;
        if (input.KeyDown(Key::A) || input.KeyDown(Key::Left)) x -= 1.0f;
        if (input.KeyDown(Key::D) || input.KeyDown(Key::Right)) x += 1.0f;
        if (input.KeyDown(Key::W) || input.KeyDown(Key::Up)) y += 1.0f;
        if (input.KeyDown(Key::S) || input.KeyDown(Key::Down)) y -= 1.0f;
        const float len = std::sqrt(x * x + y * y);
        if (len > 0.0f) {
            const float step = std::max(speed, 0.0f) * dt / len;
            m_node->SetPosition(m_node->Position() + Vec3{x * step, y * step, 0.0f});
        }
    } else if (behavior == "pulse") {
        const float s = 1.0f + std::sin(m_time * frequency * kTwoPi) * amplitude;
        m_node->SetScale(Vec3{m_baseScale.x * s, m_baseScale.y * s, m_baseScale.z * s});
    } else if (behavior == "lifetime") {
        m_elapsed += dt;
        if (m_elapsed >= lifetime) {
            Scene* scene = m_node->GetScene();
            if (scene != nullptr && scene->Root() != m_node) {
                scene->DestroyNode(m_node);
            } else if (!m_warnedRoot) {
                m_warnedRoot = true;
                GE_WARNF("behavior", ErrorCode::InvalidArgument,
                         "BehaviorComponent on '%s': lifetime cannot destroy the scene root",
                         m_node->Name().c_str());
            }
        }
    } else if (m_warnedBehavior != behavior) {
        m_warnedBehavior = behavior;
        GE_WARNF("behavior", ErrorCode::InvalidArgument,
                 "BehaviorComponent on '%s': unknown behavior '%s' (ignored)",
                 m_node->Name().c_str(), behavior.c_str());
    }
}

} // namespace ge