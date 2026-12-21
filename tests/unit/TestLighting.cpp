#include "GE_Test.h"

#include "components/LightComponent.h"
#include "platform/FileSystem.h"
#include "render/LightingSettings.h"
#include "scene/Node.h"
#include "scene/Scene.h"

#include "nlohmann/json.hpp"

#include <chrono>
#include <filesystem>
#include <memory>
#include <string>
#include <thread>

using namespace ge;

namespace {

std::filesystem::path TempLightingPath(const std::string& suffix) {
    return std::filesystem::temp_directory_path() / ("ge_lighting_test_" + suffix + ".json");
}

} // namespace

// ---- LightComponent V2: legacy JSON (v2.8.1) must still load with defaults ----
GE_TEST(lighting, light_component_legacy_json) {
    LightComponent light;
    const nlohmann::json oldJson = {
        {"lightType", 1},
        {"color", {1.0f, 0.8f, 0.6f}},
        {"intensity", 1.5f},
        {"radius", 9.0f},
    };
    ReadLightComponentFields(light, oldJson);

    GE_CHECK(light.type == LightType::Point);
    GE_CHECK_NEAR(light.color.y, 0.8f, 1e-5f);
    GE_CHECK_NEAR(light.intensity, 1.5f, 1e-5f);
    GE_CHECK_NEAR(light.radius, 9.0f, 1e-5f);
    GE_CHECK_NEAR(light.range, 9.0f, 1e-5f); // range falls back to legacy radius
    GE_CHECK(light.enabled);                // missing V2 key -> default true
    GE_CHECK_NEAR(light.innerConeDeg, 25.0f, 1e-5f);
    GE_CHECK_NEAR(light.outerConeDeg, 45.0f, 1e-5f);
    GE_CHECK_NEAR(light.shadowStrength, 0.70f, 1e-5f);
}

// ---- LightComponent V2: full new-field round trip ----
GE_TEST(lighting, light_component_v2_roundtrip) {
    LightComponent a;
    a.type = LightType::Spot;
    a.color = Vec3{0.2f, 0.4f, 0.6f};
    a.intensity = 3.0f;
    a.enabled = false;
    a.range = 17.0f;
    a.radius = 17.0f; // legacy field synced by the editor when range changes
    a.innerConeDeg = 18.0f;
    a.outerConeDeg = 38.0f;
    a.castShadows = true;
    a.shadowBias = 0.002f;
    a.shadowStrength = 0.4f;
    a.specular = 0.7f;
    a.ambientContribution = 0.3f;
    a.attenuationConstant = 1.2f;
    a.attenuationLinear = 0.1f;
    a.attenuationQuadratic = 0.02f;

    nlohmann::json j;
    WriteLightComponentFields(a, j);
    GE_CHECK_EQ(j.value("lightType", -1), 2);
    GE_CHECK_NEAR(j.value("radius", 0.0f), 17.0f, 1e-5f); // legacy mirror
    GE_CHECK(j.contains("innerConeDeg"));
    GE_CHECK(j.contains("attenuationQuadratic"));

    LightComponent b;
    ReadLightComponentFields(b, j);
    GE_CHECK(b.type == LightType::Spot);
    GE_CHECK_NEAR(b.color.x, 0.2f, 1e-5f);
    GE_CHECK_NEAR(b.intensity, 3.0f, 1e-5f);
    GE_CHECK_FALSE(b.enabled);
    GE_CHECK_NEAR(b.range, 17.0f, 1e-5f);
    GE_CHECK_NEAR(b.innerConeDeg, 18.0f, 1e-5f);
    GE_CHECK_NEAR(b.outerConeDeg, 38.0f, 1e-5f);
    GE_CHECK(b.castShadows);
    GE_CHECK_NEAR(b.shadowBias, 0.002f, 1e-6f);
    GE_CHECK_NEAR(b.shadowStrength, 0.4f, 1e-5f);
    GE_CHECK_NEAR(b.specular, 0.7f, 1e-5f);
    GE_CHECK_NEAR(b.ambientContribution, 0.3f, 1e-5f);
    GE_CHECK_NEAR(b.attenuationConstant, 1.2f, 1e-5f);
    GE_CHECK_NEAR(b.attenuationLinear, 0.1f, 1e-5f);
    GE_CHECK_NEAR(b.attenuationQuadratic, 0.02f, 1e-5f);
}

// ---- Unknown JSON keys are ignored (forward compatibility) ----
GE_TEST(lighting, light_component_unknown_keys_ignored) {
    LightComponent light;
    const nlohmann::json j = {
        {"lightType", 0},
        {"color", {1.0f, 1.0f, 1.0f}},
        {"intensity", 1.0f},
        {"radius", 12.0f},
        {"totallyUnknownField", 42},
        {"nestedObject", {{"x", 1}, {"y", 2}}},
    };
    ReadLightComponentFields(light, j);
    GE_CHECK(light.type == LightType::Directional);
    GE_CHECK_NEAR(light.range, 12.0f, 1e-5f);
}

