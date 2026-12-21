#pragma once

#include "math/Math.h"

#include <string>
#include <vector>

namespace ge {

class Scene;

// Shadow map resolution tiers (OpenGL FBO size; Vulkan keeps its fixed 1024 target).
enum class ShadowQuality : int {
    Low = 0,    // 512
    Medium = 1, // 1024
    High = 2,   // 2048
};

enum class ShadowFilter : int {
    Hard = 0,
    PCF = 1,
};

// One-click lighting looks applied to the global settings (ambient/exposure/sun fallback).
enum class LightingPreset : int {
    Default = 0,
    Day = 1,
    Sunset = 2,
    Night = 3,
    Studio = 4,
};

// Data-plane description of one collected light (no GL context required).
struct CollectedLight {
    int type = 0; // 0 = directional, 1 = point, 2 = spot
    std::string nodeName;
    Vec3 position{0.0f, 0.0f, 0.0f};
    // directional: direction FROM surface TO light; spot: light travel axis (node -Z).
    Vec3 direction{0.0f, 0.0f, -1.0f};
    Vec3 color{1.0f, 1.0f, 1.0f}; // rgb already multiplied by intensity
    float range = 12.0f;
    float innerCos = 1.0f;
    float outerCos = 0.0f;
    float attenuationConstant = 1.0f;
    float attenuationLinear = 0.0f;
    float attenuationQuadratic = 0.0f;
    bool castShadows = false;
    float shadowBias = 0.0012f;
    float shadowStrength = 0.70f;
    float specular = 1.0f;
    float ambientContribution = 1.0f;
};

// Global lighting settings (singleton). Safe to read/write before any renderer exists
// (headless tests, editor panels). Persisted to <ProjectRoot>/lighting.json and hot-reloaded
// by SceneRenderer via Tick() (mtime poll, throttled).
class LightingSettings {
public:
    static constexpr int kMaxDynamicLights = 32; // GLSL uniform array upper bound

    static LightingSettings& Get();

    // ---- ambient / exposure / tone mapping ----
    Vec3 ambientColor{0.32f, 0.36f, 0.44f};
    float ambientIntensity = 0.55f;
    Vec3 skyColor{0.55f, 0.68f, 0.85f};
    float exposure = 1.0f;
    bool toneMapping = true;

    // ---- shadows ----
    bool shadowsEnabled = true;
    ShadowQuality shadowQuality = ShadowQuality::Medium;
    ShadowFilter shadowFilter = ShadowFilter::PCF;
    float shadowStrength = 0.70f;

    // ---- dynamic lights ----
    int maxDynamicLights = 16; // 8 / 16 / 32 (clamped to kMaxDynamicLights)

    // ---- 2D scene consistency (SpriteBatch tint hook; see Compute2DTint) ----
    bool affect2D = true;

    // ---- preset sun (used as fallback when the scene has no directional light, or forced
    //      when sunOverride is true) ----
    bool sunOverride = false;
    Vec3 sunDirection{0.45f, 0.82f, 0.35f}; // normalized direction TO the sun
    Vec3 sunColor{1.0f, 0.96f, 0.88f};
    float sunIntensity = 1.0f;

    int ShadowMapSize() const; // 512 / 1024 / 2048
    const char* ShadowQualityName() const;

    void ResetToDefaults();
    void ApplyPreset(LightingPreset preset);

    // ---- persistence ----
    std::string ProjectFilePath() const; // <ProjectRoot>/lighting.json
    bool EnsureLoaded();                 // load project file once; missing file keeps defaults
    bool LoadFromProject();
    bool SaveToProject() const;
    bool LoadFromFile(const std::string& path);
    bool SaveToFile(const std::string& path) const;

    // Throttled (0.5s) mtime poll of the project file; reloads on external change.
    // Returns true when a reload happened.
    bool Tick();
    // Explicit mtime check + reload for a given path (tests / manual "reload" button).
    bool CheckFileChanged(const std::string& path);

    // Relative 2D global tint for SpriteBatchRenderer: ratio of the current ambient product to
    // the factory default, clamped to a safe range. Returns (1,1,1) at default settings / the
    // Default preset and when affect2D is disabled, so existing 2D art stays visually neutral.
    Vec3 Compute2DTint() const;

    // ---- pure lighting math (data plane, unit-testable) ----
    // Physical-ish point attenuation with a smooth range cutoff:
    // 1/(kc + kl*d + kq*d^2) * smooth cutoff at `range`.
    static float PointAttenuation(float distance, float range, float kc, float kl, float kq);
    // Spot cone factor: 0 outside outerCos, 1 inside innerCos, smooth in between.
    static float SpotConeFactor(float cosAngle, float innerCos, float outerCos);
    // 1 near the light, smoothly falling to 0 at `range` (smoothstep over the last 45%).
    static float SmoothRangeCutoff(float distance, float range);

private:
    LightingSettings() = default;

    bool m_loaded = false;
    mutable int64_t m_loadedMtimeMs = 0;
    mutable std::string m_loadedPath;
    double m_lastCheckSec = -1.0;
};

// Collects active lights from a scene: directional first (up to 2), then point/spot sorted by
// intensity, truncated to maxDynamicLights. Pure data collection; no GL context.
std::vector<CollectedLight> CollectSceneLights(const Scene& scene, int maxDynamicLights);

} // namespace ge
