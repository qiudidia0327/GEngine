#include "editor/panels/SheetWorkspace.h"

#include "components/ComponentRegistry.h"
#include "components/EventSheetComponent.h"
#include "editor/i18n/I18n.h"
#include "editor/scene_editor/SceneEditor.h"
#include "editor/shell/EditorContext.h"
#include "editor/theme/GodotTheme.h"
#include "editor/ui/Widgets.h"
#include "scene/Node.h"
#include "scene/Scene.h"
#include "scene/SceneModule.h"

#include "imgui.h"
#include "nlohmann/json.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <string>
#include <vector>

namespace ge::editor {

using namespace ge::editor::theme;

namespace {

const char* const kEventIds[] = {"start", "update", "key_pressed", "key_down", "timer", "near"};
const char* const kEventLabelKeys[] = {"sheet.event.start", "sheet.event.update",
                                       "sheet.event.key_pressed", "sheet.event.key_down",
                                       "sheet.event.timer", "sheet.event.near"};
constexpr int kEventCount = 6;

const char* const kActionIds[] = {"print", "move", "rotate", "set_position",
                                  "set_active", "destroy", "play_sound"};
const char* const kActionLabelKeys[] = {"sheet.action.print", "sheet.action.move",
                                        "sheet.action.rotate", "sheet.action.set_position",
                                        "sheet.action.set_active", "sheet.action.destroy",
                                        "sheet.action.play_sound"};
constexpr int kActionCount = 7;

int IndexOfId(const char* const* ids, int count, const std::string& value) {
    for (int i = 0; i < count; ++i) {
        if (value == ids[i]) return i;
    }
    return -1;
}

bool ActionUsesTarget(const std::string& type) {
    return type == "move" || type == "rotate" || type == "set_position" ||
           type == "set_active" || type == "destroy";
}

// std::string through a transient char buffer (same pattern as the inspector fields).
bool SheetInputText(const char* id, std::string& value, float width, const char* hint) {
    char buf[512];
    std::snprintf(buf, sizeof(buf), "%s", value.c_str());
    ImGui::SetNextItemWidth(width);
    bool changed = false;
    if (hint != nullptr && hint[0] != '\0') {
        changed = ImGui::InputTextWithHint(id, hint, buf, sizeof(buf));
    } else {
        changed = ImGui::InputText(id, buf, sizeof(buf));
    }
    if (changed) value = buf;
    return changed;
}

// Continues on the same row only when the remaining width can hold `needed` pixels; otherwise
// the next widget starts a new row so narrow docks never clip controls.
// NOTE: GetContentRegionAvail() measures from the last widget's *start*, so free space on the
// current row must be derived from that widget's right edge instead.
bool SameLineIfRoom(float needed, float spacing = 8.0f) {
    const float rightX = ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x;
    const float freeW = rightX - ImGui::GetItemRectMax().x - spacing;
    if (freeW >= needed) {
        ImGui::SameLine(0.0f, spacing);
        return true;
    }
    return false;
}

void DrawSheetRules(SceneEditor* editor, Node* node, EventSheetComponent* sheet, bool editable) {
    ComponentRegistry& registry = ComponentRegistry::Get();
    auto commit = [&](const nlohmann::json& before, const char* desc) {
        if (editor == nullptr || !editable) return;
        editor->ApplyComponentJson(node, sheet, before, registry.ToJson(*sheet), desc);
    };

    // Drag / text widgets: snapshot "before" on the first frame of an edit and commit it as one
    // undo step when the interaction ends (same live-edit pattern as the inspector).
    static bool s_editing = false;
    static const void* s_editField = nullptr;
    static nlohmann::json s_before;
    auto beginLive = [&](const void* field) {
        if (s_editField != field) {
            s_editField = field;
            s_editing = false;
        }
        if (!s_editing) s_before = registry.ToJson(*sheet);
    };
    auto endLive = [&](const char* desc) {
        if (ImGui::IsItemDeactivatedAfterEdit()) {
            s_editing = false;
            commit(s_before, desc);
        }
    };

    const char* eventLabels[kEventCount];
    for (int i = 0; i < kEventCount; ++i) eventLabels[i] = tr(kEventLabelKeys[i]).c_str();
    const char* actionLabels[kActionCount];
    for (int i = 0; i < kActionCount; ++i) actionLabels[i] = tr(kActionLabelKeys[i]).c_str();

    // ---- add rule ----
    if (ui::IconTextButton("sheet_add_rule", ui::Icon::Plus, tr("sheet.add_rule").c_str(),
                           ImVec2(150.0f, 0.0f), false, true)) {
        if (editable) {
            const nlohmann::json before = registry.ToJson(*sheet);
            SheetRule rule;
            rule.event = "start";
            SheetAction act;
            act.type = "print";
            act.text = tr("sheet.default_message");
            rule.actions.push_back(act);
            sheet->rules.push_back(rule);
            commit(before, "Edit Sheet");
        }
    }
    ImGui::Spacing();

    if (sheet->rules.empty()) {
        ImGui::TextWrapped("%s", tr("sheet.empty_rules").c_str());
    }

    int deleteRule = -1;
    for (size_t ri = 0; ri < sheet->rules.size(); ++ri) {
        SheetRule& rule = sheet->rules[ri];
        ImGui::PushID(static_cast<int>(ri));
        ImGui::BeginChild("##rule", ImVec2(0.0f, 0.0f),
                          ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY);

        // ---- "当 [事件] …" ----
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(GodotTheme::AccentColor(), "%s", tr("sheet.when").c_str());
        ImGui::SameLine();
        int eventIdx = IndexOfId(kEventIds, kEventCount, rule.event);
        if (eventIdx < 0) eventIdx = 0;
        ImGui::SetNextItemWidth(160.0f);
        int newEvent = eventIdx;
        const nlohmann::json beforeEvent = registry.ToJson(*sheet);
        if (ImGui::Combo("##event", &newEvent, eventLabels, kEventCount)) {
            rule.event = kEventIds[newEvent];
            commit(beforeEvent, "Edit Sheet");
        }

        if (rule.event == "key_pressed" || rule.event == "key_down") {
            SameLineIfRoom(190.0f);
            ImGui::AlignTextToFramePadding();
            ImGui::TextDisabled("%s", tr("sheet.param.key").c_str());
            ImGui::SameLine();
            beginLive(&rule.param);
            if (SheetInputText("##param", rule.param, 110.0f, tr("sheet.param.key_hint").c_str()))
                s_editing = true;
            endLive("Edit Sheet");
        } else if (rule.event == "timer") {
            SameLineIfRoom(190.0f);
            ImGui::AlignTextToFramePadding();
            ImGui::TextDisabled("%s", tr("sheet.param.timer").c_str());
            ImGui::SameLine();
            beginLive(&rule.value);
            ImGui::SetNextItemWidth(100.0f);
            if (ImGui::DragFloat("##param", &rule.value, 0.1f, 0.05f, 0.0f, "%.2f")) s_editing = true;
            endLive("Edit Sheet");
            ImGui::SameLine();
            ImGui::TextDisabled("%s", tr("sheet.unit.seconds").c_str());
        } else if (rule.event == "near") {
            SameLineIfRoom(170.0f);
            ImGui::AlignTextToFramePadding();
            ImGui::TextDisabled("%s", tr("sheet.param.near_node").c_str());
            ImGui::SameLine();
            beginLive(&rule.param);
            if (SheetInputText("##param", rule.param, 100.0f, "Player")) s_editing = true;
            endLive("Edit Sheet");
            SameLineIfRoom(180.0f);
            ImGui::AlignTextToFramePadding();
            ImGui::TextDisabled("%s", tr("sheet.param.near_radius").c_str());
            ImGui::SameLine();
            beginLive(&rule.value);
            ImGui::SetNextItemWidth(90.0f);
            if (ImGui::DragFloat("##radius", &rule.value, 0.05f, 0.05f, 0.0f, "%.2f")) s_editing = true;
            endLive("Edit Sheet");
        }

        SameLineIfRoom(190.0f);
        const nlohmann::json beforeEnabled = registry.ToJson(*sheet);
        bool enabled = rule.enabled;
        if (ImGui::Checkbox(tr("sheet.enable").c_str(), &enabled)) {
            rule.enabled = enabled;
            commit(beforeEnabled, "Edit Sheet");
        }
        SameLineIfRoom(76.0f);
        if (ImGui::SmallButton(tr("sheet.delete_rule").c_str())) deleteRule = static_cast<int>(ri);

        // ---- "就 [动作…]" ----
        ImGui::Separator();
        ImGui::TextDisabled("%s", tr("sheet.then").c_str());
        int removeAction = -1;
        for (size_t ai = 0; ai < rule.actions.size(); ++ai) {
            SheetAction& act = rule.actions[ai];
            ImGui::PushID(static_cast<int>(ai));
            // Row 1: index + action picker + optional target + remove button.
            ImGui::AlignTextToFramePadding();
            ImGui::TextDisabled("%d.", static_cast<int>(ai + 1));
            ImGui::SameLine();
            int actIdx = IndexOfId(kActionIds, kActionCount, act.type);
            if (actIdx < 0) actIdx = 0;
            ImGui::SetNextItemWidth(140.0f);
            int newAct = actIdx;
            const nlohmann::json beforeAct = registry.ToJson(*sheet);
            if (ImGui::Combo("##action", &newAct, actionLabels, kActionCount)) {
                act.type = kActionIds[newAct];
                commit(beforeAct, "Edit Sheet");
            }
            if (ActionUsesTarget(act.type)) {
                SameLineIfRoom(150.0f); // false → target input starts on the next row instead
                beginLive(&act.target);
                const float targetW = std::min(140.0f, std::max(80.0f, ImGui::GetContentRegionAvail().x - 70.0f));
                if (SheetInputText("##target", act.target, targetW, tr("sheet.target_hint").c_str()))
                    s_editing = true;
                endLive("Edit Sheet");
            }
            SameLineIfRoom(64.0f);
            if (ImGui::SmallButton(tr("sheet.remove").c_str())) removeAction = static_cast<int>(ai);
            // Row 2: the action's parameter widget uses the full remaining row width.
            const float paramW = std::max(120.0f, ImGui::GetContentRegionAvail().x - 2.0f);
            if (act.type == "print") {
                beginLive(&act.text);
                if (SheetInputText("##text", act.text, paramW, tr("sheet.text_hint").c_str()))
                    s_editing = true;
                endLive("Edit Sheet");
            } else if (act.type == "move" || act.type == "rotate" || act.type == "set_position") {
                float v[3] = {act.x, act.y, act.z};
                beginLive(&act.x);
                ImGui::SetNextItemWidth(std::min(paramW, 360.0f));
                if (ImGui::DragFloat3("##xyz", v, 0.1f, 0.0f, 0.0f, "%.2f")) {
                    act.x = v[0];
                    act.y = v[1];
                    act.z = v[2];
                    s_editing = true;
                }
                endLive("Edit Sheet");
            } else if (act.type == "set_active") {
                const nlohmann::json beforeToggle = registry.ToJson(*sheet);
                bool show = act.x >= 0.5f;
                if (ImGui::Checkbox(tr("sheet.visible").c_str(), &show)) {
                    act.x = show ? 1.0f : 0.0f;
                    commit(beforeToggle, "Edit Sheet");
                }
            } else if (act.type == "destroy") {
                ImGui::AlignTextToFramePadding();
                ImGui::TextWrapped("%s", tr("sheet.destroy_hint").c_str());
            } else if (act.type == "play_sound") {
                beginLive(&act.text);
                if (SheetInputText("##path", act.text, paramW, "assets/audio/sfx.ogg")) s_editing = true;
                endLive("Edit Sheet");
            }
            ImGui::PopID();
        }
        if (removeAction >= 0 && editable) {
            const nlohmann::json before = registry.ToJson(*sheet);
            rule.actions.erase(rule.actions.begin() + removeAction);
            commit(before, "Edit Sheet");
        }
        if (ImGui::SmallButton(tr("sheet.add_action").c_str()) && editable) {
            const nlohmann::json before = registry.ToJson(*sheet);
            SheetAction a;
            a.type = "print";
            rule.actions.push_back(a);
            commit(before, "Edit Sheet");
        }
        ImGui::EndChild();
        ImGui::PopID();
        ImGui::Spacing();
    }
    if (deleteRule >= 0 && editable) {
        const nlohmann::json before = registry.ToJson(*sheet);
        sheet->rules.erase(sheet->rules.begin() + deleteRule);
        commit(before, "Edit Sheet");
    }
}

} // namespace

void DrawSheetWorkspace(EditorContext& ctx) {
    SceneEditor* editor = ctx.sceneEditor;
    Scene* scene = editor != nullptr
                       ? editor->GetScene()
                       : (ctx.sceneModule != nullptr ? &ctx.sceneModule->GetScene() : nullptr);
    const bool editable = editor != nullptr && editor->IsEditable();

    ImGui::PushStyleColor(ImGuiCol_ChildBg, GodotTheme::BaseColor());
    ImGui::BeginChild("##sheet_bg", ImVec2(0.0f, 0.0f), false);
    ImGui::PopStyleColor();

    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(GodotTheme::AccentColor(), "%s", tr("ws.sheet").c_str());
    ImGui::SameLine();
    ImGui::TextDisabled("%s", tr("sheet.intro").c_str());
    ImGui::Separator();

    const float availY = std::max(80.0f, ImGui::GetContentRegionAvail().y);

    // Preview/diagnostic hook (hidden-window UI smoke captures): auto-select the first node that
    // owns an event sheet so the rules editor is visible without synthetic mouse clicks.
    static bool s_previewSelected = false;
    if (!s_previewSelected && ctx.selectedNode == nullptr && scene != nullptr &&
        scene->Root() != nullptr && std::getenv("GE_SHEET_PREVIEW") != nullptr) {
        s_previewSelected = true;
        std::function<Node*(Node*)> findSheetNode = [&](Node* n) -> Node* {
            if (n == nullptr) return nullptr;
            if (n->GetComponent<EventSheetComponent>() != nullptr) return n;
            for (const auto& child : n->Children()) {
                if (Node* found = findSheetNode(child.get())) return found;
            }
            return nullptr;
        };
        if (Node* found = findSheetNode(scene->Root())) {
            if (editor != nullptr) editor->SelectSingle(found);
            else ctx.selectedNode = found;
        }
    }

    // ---- left: scene node list ----
    ImGui::BeginChild("##sheet_nodes", ImVec2(250.0f, availY), ImGuiChildFlags_Borders);
    ImGui::TextDisabled("%s", tr("sheet.node_list").c_str());
    if (scene == nullptr || scene->Root() == nullptr) {
        ImGui::TextWrapped("%s", tr("sheet.no_scene").c_str());
    } else {
        Node* selected = ctx.selectedNode;
        std::function<void(Node*)> drawNode = [&](Node* n) {
            if (n == nullptr) return;
            ImGui::PushID(n);
            const EventSheetComponent* sheet = n->GetComponent<EventSheetComponent>();
            ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow |
                                       ImGuiTreeNodeFlags_SpanAvailWidth |
                                       ImGuiTreeNodeFlags_DefaultOpen;
            if (n == selected) flags |= ImGuiTreeNodeFlags_Selected;
            const bool leaf = n->ChildCount() == 0;
            if (leaf) flags |= ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen;
            std::string label = n->Name();
            if (sheet != nullptr) label += "  [" + std::to_string(sheet->rules.size()) + "]";
            const bool opened = ImGui::TreeNodeEx(label.c_str(), flags);
            if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen()) {
                selected = n;
                if (editor != nullptr) editor->SelectSingle(n);
                else ctx.selectedNode = n;
            }
            if (opened && !leaf) {
                for (const auto& child : n->Children()) drawNode(child.get());
                ImGui::TreePop();
            }
            ImGui::PopID();
        };
        drawNode(scene->Root());
    }
    ImGui::EndChild();

