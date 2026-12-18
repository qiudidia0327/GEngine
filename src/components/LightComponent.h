#pragma once

#include "components/Component.h"
#include "math/Math.h"

namespace ge {

enum class LightType : int {
    Directional = 0,
    Point = 1,
};

// 3D light component (stage 23): directional (sun) or point light consumed by SceneRenderer.
// Directional lights shine along the node's local -Z axis; point lights use world position.
class LightComponent : public Component {
public:
    LightComponent();

    LightType type = LightType::Directional;
    Vec3 color{1.0f, 0.96f, 0.88f};
    float intensity = 1.0f;
    float radius = 12.0f; // point light attenuation radius (world units)
};

} // namespace ge
