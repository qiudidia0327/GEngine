#include "components/SpriteAnimationComponent.h"

#include "components/SpriteComponent.h"
#include "log/Logger.h"
#include "scene/Node.h"

#include <algorithm>
#include <cmath>

namespace ge {

SpriteAnimationComponent::SpriteAnimationComponent() {
    m_type = ComponentType::Sprite;
    m_className = "SpriteAnimationComponent";
}

void SpriteAnimationComponent::OnAttach() {
    if (m_currentFrame < 0 && !frames.empty()) {
        const int start = std::clamp(startFrame, 0, static_cast<int>(frames.size()) - 1);
        ApplyFrame(start);
    }
}

void SpriteAnimationComponent::ApplyFrame(int index) {
    if (frames.empty()) return;
    index = std::clamp(index, 0, static_cast<int>(frames.size()) - 1);
    m_currentFrame = index;
    Node* node = GetNode();
    if (node == nullptr) return;
    SpriteComponent* sprite = node->GetComponent<SpriteComponent>();
    if (sprite == nullptr) return;
    const std::string& path = frames[static_cast<size_t>(index)];
    if (!path.empty() && sprite->texturePath != path) {
        sprite->SetTexture(path);
    }
}

void SpriteAnimationComponent::OnUpdate(float dt) {
    if (!playing || m_finished || frames.empty() || fps <= 0.0f) return;
    const int count = static_cast<int>(frames.size());
    m_time += dt;
    int index = static_cast<int>(std::floor(m_time * fps));
    if (index >= count) {
        if (loop) {
            m_time = std::fmod(m_time, static_cast<float>(count) / fps);
            index = static_cast<int>(std::floor(m_time * fps)) % count;
        } else {
            index = count - 1;
            m_finished = true;
            m_time = static_cast<float>(count) / fps;
        }
    }
    const int start = std::clamp(startFrame, 0, count - 1);
    if (loop) index = (index + start) % count;
    else index = std::min(count - 1, index + start);
    if (index != m_currentFrame) ApplyFrame(index);
}

void SpriteAnimationComponent::Play() {
    m_time = 0.0f;
    m_finished = false;
    playing = true;
    m_currentFrame = -1;
    if (!frames.empty()) {
        const int start = std::clamp(startFrame, 0, static_cast<int>(frames.size()) - 1);
        ApplyFrame(start);
    }
}

void SpriteAnimationComponent::Stop() {
    playing = false;
    m_time = 0.0f;
    m_finished = false;
    m_currentFrame = -1;
    if (!frames.empty()) {
        const int start = std::clamp(startFrame, 0, static_cast<int>(frames.size()) - 1);
        ApplyFrame(start);
    }
}

void SpriteAnimationComponent::Pause() { playing = false; }

void SpriteAnimationComponent::Resume() {
    if (m_finished) return;
    playing = true;
}

void SpriteAnimationComponent::SetFrame(int index) {
    if (frames.empty()) return;
    index = std::clamp(index, 0, static_cast<int>(frames.size()) - 1);
    const int start = std::clamp(startFrame, 0, static_cast<int>(frames.size()) - 1);
    // Keep the clock in sync so playback continues from the requested frame.
    const int relative = loop ? ((index - start + static_cast<int>(frames.size())) %
                                 static_cast<int>(frames.size()))
                              : std::max(0, index - start);
    m_time = static_cast<float>(relative) / (fps > 0.0f ? fps : 1.0f);
    ApplyFrame(index);
}

std::vector<std::string> SpriteAnimationComponent::BuildFrameSequence(const std::string& prefix,
                                                                      const std::string& suffix,
                                                                      int first, int last) {
    std::vector<std::string> result;
    if (last < first) std::swap(first, last);
    for (int i = first; i <= last; ++i) {
        result.push_back(prefix + std::to_string(i) + suffix);
    }
    return result;
}

} // namespace ge