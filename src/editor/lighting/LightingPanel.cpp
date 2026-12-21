#include "editor/lighting/LightingPanel.h"

#include "components/ComponentRegistry.h"
#include "components/LightComponent.h"
#include "editor/i18n/I18n.h"
#include "editor/panels/ComponentInspectorRegistry.h"
#include "editor/scene_editor/SceneEditor.h"
#include "editor/shell/EditorContext.h"
#include "platform/FileSystem.h"
#include "platform/Paths.h"
#include "render/LightingSettings.h"
#include "scene/Node.h"
#include "scene/Scene.h"
#include "scene/SceneModule.h"

#include "nlohmann/json.hpp"

#include <algorithm>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace ge::editor {

namespace {

// ---------------------------------------------------------------------------
// Undo coalescing for slider/drag edits of LightComponent fields.
// ---------------------------------------------------------------------------
struct LightEditSession {
    nlohmann::json before;
    bool active = false;
};

std::unordered_map<std::string, LightEditSession>& EditSessions() {
    static std::unordered_map<std::string, LightEditSession> s_map;
    return s_map;
}

std::string FieldKey(Node* node, const char* field) {
    return std::to_string(reinterpret_cast<uintptr_t>(node)) + "|" + field;
}

void CommitLightJson(EditorContext& ctx, Node* node, LightComponent* light,
                     const nlohmann::json& before, const char* desc) {
    if (ctx.sceneEditor == nullptr || node == nullptr || light == nullptr) return;
    const nlohmann::json after = ComponentRegistry::Get().ToJson(*light);
    if (after != before) {
        ctx.sceneEditor->ApplyComponentJson(node, light, before, after, desc);
    }
}

void LightSliderFloat(EditorContext& ctx, Node* node, LightComponent* light, const char* label,
                      const char* field, float* value, float minv, float maxv, const char* fmt,
                      const char* desc) {
    const std::string key = FieldKey(node, field);
    LightEditSession& s = EditSessions()[key];
    if (!s.active) s.before = ComponentRegistry::Get().ToJson(*light);
    if (ImGui::SliderFloat(label, value, minv, maxv, fmt)) s.active = true;
    if (s.active && ImGui::IsItemDeactivatedAfterEdit()) {
        CommitLightJson(ctx, node, light, s.before, desc);
        s.active = false;
    }
}

void LightCheckbox(EditorContext& ctx, Node* node, LightComponent* light, const char* label,
                   const char* field, bool* value, const char* desc) {
    const nlohmann::json before = ComponentRegistry::Get().ToJson(*light);
    if (ImGui::Checkbox(label, value)) {
        CommitLightJson(ctx, node, light, before, desc);
    }
}

void LightCombo(EditorContext& ctx, Node* node, LightComponent* light, const char* label,
                const char* field, int* value, const std::vector<std::string>& items,
                const char* desc) {
    std::vector<const char*> ptrs;
    ptrs.reserve(items.size());
    for (const std::string& s : items) ptrs.push_back(s.c_str());
    const nlohmann::json before = ComponentRegistry::Get().ToJson(*light);
    if (ImGui::Combo(label, value, ptrs.data(), static_cast<int>(ptrs.size()))) {
        CommitLightJson(ctx, node, light, before, desc);
    }
}

void LightColorEdit(EditorContext& ctx, Node* node, LightComponent* light, const char* label,
                    const char* field, float rgb[3], const char* desc) {
    const nlohmann::json before = ComponentRegistry::Get().ToJson(*light);
    if (ImGui::ColorEdit3(label, rgb)) {
        CommitLightJson(ctx, node, light, before, desc);
    }
}

// ---------------------------------------------------------------------------
// Full LightComponent field editor (used by the panel list AND the inspector override).
// ---------------------------------------------------------------------------
void DrawLightComponentFields(EditorContext& ctx, Node* node, LightComponent& light, bool full) {
    (void)full;
    ImGui::PushID(node);

    std::vector<std::string> typeItems = {tr("light.type.directional"), tr("light.type.point"),
                                          tr("light.type.spot")};
    int typeIdx = static_cast<int>(light.type);
    LightCombo(ctx, node, &light, tr("light.field.type").c_str(), "type", &typeIdx, typeItems,
               "Edit Light Type");
    if (typeIdx >= 0 && typeIdx <= 2) light.type = static_cast<LightType>(typeIdx);

    LightCheckbox(ctx, node, &light, tr("light.field.enabled").c_str(), "enabled", &light.enabled,
                  "Edit Light Enabled");

    float color[3] = {light.color.x, light.color.y, light.color.z};
    LightColorEdit(ctx, node, &light, tr("light.field.color").c_str(), "color", color,
                   "Edit Light Color");
    light.color = Vec3{color[0], color[1], color[2]};

    LightSliderFloat(ctx, node, &light, tr("light.field.intensity").c_str(), "intensity",
                    &light.intensity, 0.0f, 10.0f, "%.2f", "Edit Light Intensity");
    LightSliderFloat(ctx, node, &light, tr("light.field.range").c_str(), "range", &light.range,
                    0.1f, 200.0f, "%.1f", "Edit Light Range");

    if (light.type == LightType::Spot) {
        LightSliderFloat(ctx, node, &light, tr("light.field.innerCone").c_str(), "innerConeDeg",
                        &light.innerConeDeg, 1.0f, 89.0f, "%.1f°", "Edit Spot Inner Cone");
        LightSliderFloat(ctx, node, &light, tr("light.field.outerCone").c_str(), "outerConeDeg",
                        &light.outerConeDeg, 2.0f, 90.0f, "%.1f°", "Edit Spot Outer Cone");
    }

    LightCheckbox(ctx, node, &light, tr("light.field.castShadows").c_str(), "castShadows",
                  &light.castShadows, "Edit Light Cast Shadows");
    LightSliderFloat(ctx, node, &light, tr("light.field.shadowStrength").c_str(), "shadowStrength",
                    &light.shadowStrength, 0.0f, 1.0f, "%.2f", "Edit Light Shadow Strength");

    if (ImGui::CollapsingHeader(tr("light.section.advanced").c_str())) {
        LightSliderFloat(ctx, node, &light, tr("light.field.shadowBias").c_str(), "shadowBias",
                        &light.shadowBias, 0.0f, 0.02f, "%.4f", "Edit Light Shadow Bias");
        LightSliderFloat(ctx, node, &light, tr("light.field.specular").c_str(), "specular",
                        &light.specular, 0.0f, 2.0f, "%.2f", "Edit Light Specular");
        LightSliderFloat(ctx, node, &light, tr("light.field.ambient").c_str(), "ambientContribution",
                        &light.ambientContribution, 0.0f, 2.0f, "%.2f",
                        "Edit Light Ambient Contribution");
        LightSliderFloat(ctx, node, &light, tr("light.field.attenuationConstant").c_str(),
                        "attenuationConstant", &light.attenuationConstant, 0.0f, 5.0f, "%.2f",
                        "Edit Light Attenuation Kc");
        LightSliderFloat(ctx, node, &light, tr("light.field.attenuationLinear").c_str(),
                        "attenuationLinear", &light.attenuationLinear, 0.0f, 5.0f, "%.3f",
                        "Edit Light Attenuation Kl");
        LightSliderFloat(ctx, node, &light, tr("light.field.attenuationQuadratic").c_str(),
                        "attenuationQuadratic", &light.attenuationQuadratic, 0.0f, 5.0f, "%.3f",
                        "Edit Light Attenuation Kq");
    }

    ImGui::PopID();
}

// ---------------------------------------------------------------------------
// Scene light collection + add-light actions.
// ---------------------------------------------------------------------------
void CollectLightNodes(Node* node, std::vector<std::pair<Node*, LightComponent*>>& out) {
    if (node == nullptr) return;
    if (LightComponent* light = node->GetComponent<LightComponent>()) {
        out.emplace_back(node, light);
    }
    for (const auto& child : node->Children()) {
        if (child) CollectLightNodes(child.get(), out);
    }
}

Node* AddLightOfType(EditorContext& ctx, LightType type) {
    SceneEditor* editor = ctx.sceneEditor;
    if (editor == nullptr || !editor->IsEditable()) return nullptr;
    Scene* scene = editor->GetScene();
    if (scene == nullptr || scene->Root() == nullptr) return nullptr;

    Node* parent = editor->SelectedNode();
    if (parent == nullptr) parent = scene->Root();
    const char* baseName = type == LightType::Directional ? "Sun"
                           : type == LightType::Spot      ? "SpotLight"
                                                          : "PointLight";
    Node* node = editor->AddNode(baseName, parent);
    if (node == nullptr) return nullptr;
    if (!editor->AddComponent(node, "LightComponent")) return nullptr;
    LightComponent* light = node->GetComponent<LightComponent>();
    if (light != nullptr) {
        const nlohmann::json before = ComponentRegistry::Get().ToJson(*light);
        *light = LightComponent::MakeDefault(type);
        const nlohmann::json after = ComponentRegistry::Get().ToJson(*light);
        editor->ApplyComponentJson(node, light, before, after, "Add Light");
    }
    editor->SelectSingle(node);
    return node;
}

// ---------------------------------------------------------------------------
// Panel content.
// ---------------------------------------------------------------------------
void DrawPanelContent(EditorContext& ctx, bool* overlayOpen) {
    LightingSettings& settings = LightingSettings::Get();
    settings.EnsureLoaded();

    static double s_dirtySince = -1.0;
    static std::string s_status;
    auto markDirty = [&]() { s_dirtySince = ImGui::GetTime(); };

    if (overlayOpen != nullptr) {
        ImGui::TextUnformatted(tr("light.panel.title").c_str());
        ImGui::SameLine();
        if (ImGui::SmallButton(tr("light.panel.close").c_str())) *overlayOpen = false;
        ImGui::Separator();
    } else {
        ImGui::TextUnformatted(tr("light.panel.title").c_str());
        ImGui::Separator();
    }

    // ---- global environment ----
    if (ImGui::CollapsingHeader(tr("light.section.global").c_str(), ImGuiTreeNodeFlags_DefaultOpen)) {
        float amb[3] = {settings.ambientColor.x, settings.ambientColor.y, settings.ambientColor.z};
        if (ImGui::ColorEdit3(tr("light.ambientColor").c_str(), amb)) {
            settings.ambientColor = Vec3{amb[0], amb[1], amb[2]};
            markDirty();
        }
        if (ImGui::SliderFloat(tr("light.ambientIntensity").c_str(), &settings.ambientIntensity,
                               0.0f, 2.0f, "%.2f"))
            markDirty();
        float sky[3] = {settings.skyColor.x, settings.skyColor.y, settings.skyColor.z};
        if (ImGui::ColorEdit3(tr("light.skyColor").c_str(), sky)) {
            settings.skyColor = Vec3{sky[0], sky[1], sky[2]};
            markDirty();
        }
        if (ImGui::SliderFloat(tr("light.exposure").c_str(), &settings.exposure, 0.1f, 3.0f,
                               "%.2f"))
            markDirty();
        bool tone = settings.toneMapping;
        if (ImGui::Checkbox(tr("light.toneMapping").c_str(), &tone)) {
            settings.toneMapping = tone;
            markDirty();
        }
    }

    // ---- shadows ----
    if (ImGui::CollapsingHeader(tr("light.section.shadows").c_str(), ImGuiTreeNodeFlags_DefaultOpen)) {
        if (ImGui::Checkbox(tr("light.shadowsEnabled").c_str(), &settings.shadowsEnabled))
            markDirty();
        int quality = static_cast<int>(settings.shadowQuality);
        std::vector<std::string> qualityItems = {tr("light.quality.low"), tr("light.quality.medium"),
                                                 tr("light.quality.high")};
        std::vector<const char*> qualityPtrs;
        for (const std::string& s : qualityItems) qualityPtrs.push_back(s.c_str());
        if (ImGui::Combo(tr("light.shadowQuality").c_str(), &quality, qualityPtrs.data(),
                         static_cast<int>(qualityPtrs.size()))) {
            settings.shadowQuality = static_cast<ShadowQuality>(quality);
            markDirty();
        }
        int filter = static_cast<int>(settings.shadowFilter);
        std::vector<std::string> filterItems = {tr("light.filter.hard"), tr("light.filter.pcf")};
        std::vector<const char*> filterPtrs;
        for (const std::string& s : filterItems) filterPtrs.push_back(s.c_str());
        if (ImGui::Combo(tr("light.shadowFilter").c_str(), &filter, filterPtrs.data(),
                         static_cast<int>(filterPtrs.size()))) {
            settings.shadowFilter = static_cast<ShadowFilter>(filter);
            markDirty();
        }
        if (ImGui::SliderFloat(tr("light.shadowStrength").c_str(), &settings.shadowStrength, 0.0f,
                               1.0f, "%.2f"))
            markDirty();
    }

    // ---- dynamic lights / 2D consistency ----
    if (ImGui::CollapsingHeader(tr("light.section.lights").c_str(), ImGuiTreeNodeFlags_DefaultOpen)) {
        int lightIdx = settings.maxDynamicLights == 8 ? 0 : (settings.maxDynamicLights == 32 ? 2 : 1);
        const char* lightItems[] = {"8", "16", "32"};
        if (ImGui::Combo(tr("light.maxLights").c_str(), &lightIdx, lightItems, 3)) {
            settings.maxDynamicLights = lightIdx == 0 ? 8 : (lightIdx == 2 ? 32 : 16);
            markDirty();
        }
        if (ImGui::Checkbox(tr("light.affect2D").c_str(), &settings.affect2D)) markDirty();
        ImGui::TextDisabled("%s", tr("light.affect2DHint").c_str());
        const Vec3 tint = settings.Compute2DTint();
        ImGui::ColorButton("##2d_tint", ImVec4{tint.x, tint.y, tint.z, 1.0f},
                           ImGuiColorEditFlags_NoTooltip | ImGuiColorEditFlags_NoBorder);
        ImGui::SameLine();
        ImGui::Text("2D tint: %.2f %.2f %.2f", tint.x, tint.y, tint.z);
    }

    // ---- presets ----
    if (ImGui::CollapsingHeader(tr("light.section.presets").c_str(), ImGuiTreeNodeFlags_DefaultOpen)) {
        const LightingPreset presets[] = {LightingPreset::Default, LightingPreset::Day,
                                           LightingPreset::Sunset, LightingPreset::Night,
                                           LightingPreset::Studio};
        const char* presetKeys[] = {"light.preset.default", "light.preset.day",
                                    "light.preset.sunset", "light.preset.night",
                                    "light.preset.studio"};
        for (int i = 0; i < 5; ++i) {
            if (i % 2 != 0) ImGui::SameLine();
            if (ImGui::Button(tr(presetKeys[i]).c_str(), ImVec2(140.0f, 0.0f))) {
                settings.ApplyPreset(presets[i]);
                markDirty();
                s_status = tr("light.preset.applied").c_str();
            }
        }
    }

    // ---- add lights ----
    if (ImGui::CollapsingHeader(tr("light.section.add").c_str(), ImGuiTreeNodeFlags_DefaultOpen)) {
        const bool editable = ctx.sceneEditor != nullptr && ctx.sceneEditor->IsEditable();
        if (!editable) ImGui::BeginDisabled();
        if (ImGui::Button(tr("light.add.directional").c_str(), ImVec2(96.0f, 0.0f)))
            AddLightOfType(ctx, LightType::Directional);
        ImGui::SameLine();
        if (ImGui::Button(tr("light.add.point").c_str(), ImVec2(96.0f, 0.0f)))
            AddLightOfType(ctx, LightType::Point);
        ImGui::SameLine();
        if (ImGui::Button(tr("light.add.spot").c_str(), ImVec2(96.0f, 0.0f)))
            AddLightOfType(ctx, LightType::Spot);
        if (!editable) ImGui::EndDisabled();
    }

    // ---- scene light list ----
    if (ImGui::CollapsingHeader(tr("light.section.sceneLights").c_str(),
                                ImGuiTreeNodeFlags_DefaultOpen)) {
        // The panel is editor-only; SceneEditor owns the active scene pointer (safe null).
        Scene* scene = ctx.sceneEditor != nullptr ? ctx.sceneEditor->GetScene() : nullptr;
        std::vector<std::pair<Node*, LightComponent*>> lights;
        if (scene != nullptr && scene->Root() != nullptr) CollectLightNodes(scene->Root(), lights);

        if (lights.empty()) {
            ImGui::TextWrapped("%s", tr("light.empty").c_str());
            if (ctx.sceneEditor != nullptr && ctx.sceneEditor->IsEditable()) {
                if (ImGui::Button(tr("light.addDemo").c_str())) {
                    AddLightOfType(ctx, LightType::Directional);
                    AddLightOfType(ctx, LightType::Point);
                }
            }
        } else {
            for (auto& [node, light] : lights) {
                if (node == nullptr || light == nullptr) continue;
                ImGui::PushID(node);
                const bool selected = ctx.sceneEditor != nullptr && ctx.sceneEditor->IsSelected(node);
                const char* typeName = light->type == LightType::Directional
                                           ? tr("light.type.directional").c_str()
                                           : (light->type == LightType::Spot
                                                  ? tr("light.type.spot").c_str()
                                                  : tr("light.type.point").c_str());
                const std::string label =
                    (selected ? "[*] " : "[ ] ") + node->Name() + " (" + typeName + ")";
                ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_SpanAvailWidth |
                                           ImGuiTreeNodeFlags_AllowOverlap;
                if (selected) flags |= ImGuiTreeNodeFlags_Selected | ImGuiTreeNodeFlags_DefaultOpen;
                const bool open = ImGui::TreeNodeEx(label.c_str(), flags);
                if (ImGui::IsItemClicked() && ctx.sceneEditor != nullptr) {
                    ctx.sceneEditor->SelectSingle(node);
                }
                if (open) {
                    DrawLightComponentFields(ctx, node, *light, false);
                    ImGui::TreePop();
                }
                ImGui::PopID();
            }
        }
    }

    // ---- persistence ----
    if (ImGui::CollapsingHeader(tr("light.section.file").c_str(), ImGuiTreeNodeFlags_DefaultOpen)) {
        if (ImGui::Button(tr("light.save").c_str(), ImVec2(140.0f, 0.0f))) {
            if (settings.SaveToProject()) s_status = tr("light.saved").c_str();
            else s_status = tr("light.saveFailed").c_str();
        }
        ImGui::SameLine();
        if (ImGui::Button(tr("light.reload").c_str(), ImVec2(140.0f, 0.0f))) {
            if (settings.LoadFromProject()) s_status = tr("light.loaded").c_str();
            else s_status = tr("light.reloadFailed").c_str();
        }
        if (!s_status.empty()) ImGui::TextWrapped("%s", s_status.c_str());
        ImGui::TextDisabled("%s", settings.ProjectFilePath().c_str());
    }

    // Debounced auto-save for settings edits.
    if (s_dirtySince >= 0.0 && ImGui::GetTime() - s_dirtySince > 0.8) {
        if (settings.SaveToProject()) s_status = tr("light.saved").c_str();
        s_dirtySince = -1.0;
    }
}

} // namespace