    ImGui::SameLine();

    // ---- right: rules of the selected node ----
    ImGui::BeginChild("##sheet_rules", ImVec2(0.0f, availY), false);
    Node* node = ctx.selectedNode;
    if (scene != nullptr && node != nullptr && node->GetScene() != scene) node = nullptr;
    if (node == nullptr) {
        ImGui::Spacing();
        ImGui::TextWrapped("%s", tr("sheet.pick_node").c_str());
    } else {
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(GodotTheme::TextColor(), "%s", node->Name().c_str());
        ImGui::SameLine();
        ImGui::TextDisabled("· %s", tr("ws.sheet").c_str());
        if (!editable) {
            ImGui::SameLine();
            ImGui::TextColored(GodotTheme::WarnColor(), "%s", tr("sheet.locked").c_str());
        }
        EventSheetComponent* sheet = node->GetComponent<EventSheetComponent>();
        if (sheet == nullptr) {
            ImGui::Spacing();
            ImGui::TextWrapped("%s", tr("sheet.no_sheet_hint").c_str());
            ImGui::Spacing();
            ImGui::BeginDisabled(!editable);
            if (ImGui::Button(tr("sheet.add_sheet").c_str(), ImVec2(230.0f, 0.0f)) && editable) {
                editor->AddComponent(node, "EventSheetComponent");
            }
            ImGui::EndDisabled();
        } else {
            ImGui::Spacing();
            DrawSheetRules(editor, node, sheet, editable);
        }
    }
    ImGui::EndChild();

    ImGui::EndChild();
}

} // namespace ge::editor