#include "components/LightComponent.h"

#include <algorithm>
#include <cmath>

namespace ge {

LightComponent::LightComponent() {
    m_type = ComponentType::Light;
    m_className = "LightComponent";
    // Default component is a directional sun; old scenes always got directional shadows.
    castShadows = true;
}

LightComponent LightComponent::MakeDefault(LightType type) {
    LightComponent light;
    light.type = type;
    switch (type) {
        case LightType::Directional:
            light.color = Vec3{1.0f, 0.96f, 0.88f};
            light.intensity = 1.0f;
            light.range = 40.0f;
            light.castShadows = true;
            light.shadowStrength = 0.70f;
            break;
        case LightType::Point:
            light.color = Vec3{1.0f, 0.82f, 0.60f};
            light.intensity = 1.25f;
            light.range = 10.0f;
            light.radius = 10.0f;
            light.castShadows = false;
            break;
        case LightType::Spot:
            light.color = Vec3{1.0f, 0.90f, 0.72f};
            light.intensity = 1.6f;
            light.range = 14.0f;
            light.radius = 14.0f;
            light.innerConeDeg = 22.0f;
            light.outerConeDeg = 42.0f;
            light.castShadows = false;
            break;
    }
    return light;
}

void WriteLightComponentFields(const LightComponent& light, nlohmann::json& j) {
    // Legacy v2.8.1 keys (old readers keep working).
    j["lightType"] = static_cast<int>(light.type);
    j["color"] = nlohmann::json::array({light.color.x, light.color.y, light.color.z});
    j["intensity"] = light.intensity;
    // Legacy v2.8.1 field: kept independent so radius-only edits round-trip exactly.
    j["radius"] = light.radius;

    // GEngine 4.1 V2 keys.
    j["enabled"] = light.enabled;
    j["range"] = light.range;
    j["innerConeDeg"] = light.innerConeDeg;
    j["outerConeDeg"] = light.outerConeDeg;
    j["castShadows"] = light.castShadows;
    j["shadowBias"] = light.shadowBias;
    j["shadowStrength"] = light.shadowStrength;
    j["specular"] = light.specular;
    j["ambientContribution"] = light.ambientContribution;
    j["attenuationConstant"] = light.attenuationConstant;
    j["attenuationLinear"] = light.attenuationLinear;
    j["attenuationQuadratic"] = light.attenuationQuadratic;
}

void ReadLightComponentFields(LightComponent& light, const nlohmann::json& j) {
    // ---- legacy keys ----
    const int rawType = j.value("lightType", static_cast<int>(light.type));
    light.type = (rawType >= 0 && rawType <= 2) ? static_cast<LightType>(rawType)
                                                : LightType::Directional;
    if (j.contains("color") && j["color"].is_array() && j["color"].size() >= 3) {
        light.color.x = j["color"][0].get<float>();
        light.color.y = j["color"][1].get<float>();
        light.color.z = j["color"][2].get<float>();
    }
    light.intensity = j.value("intensity", light.intensity);
    light.radius = j.value("radius", light.radius);

    // ---- V2 keys (missing in old scenes -> current defaults) ----
    light.enabled = j.value("enabled", light.enabled);
    // `range` falls back to the legacy `radius` read above.
    light.range = j.value("range", light.radius);
    light.innerConeDeg = j.value("innerConeDeg", light.innerConeDeg);
    light.outerConeDeg = j.value("outerConeDeg", light.outerConeDeg);
    light.castShadows = j.value("castShadows", light.castShadows);
    light.shadowBias = j.value("shadowBias", light.shadowBias);
    light.shadowStrength = j.value("shadowStrength", light.shadowStrength);
    light.specular = j.value("specular", light.specular);
    light.ambientContribution = j.value("ambientContribution", light.ambientContribution);
    light.attenuationConstant = j.value("attenuationConstant", light.attenuationConstant);
    light.attenuationLinear = j.value("attenuationLinear", light.attenuationLinear);
    light.attenuationQuadratic = j.value("attenuationQuadratic", light.attenuationQuadratic);

    // ---- sanitize ----
    light.range = std::max(0.01f, light.range);
    light.radius = std::max(0.01f, light.radius);
    light.innerConeDeg = std::clamp(light.innerConeDeg, 1.0f, 89.0f);
    light.outerConeDeg = std::clamp(light.outerConeDeg, light.innerConeDeg + 1.0f, 90.0f);
    light.shadowStrength = std::clamp(light.shadowStrength, 0.0f, 1.0f);
    light.specular = std::max(0.0f, light.specular);
    light.ambientContribution = std::max(0.0f, light.ambientContribution);
    light.attenuationConstant = std::max(0.0f, light.attenuationConstant);
    light.attenuationLinear = std::max(0.0f, light.attenuationLinear);
    light.attenuationQuadratic = std::max(0.0f, light.attenuationQuadratic);
}

} // namespace ge