// ---- LightingSettings JSON save/load round trip ----
GE_TEST(lighting, settings_json_roundtrip) {
    LightingSettings& s = LightingSettings::Get();
    s.ResetToDefaults();
    s.ambientColor = Vec3{0.1f, 0.2f, 0.3f};
    s.ambientIntensity = 0.4f;
    s.exposure = 1.7f;
    s.shadowQuality = ShadowQuality::High;
    s.shadowFilter = ShadowFilter::PCF;
    s.maxDynamicLights = 32;
    s.affect2D = false;
    s.sunOverride = true;
    s.sunDirection = Vec3{0.0f, 1.0f, 0.0f};

    const std::string path = TempLightingPath("roundtrip").string();
    GE_CHECK(s.SaveToFile(path));

    s.ResetToDefaults();
    GE_CHECK(s.LoadFromFile(path));
    GE_CHECK_NEAR(s.ambientColor.x, 0.1f, 1e-5f);
    GE_CHECK_NEAR(s.ambientIntensity, 0.4f, 1e-5f);
    GE_CHECK_NEAR(s.exposure, 1.7f, 1e-5f);
    GE_CHECK(s.shadowQuality == ShadowQuality::High);
    GE_CHECK(s.shadowFilter == ShadowFilter::PCF);
    GE_CHECK_EQ(s.maxDynamicLights, 32);
    GE_CHECK_FALSE(s.affect2D);
    GE_CHECK(s.sunOverride);
    GE_CHECK_NEAR(s.sunDirection.y, 1.0f, 1e-5f);

    std::error_code ec;
    std::filesystem::remove(path, ec);
}

// ---- Missing / malformed files must fail safely without corrupting settings ----
GE_TEST(lighting, settings_bad_file_safe) {
    LightingSettings& s = LightingSettings::Get();
    s.ResetToDefaults();
    s.exposure = 1.23f;

    GE_CHECK_FALSE(s.LoadFromFile("D:/definitely/missing/ge_lighting_nope.json"));
    GE_CHECK_NEAR(s.exposure, 1.23f, 1e-5f);

    const std::string badPath = TempLightingPath("bad").string();
    GE_CHECK(fs::WriteTextFile(badPath, "{ this is not valid json "));
    GE_CHECK_FALSE(s.LoadFromFile(badPath));
    GE_CHECK_NEAR(s.exposure, 1.23f, 1e-5f);

    std::error_code ec;
    std::filesystem::remove(badPath, ec);
}

// ---- Presets apply coherent global values ----
GE_TEST(lighting, settings_presets) {
    LightingSettings& s = LightingSettings::Get();
    s.ResetToDefaults();

    s.ApplyPreset(LightingPreset::Night);
    GE_CHECK(s.sunOverride);
    GE_CHECK(s.exposure < 1.0f);
    GE_CHECK(s.ambientIntensity < 0.6f);

    s.ApplyPreset(LightingPreset::Default);
    GE_CHECK_FALSE(s.sunOverride);
    GE_CHECK_NEAR(s.exposure, 1.0f, 1e-6f);
    GE_CHECK_EQ(s.maxDynamicLights, 16);

    s.ApplyPreset(LightingPreset::Sunset);
    GE_CHECK(s.sunOverride);
    GE_CHECK(s.sunColor.x > s.sunColor.z); // warm sunset

    s.ApplyPreset(LightingPreset::Studio);
    GE_CHECK(s.shadowQuality == ShadowQuality::High);
}

// ---- Hot reload: external file change detected by mtime poll ----
GE_TEST(lighting, settings_hot_reload_mtime) {
    LightingSettings& s = LightingSettings::Get();
    s.ResetToDefaults();
    const std::string path = TempLightingPath("hotreload").string();

    s.ambientColor = Vec3{0.1f, 0.1f, 0.1f};
    GE_CHECK(s.SaveToFile(path));
    GE_CHECK(s.LoadFromFile(path));
    GE_CHECK_NEAR(s.ambientColor.x, 0.1f, 1e-5f);

    // Simulate an external editor write with a noticeably different value.
    const nlohmann::json changed = {
        {"version", 1},
        {"ambientColor", {0.9f, 0.9f, 0.9f}},
        {"ambientIntensity", 0.55f},
        {"exposure", 1.0f},
        {"toneMapping", true},
        {"shadowsEnabled", true},
        {"shadowQuality", 1},
        {"shadowFilter", 1},
        {"shadowStrength", 0.7f},
        {"maxDynamicLights", 16},
        {"affect2D", true},
        {"sunOverride", false},
        {"sunDirection", {0.45f, 0.82f, 0.35f}},
        {"sunColor", {1.0f, 0.96f, 0.88f}},
        {"sunIntensity", 1.0f},
    };
    GE_CHECK(fs::WriteTextFile(path, changed.dump(2)));
    std::this_thread::sleep_for(std::chrono::milliseconds(1200)); // mtime resolution guard

    GE_CHECK(s.CheckFileChanged(path));
    GE_CHECK_NEAR(s.ambientColor.x, 0.9f, 1e-5f);

    std::error_code ec;
    std::filesystem::remove(path, ec);
}