// ---------------------------------------------------------------------------
// Public API
// ---------------------------------------------------------------------------
void DrawLightingPanel(EditorContext& ctx) { DrawPanelContent(ctx, nullptr); }

void RegisterLightingInspector() {
    static bool s_registered = false;
    if (s_registered) return;
    s_registered = true;
    RegisterComponentInspector(
        "LightComponent",
        [](EditorContext& ctx, Node* node, Component& component) -> bool {
            auto* light = dynamic_cast<LightComponent*>(&component);
            if (light == nullptr || node == nullptr) return false;
            DrawLightComponentFields(ctx, node, *light, true);
            return true;
        });
}

void DrawLightingOverlay(EditorContext& ctx, const ImVec2& origin, const ImVec2& avail) {
    static bool s_open = true;
    static bool s_registered = false;
    if (!s_registered) {
        RegisterLightingInspector();
        s_registered = true;
    }

    const float s = ctx.uiScale > 0.0f ? ctx.uiScale : 1.0f;
    const float btnW = 88.0f * s;
    const float btnH = 26.0f * s;

    // Toggle button pinned to the top-right corner of the 3D viewport.
    ImGui::SetNextWindowPos(ImVec2(origin.x + avail.x - btnW - 8.0f * s, origin.y + 8.0f * s),
                            ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(btnW, btnH), ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::Begin("##light_toggle", nullptr,
                ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                    ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar |
                    ImGuiWindowFlags_NoBackground);
    if (ImGui::Button(s_open ? tr("light.panel.hide").c_str() : tr("light.panel.show").c_str(),
                      ImVec2(btnW, btnH))) {
        s_open = !s_open;
    }
    ImGui::End();
    ImGui::PopStyleVar();

    if (!s_open) return;

    const float panelW = 312.0f * s;
    const float panelH = std::max(240.0f, avail.y - 44.0f * s);
    const ImVec2 panelPos(origin.x + avail.x - panelW - 8.0f * s, origin.y + 40.0f * s);
    ImGui::SetNextWindowPos(panelPos, ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(panelW, panelH), ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f * s, 8.0f * s));
    if (ImGui::Begin("##light_overlay", nullptr,
                     ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                         ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings)) {
        DrawPanelContent(ctx, &s_open);
    }
    ImGui::End();
    ImGui::PopStyleVar();
}

} // namespace ge::editor
