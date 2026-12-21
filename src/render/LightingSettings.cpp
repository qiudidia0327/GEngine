#include "render/LightingSettings.h"

#include "components/LightComponent.h"
#include "core/ErrorCode.h"
#include "log/Logger.h"
#include "platform/FileSystem.h"
#include "platform/Paths.h"
#include "scene/Node.h"
#include "scene/Scene.h"

#include "nlohmann/json.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <string>
#include <vector>

namespace ge {

namespace {

nlohmann::json Vec3ToJson(const Vec3& v) {
    return nlohmann::json::array({v.x, v.y, v.z});
}

Vec3 Vec3FromJson(const nlohmann::json& j, const Vec3& fallback) {
    if (j.is_array() && j.size() >= 3) {
        return Vec3{j[0].get<float>(), j[1].get<float>(), j[2].get<float>()};
    }
    return fallback;
}

float DegToRad(float deg) { return deg * 3.14159265358979323846f / 180.0f; }

void TraverseActiveLights(const Node* node, std::vector<const LightComponent*>& out) {
    if (node == nullptr || !node->IsActiveInHierarchy()) return;
    if (const LightComponent* light = node->GetComponent<LightComponent>()) {
        if (light->enabled) out.push_back(light);
    }
    for (const auto& child : node->Children()) {
        if (child) TraverseActiveLights(child.get(), out);
    }
}

} // namespace

LightingSettings& LightingSettings::Get() {
    static LightingSettings instance;
    return instance;
}

int LightingSettings::ShadowMapSize() const {
    switch (shadowQuality) {
        case ShadowQuality::Low: return 512;
        case ShadowQuality::High: return 2048;
        case ShadowQuality::Medium:
        default: return 1024;
    }
}

const char* LightingSettings::ShadowQualityName() const {
    switch (shadowQuality) {
        case ShadowQuality::Low: return "Low";
        case ShadowQuality::High: return "High";
        case ShadowQuality::Medium:
        default: return "Medium";
    }
}

void LightingSettings::ResetToDefaults() {
    *this = LightingSettings{};
    m_loaded = false;
    m_loadedMtimeMs = 0;
    m_loadedPath.clear();
}

void LightingSettings::ApplyPreset(LightingPreset preset) {
    switch (preset) {
        case LightingPreset::Day:
            ambientColor = Vec3{0.55f, 0.62f, 0.72f};
            ambientIntensity = 0.75f;
            skyColor = Vec3{0.55f, 0.70f, 0.90f};
            exposure = 1.05f;
            toneMapping = true;
            shadowsEnabled = true;
            shadowQuality = ShadowQuality::High;
            shadowFilter = ShadowFilter::PCF;
            shadowStrength = 0.75f;
            sunOverride = true;
            sunDirection = Vec3{0.35f, 0.90f, 0.25f}.Normalized();
            sunColor = Vec3{1.0f, 0.97f, 0.90f};
            sunIntensity = 1.15f;
            break;
        case LightingPreset::Sunset:
            ambientColor = Vec3{0.42f, 0.30f, 0.34f};
            ambientIntensity = 0.55f;
            skyColor = Vec3{0.95f, 0.55f, 0.35f};
            exposure = 1.0f;
            toneMapping = true;
            shadowsEnabled = true;
            shadowQuality = ShadowQuality::Medium;
            shadowFilter = ShadowFilter::PCF;
            shadowStrength = 0.80f;
            sunOverride = true;
            sunDirection = Vec3{-0.55f, 0.28f, 0.45f}.Normalized();
            sunColor = Vec3{1.0f, 0.55f, 0.28f};
            sunIntensity = 1.25f;
            break;
        case LightingPreset::Night:
            ambientColor = Vec3{0.10f, 0.13f, 0.22f};
            ambientIntensity = 0.45f;
            skyColor = Vec3{0.05f, 0.08f, 0.16f};
            exposure = 0.90f;
            toneMapping = true;
            shadowsEnabled = true;
            shadowQuality = ShadowQuality::Medium;
            shadowFilter = ShadowFilter::PCF;
            shadowStrength = 0.65f;
            sunOverride = true;
            sunDirection = Vec3{-0.30f, 0.60f, -0.40f}.Normalized();
            sunColor = Vec3{0.55f, 0.65f, 0.95f};
            sunIntensity = 0.55f;
            break;
        case LightingPreset::Studio:
            ambientColor = Vec3{0.55f, 0.56f, 0.58f};
            ambientIntensity = 0.85f;
            skyColor = Vec3{0.70f, 0.72f, 0.76f};
            exposure = 1.0f;
            toneMapping = true;
            shadowsEnabled = true;
            shadowQuality = ShadowQuality::High;
            shadowFilter = ShadowFilter::PCF;
            shadowStrength = 0.70f;
            sunOverride = true;
            sunDirection = Vec3{0.40f, 0.85f, 0.30f}.Normalized();
            sunColor = Vec3{1.0f, 1.0f, 1.0f};
            sunIntensity = 0.90f;
            break;
        case LightingPreset::Default:
        default:
            ambientColor = Vec3{0.32f, 0.36f, 0.44f};
            ambientIntensity = 0.55f;
            skyColor = Vec3{0.55f, 0.68f, 0.85f};
            exposure = 1.0f;
            toneMapping = true;
            shadowsEnabled = true;
            shadowQuality = ShadowQuality::Medium;
            shadowFilter = ShadowFilter::PCF;
            shadowStrength = 0.70f;
            maxDynamicLights = 16;
            affect2D = true;
            sunOverride = false;
            sunDirection = Vec3{0.45f, 0.82f, 0.35f}.Normalized();
            sunColor = Vec3{1.0f, 0.96f, 0.88f};
            sunIntensity = 1.0f;
            break;
    }
}

std::string LightingSettings::ProjectFilePath() const {
    return fs::JoinPath(paths::ProjectRoot(), "lighting.json");
}

bool LightingSettings::EnsureLoaded() {
    if (m_loaded) return true;
    m_loaded = true;
    LoadFromProject(); // missing file is fine: defaults stay active
    return true;
}

bool LightingSettings::LoadFromProject() {
    const std::string path = ProjectFilePath();
    if (!fs::Exists(path)) return false;
    return LoadFromFile(path);
}

bool LightingSettings::SaveToProject() const {
    return SaveToFile(ProjectFilePath());
}

bool LightingSettings::LoadFromFile(const std::string& path) {
    std::string text;
    if (!fs::ReadTextFile(path, text)) {
        GE_WARNF("lighting", ErrorCode::ResourceNotFound, "lighting settings not found: %s",
                 path.c_str());
        return false;
    }
    try {
        const nlohmann::json j = nlohmann::json::parse(text);
        if (!j.is_object()) throw std::runtime_error("root is not an object");

        ambientColor = Vec3FromJson(j.value("ambientColor", nlohmann::json::array()), ambientColor);
        ambientIntensity = j.value("ambientIntensity", ambientIntensity);
        skyColor = Vec3FromJson(j.value("skyColor", nlohmann::json::array()), skyColor);
        exposure = j.value("exposure", exposure);
        toneMapping = j.value("toneMapping", toneMapping);

        shadowsEnabled = j.value("shadowsEnabled", shadowsEnabled);
        shadowQuality = static_cast<ShadowQuality>(
            std::clamp(j.value("shadowQuality", static_cast<int>(shadowQuality)), 0, 2));
        shadowFilter = static_cast<ShadowFilter>(
            std::clamp(j.value("shadowFilter", static_cast<int>(shadowFilter)), 0, 1));
        shadowStrength = j.value("shadowStrength", shadowStrength);

        maxDynamicLights = std::clamp(j.value("maxDynamicLights", maxDynamicLights), 1,
                                      kMaxDynamicLights);
        affect2D = j.value("affect2D", affect2D);

        sunOverride = j.value("sunOverride", sunOverride);
        sunDirection = Vec3FromJson(j.value("sunDirection", nlohmann::json::array()), sunDirection);
        if (sunDirection.LengthSquared() < 1e-8f) sunDirection = Vec3{0.45f, 0.82f, 0.35f};
        sunDirection = sunDirection.Normalized();
        sunColor = Vec3FromJson(j.value("sunColor", nlohmann::json::array()), sunColor);
        sunIntensity = j.value("sunIntensity", sunIntensity);

        m_loadedPath = path;
        m_loadedMtimeMs = fs::ModifiedTimeMs(path);
        GE_INFOF("lighting", ErrorCode::Ok, "Loaded lighting settings from %s", path.c_str());
        return true;
    } catch (const std::exception& e) {
        GE_WARNF("lighting", ErrorCode::SceneParseFailed, "Failed to parse %s: %s", path.c_str(),
                 e.what());
        return false;
    }
}

bool LightingSettings::SaveToFile(const std::string& path) const {
    nlohmann::json j;
    j["version"] = 1;
    j["ambientColor"] = Vec3ToJson(ambientColor);
    j["ambientIntensity"] = ambientIntensity;
    j["skyColor"] = Vec3ToJson(skyColor);
    j["exposure"] = exposure;
    j["toneMapping"] = toneMapping;
    j["shadowsEnabled"] = shadowsEnabled;
    j["shadowQuality"] = static_cast<int>(shadowQuality);
    j["shadowFilter"] = static_cast<int>(shadowFilter);
    j["shadowStrength"] = shadowStrength;
    j["maxDynamicLights"] = maxDynamicLights;
    j["affect2D"] = affect2D;
    j["sunOverride"] = sunOverride;
    j["sunDirection"] = Vec3ToJson(sunDirection);
    j["sunColor"] = Vec3ToJson(sunColor);
    j["sunIntensity"] = sunIntensity;
    const std::string text = j.dump(2);
    if (!fs::WriteTextFile(path, text)) {
        GE_WARNF("lighting", ErrorCode::Unknown, "Failed to write lighting settings: %s",
                 path.c_str());
        return false;
    }
    m_loadedPath = path;
    m_loadedMtimeMs = fs::ModifiedTimeMs(path);
    return true;
}

bool LightingSettings::Tick() {
    EnsureLoaded();
    const double now = std::chrono::duration<double>(
                           std::chrono::steady_clock::now().time_since_epoch())
                           .count();
    if (m_lastCheckSec >= 0.0 && now - m_lastCheckSec < 0.5) return false;
    m_lastCheckSec = now;
    const std::string path = ProjectFilePath();
    if (!fs::Exists(path)) return false;
    const int64_t mtime = fs::ModifiedTimeMs(path);
    if (mtime == m_loadedMtimeMs) return false;
    return LoadFromFile(path);
}

bool LightingSettings::CheckFileChanged(const std::string& path) {
    if (!fs::Exists(path)) return false;
    const int64_t mtime = fs::ModifiedTimeMs(path);
    if (mtime == m_loadedMtimeMs && m_loadedPath == path) return false;
    return LoadFromFile(path);
}

Vec3 LightingSettings::Compute2DTint() const {
    if (!affect2D) return Vec3{1.0f, 1.0f, 1.0f};
    // Relative multiplier against the factory-default ambient product. The ratio is 1.0 at
    // default settings / the Default preset, so existing 2D art is byte-for-byte unchanged;
    // only explicit user changes to ambient color/intensity/exposure move the tint. A floor and
    // ceiling keep 2D sprites from going fully black or blowing out.
    constexpr Vec3 kBaselineAmbient{0.32f, 0.36f, 0.44f};
    constexpr float kBaselineIntensity = 0.55f;
    constexpr float kBaselineExposure = 1.0f;
    constexpr float kMinTint = 0.65f;
    constexpr float kMaxTint = 1.6f;
    const Vec3 baseline = kBaselineAmbient * kBaselineIntensity * kBaselineExposure;
    const Vec3 current = ambientColor * ambientIntensity * exposure;
    auto ratio = [=](float c, float b) {
        if (b <= 1e-5f) return 1.0f;
        return std::clamp(c / b, kMinTint, kMaxTint);
    };
    return Vec3{ratio(current.x, baseline.x), ratio(current.y, baseline.y),
                ratio(current.z, baseline.z)};
}

float LightingSettings::SmoothRangeCutoff(float distance, float range) {
    if (range <= 0.0f) return 0.0f;
    const float d = std::max(distance, 0.0f);
    const float start = range * 0.55f;
    if (d <= start) return 1.0f;
    if (d >= range) return 0.0f;
    const float t = (d - start) / (range - start);
    return 1.0f - t * t * (3.0f - 2.0f * t);
}

float LightingSettings::PointAttenuation(float distance, float range, float kc, float kl,
                                          float kq) {
    const float d = std::max(distance, 0.0001f);
    const float denom = std::max(kc + kl * d + kq * d * d, 0.0001f);
    const float physical = 1.0f / denom;
    return physical * SmoothRangeCutoff(d, range);
}

float LightingSettings::SpotConeFactor(float cosAngle, float innerCos, float outerCos) {
    if (innerCos <= outerCos) return 1.0f;
    const float t = std::clamp((cosAngle - outerCos) / (innerCos - outerCos), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

std::vector<CollectedLight> CollectSceneLights(const Scene& scene, int maxDynamicLights) {
    std::vector<CollectedLight> result;
    std::vector<const LightComponent*> lights;
    if (scene.Root() != nullptr) TraverseActiveLights(scene.Root(), lights);

    std::vector<CollectedLight> directional;
    std::vector<CollectedLight> others;
    for (const LightComponent* light : lights) {
        if (light == nullptr) continue;
        const Node* node = light->GetNode();
        CollectedLight cl;
        cl.nodeName = node != nullptr ? node->Name() : std::string{};
        cl.type = static_cast<int>(light->type);
        cl.color = light->color * light->intensity;
        cl.range = light->range;
        cl.castShadows = light->castShadows;
        cl.shadowBias = light->shadowBias;
        cl.shadowStrength = light->shadowStrength;
        cl.specular = light->specular;
        cl.ambientContribution = light->ambientContribution;
        cl.attenuationConstant = light->attenuationConstant;
        cl.attenuationLinear = light->attenuationLinear;
        cl.attenuationQuadratic = light->attenuationQuadratic;
        if (node != nullptr) {
            cl.position = node->WorldPosition();
            const Vec3 forward =
                node->WorldMatrix().TransformDirection(Vec3{0.0f, 0.0f, -1.0f}).Normalized();
            if (light->type == LightType::Directional) {
                cl.direction = (-forward).Normalized(); // direction TO the light
            } else {
                cl.direction = forward; // spot travel axis
            }
        }
        if (light->type == LightType::Spot) {
            cl.innerCos = std::cos(DegToRad(std::clamp(light->innerConeDeg, 1.0f, 89.0f)));
            cl.outerCos = std::cos(DegToRad(std::clamp(light->outerConeDeg, 1.0f, 90.0f)));
        } else {
            cl.innerCos = 1.0f;
            cl.outerCos = 0.0f;
        }

        if (light->type == LightType::Directional) {
            if (directional.size() < 2) directional.push_back(cl);
        } else {
            others.push_back(cl);
        }
    }

    // Point/Spot: strongest first (color luminance * intensity already baked into cl.color).
    std::sort(others.begin(), others.end(), [](const CollectedLight& a, const CollectedLight& b) {
        const float la = a.color.x * 0.2126f + a.color.y * 0.7152f + a.color.z * 0.0722f;
        const float lb = b.color.x * 0.2126f + b.color.y * 0.7152f + b.color.z * 0.0722f;
        return la > lb;
    });

    const int cap = std::clamp(maxDynamicLights, 1, LightingSettings::kMaxDynamicLights);
    for (const CollectedLight& d : directional) {
        if (static_cast<int>(result.size()) >= cap) break;
        result.push_back(d);
    }
    for (const CollectedLight& o : others) {
        if (static_cast<int>(result.size()) >= cap) break;
        result.push_back(o);
    }
    return result;
}

} // namespace ge