// ---- Pure lighting math ----
GE_TEST(lighting, pure_attenuation_and_cone) {
    // Point attenuation: full at the light, zero far beyond range, smooth in between.
    GE_CHECK_NEAR(LightingSettings::PointAttenuation(0.0f, 10.0f, 1.0f, 0.0f, 0.0f), 1.0f, 1e-4f);
    GE_CHECK_NEAR(LightingSettings::PointAttenuation(100.0f, 10.0f, 1.0f, 0.0f, 0.0f), 0.0f, 1e-5f);
    const float mid = LightingSettings::PointAttenuation(8.0f, 10.0f, 1.0f, 0.0f, 0.0f);
    GE_CHECK(mid > 0.0f && mid < 1.0f);

    // Spot cone: 1 inside inner cone, 0 outside outer cone, smooth between.
    GE_CHECK_NEAR(LightingSettings::SpotConeFactor(1.0f, 0.9f, 0.7f), 1.0f, 1e-5f);
    GE_CHECK_NEAR(LightingSettings::SpotConeFactor(0.7f, 0.9f, 0.7f), 0.0f, 1e-5f);
    GE_CHECK(LightingSettings::SpotConeFactor(0.8f, 0.9f, 0.7f) > 0.0f);

    // Smooth range cutoff.
    GE_CHECK_NEAR(LightingSettings::SmoothRangeCutoff(0.0f, 10.0f), 1.0f, 1e-5f);
    GE_CHECK_NEAR(LightingSettings::SmoothRangeCutoff(10.0f, 10.0f), 0.0f, 1e-5f);
}

// ---- Light collection: ordering, cap truncation, disabled exclusion ----
GE_TEST(lighting, collect_scene_lights_order_and_cap) {
    Scene scene("LightCollectScene");

    Node* sun1 = scene.CreateNode("Sun1");
    auto* l1 = sun1->AddComponent(std::make_unique<LightComponent>());
    l1->type = LightType::Directional;
    Node* sun2 = scene.CreateNode("Sun2");
    auto* l2 = sun2->AddComponent(std::make_unique<LightComponent>());
    l2->type = LightType::Directional;

    for (int i = 0; i < 20; ++i) {
        Node* p = scene.CreateNode("Point" + std::to_string(i));
        auto* pl = p->AddComponent(std::make_unique<LightComponent>());
        pl->type = LightType::Point;
        pl->intensity = 1.0f;
    }

    const std::vector<CollectedLight> capped = CollectSceneLights(scene, 8);
    GE_CHECK_EQ(capped.size(), static_cast<size_t>(8));
    GE_CHECK_EQ(capped[0].type, 0); // directional first
    GE_CHECK_EQ(capped[1].type, 0);

    const std::vector<CollectedLight> all = CollectSceneLights(scene, 32);
    GE_CHECK_EQ(all.size(), static_cast<size_t>(22));

    l1->enabled = false;
    const std::vector<CollectedLight> afterDisable = CollectSceneLights(scene, 32);
    GE_CHECK_EQ(afterDisable.size(), static_cast<size_t>(21));
}

// ---- 2D consistency tint is gentle and never blackens ----
GE_TEST(lighting, affect2d_tint_safe) {
    LightingSettings& s = LightingSettings::Get();
    s.ResetToDefaults();

    s.affect2D = false;
    GE_CHECK_NEAR(s.Compute2DTint().x, 1.0f, 1e-5f);

    s.affect2D = true;
    s.ambientColor = Vec3{0.05f, 0.05f, 0.05f};
    s.ambientIntensity = 1.0f;
    s.exposure = 1.0f;
    const Vec3 dark = s.Compute2DTint();
    GE_CHECK(dark.x >= 0.65f - 1e-5f); // blended toward white, never near black

    s.ambientColor = Vec3{1.0f, 1.0f, 1.0f};
    s.ambientIntensity = 1.0f;
    s.exposure = 1.0f;
    GE_CHECK_NEAR(s.Compute2DTint().x, 1.6f, 1e-4f); // bright white clamps to the 1.6 ceiling
}

// ---- Shadow quality maps to FBO sizes ----
GE_TEST(lighting, shadow_quality_sizes) {
    LightingSettings& s = LightingSettings::Get();
    s.ResetToDefaults();
    GE_CHECK_EQ(s.ShadowMapSize(), 1024);
    s.shadowQuality = ShadowQuality::Low;
    GE_CHECK_EQ(s.ShadowMapSize(), 512);
    s.shadowQuality = ShadowQuality::High;
    GE_CHECK_EQ(s.ShadowMapSize(), 2048);
}
