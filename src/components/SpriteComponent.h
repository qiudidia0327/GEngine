#pragma once

#include "components/Component.h"
#include "math/Math.h"
#include "resource/ResourceHandle.h"

#include <string>

namespace ge {

// 2D sprite renderer component. Holds a reference-counted texture handle.
class SpriteComponent : public Component {
public:
    SpriteComponent();

    std::string texturePath;               // relative to project root
    Vec4 color{1.0f, 1.0f, 1.0f, 1.0f};    // RGBA tint
    Vec2 size{0.0f, 0.0f};                 // 0 = texture size in pixels
    bool flipX = false;
    bool flipY = false;
    bool visible = true;

    void OnAttach() override;
    void OnDetach() override;

    // Sets texture path and (re)loads the texture handle.
    void SetTexture(const std::string& path);
    TextureData* GetTexture() const { return m_texture.Get(); }
    bool HasTexture() const { return m_texture.IsValid(); }

private:
    ResourceHandle<TextureData> m_texture;
};

} // namespace ge
