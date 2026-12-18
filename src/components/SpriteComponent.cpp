#include "components/SpriteComponent.h"

#include "resource/ResourceManager.h"

namespace ge {

SpriteComponent::SpriteComponent() {
    m_type = ComponentType::Sprite;
    m_className = "SpriteComponent";
}

void SpriteComponent::OnAttach() {
    if (!texturePath.empty()) SetTexture(texturePath);
}

void SpriteComponent::OnDetach() { m_texture.Reset(); }

void SpriteComponent::SetTexture(const std::string& path) {
    texturePath = path;
    if (path.empty()) {
        m_texture.Reset();
        return;
    }
    m_texture = ResourceManager::Get().Load<TextureData>(path);
}

} // namespace ge
