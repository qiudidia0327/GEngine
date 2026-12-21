#pragma once

#include "components/Component.h"
#include "math/Math.h"

#include "nlohmann/json.hpp"

// GEngine 4.1 lighting module: ComponentRegistry.cpp switches to the V2 JSON path when this
// macro is defined. The old Directional/Point fields (type/color/intensity/radius) stay
// readable/writable so v2.8.1 scenes keep loading.
#define GE_LIGHT_COMPONENT_V2 1

namespace ge {

enum class LightType : int {
    Directional = 0,
    Point = 1,
    Spot = 2,
};

// 3D light component.
//  - Directional: sun light, shines along the node's local -Z axis (direction to light is -forward).
//  - Point: omnidirectional light at the node world position, range attenuation.
//  - Spot: cone light along the node's local -Z axis with inner/outer cone angles.
// All extended fields are optional in JSON; missing keys fall back to the defaults below.
class LightComponent : public Component {
public:
    LightComponent();

    // ---- legacy v2.8.1 fields (kept for backward compatibility) ----
    LightType type = LightType::Directional;
    Vec3 color{1.0f, 0.96f, 0.88f};
    float intensity = 1.0f;
    float radius = 12.0f; // legacy point attenuation radius; mirrored to `range` on write

    // ---- GEngine 4.1 V2 fields ----
    bool enabled = true;
    float range = 12.0f;                 // Point/Spot cutoff distance (world units)
    float innerConeDeg = 25.0f;          // Spot full-intensity cone half-angle
    float outerConeDeg = 45.0f;          // Spot zero-intensity cone half-angle
    bool castShadows = false;            // Point/Spot shadows are recorded but not rendered yet
    float shadowBias = 0.0012f;
    float shadowStrength = 0.70f;         // 0 = no shadow darkening, 1 = full
    float specular = 1.0f;               // specular response multiplier
    float ambientContribution = 1.0f;    // per-light ambient contribution multiplier
    float attenuationConstant = 1.0f;    // physical attenuation: 1/(kc + kl*d + kq*d^2)
    float attenuationLinear = 0.0f;
    float attenuationQuadratic = 0.0f;

    // Static factory defaults for the editor "add light" buttons.
    static LightComponent MakeDefault(LightType type);
};

// Owned by LightComponent.cpp; ComponentRegistry.cpp calls these under GE_LIGHT_COMPONENT_V2.
// Write emits both legacy keys (lightType/color/intensity/radius) and all V2 keys.
void WriteLightComponentFields(const LightComponent& light, nlohmann::json& j);
// Read accepts legacy scenes (missing V2 keys -> defaults) and ignores unknown keys.
void ReadLightComponentFields(LightComponent& light, const nlohmann::json& j);

} // namespace ge
