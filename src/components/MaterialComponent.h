#pragma once

#include "components/Component.h"
#include "math/Math.h"

#include <string>

namespace ge {

// Material description bound to a mesh/sprite node.
// Stage 5 stores basic parameters; stage 14 adds shader compilation/uniform binding.
class MaterialComponent : public Component {
public:
    MaterialComponent();

    std::string materialPath;            // optional .gemat reference (MaterialLibrary reuse)
    std::string shaderPath;              // empty = engine default shader
    std::string albedoTexture;           // optional albedo texture (.png/.jpg/... via ResourceManager)
    Vec4 albedoTint{1.0f, 1.0f, 1.0f, 1.0f};
    Vec2 tiling{1.0f, 1.0f};
    Vec2 uvOffset{0.0f, 0.0f};
    float metallic = 0.0f;
    float roughness = 0.5f;
    float emissive = 0.0f; // 0..2 self-illumination boost (3D lit shader)
};

} // namespace ge
