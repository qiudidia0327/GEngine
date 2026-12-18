#include "editor/blueprint_editor/BlueprintEditor.h"

#include "blueprint/BlueprintNodeRegistry.h"
#include "editor/shell/EditorContext.h"
#include "editor/theme/GodotTheme.h"
#include "log/Logger.h"

#include "imgui.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <unordered_map>
#include <vector>

namespace ge {

namespace {

constexpr float kPinRow = 18.0f;
constexpr float kHeader = 26.0f;
constexpr float kNodeWidth = 172.0f;
constexpr float kSpawnStep = 48.0f;

ImU32 PinColor(PinType type) {
    using namespace ge::editor::theme;
    switch (type) {
        case PinType::Exec: return IM_COL32(230, 235, 240, 255);
        case PinType::Bool: return IM_COL32(220, 90, 90, 255);
        case PinType::Int: return IM_COL32(90, 190, 220, 255);
        case PinType::Float: return IM_COL32(110, 200, 120, 255);
        case PinType::String: return IM_COL32(205, 120, 210, 255);
        case PinType::Vec2: return IM_COL32(230, 160, 80, 255);
        case PinType::Vec3: return IM_COL32(230, 210, 90, 255);
        default: return IM_COL32(150, 160, 175, 255);
    }
}

ImU32 CategoryColor(const std::string& category) {
    if (category == "flow") return IM_COL32(78, 136, 199, 255);
    if (category == "debug") return IM_COL32(140, 110, 80, 255);
    if (category == "variable") return IM_COL32(120, 90, 160, 255);
    if (category == "math") return IM_COL32(70, 140, 110, 255);
    if (category == "logic") return IM_COL32(150, 110, 70, 255);
    if (category == "const") return IM_COL32(90, 100, 120, 255);
    return IM_COL32(90, 100, 120, 255);
}

struct PinHit {
    std::string nodeId;
    std::string pinName;
    bool isOutput = false;
    PinType type = PinType::Float;
    ImVec2 screen;
};

struct NodeRect {
    std::string nodeId;
    ImVec2 min;
    ImVec2 max;
};

} // namespace

void BlueprintEditor::Draw(editor::EditorContext& ctx) {
    using namespace ge::editor::theme;
    const BlueprintNodeRegistry& registry = BlueprintNodeRegistry::Get();

    // ---- top toolbar ----
    if (ImGui::Button("Save")) {
        SaveToFile();
        ctx.statusMessage = "Blueprint saved";
    }
    ImGui::SameLine();
    if (ImGui::Button("Run Preview")) {
        RunPreview();
        for (const auto& line : m_previewLog) {
            log::Logger::Get().Log(log::Level::Info, "blueprint", 0, "Preview: " + line);
        }
    }
    ImGui::SameLine();
    ImGui::Text("%s%s  (%d nodes, %d links, zoom %.0f%%)", m_graph.Name().c_str(),
                m_dirty ? " *" : "", static_cast<int>(m_graph.Nodes().size()),
                static_cast<int>(m_graph.Links().size()), m_zoom * 100.0f);
    if (!m_previewLog.empty()) {
        ImGui::SameLine();
        ImGui::TextDisabled("| preview log: %d", static_cast<int>(m_previewLog.size()));
    }
    ImGui::Separator();

    // ---- left: node library ----
    ImGui::BeginChild("##bp_library", ImVec2(178.0f, 0.0f), true);
    ImGui::TextUnformatted("Node Library");
    ImGui::Separator();
    std::string lastCategory;
    for (const auto& def : registry.All()) {
        if (def.category != lastCategory) {
            lastCategory = def.category;
            ImGui::Spacing();
            ImGui::TextColored(GodotTheme::AccentColor(), "[%s]", def.category.c_str());
        }
        const std::string label = def.title + "##" + def.type;
        if (ImGui::Selectable(label.c_str())) {
            const float spawn = 96.0f + static_cast<float>(m_spawnCounter % 6) * kSpawnStep;
            ++m_spawnCounter;
            const float wx = (-m_panX + spawn) / m_zoom;
            const float wy = (-m_panY + spawn) / m_zoom;
            AddNode(def.type, wx, wy);
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("%s\n%s", def.type.c_str(), def.description.c_str());
        }
    }
    ImGui::EndChild();

    ImGui::SameLine();

    // ---- right: inspector + variables (drawn after canvas so layout is canvas first) ----
    // Reserve right panel layout by drawing canvas in a child then right panel.
    const float rightWidth = 224.0f;
    const float canvasWidth = ImGui::GetContentRegionAvail().x - rightWidth - 8.0f;

    ImGui::BeginChild("##bp_canvas", ImVec2(canvasWidth > 100.0f ? canvasWidth : 100.0f, 0.0f), true,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse |
                          ImGuiWindowFlags_NoMove);
    {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 origin = ImGui::GetCursorScreenPos();
        const ImVec2 avail = ImGui::GetContentRegionAvail();
        ImGui::InvisibleButton("##bp_canvas_input", avail,
                               ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight |
                                   ImGuiButtonFlags_MouseButtonMiddle);
        const ImVec2 mouse = ImGui::GetMousePos();
        const bool canvasHovered = ImGui::IsItemHovered();

        // Pan (middle mouse drag) and zoom (wheel around cursor).
        if (canvasHovered && ImGui::IsMouseDragging(ImGuiMouseButton_Middle)) {
            m_panX += ImGui::GetIO().MouseDelta.x;
            m_panY += ImGui::GetIO().MouseDelta.y;
        }
        if (canvasHovered && ImGui::GetIO().MouseWheel != 0.0f) {
            const float oldZoom = m_zoom;
            m_zoom = std::clamp(m_zoom * (1.0f + 0.12f * ImGui::GetIO().MouseWheel), 0.35f, 2.2f);
            // Zoom around the mouse cursor.
            const ImVec2 worldBefore((mouse.x - origin.x - m_panX) / oldZoom,
                                     (mouse.y - origin.y - m_panY) / oldZoom);
            m_panX = mouse.x - origin.x - worldBefore.x * m_zoom;
            m_panY = mouse.y - origin.y - worldBefore.y * m_zoom;
        }

        auto toScreen = [&](float wx, float wy) {
            return ImVec2(origin.x + m_panX + wx * m_zoom, origin.y + m_panY + wy * m_zoom);
        };
        auto toWorld = [&](const ImVec2& s) {
            return ImVec2((s.x - origin.x - m_panX) / m_zoom, (s.y - origin.y - m_panY) / m_zoom);
        };

        // Background + grid.
        dl->AddRectFilled(origin, ImVec2(origin.x + avail.x, origin.y + avail.y),
                          ImGui::GetColorU32(GodotTheme::BaseColor()));
        const float gridWorld = 64.0f;
        const float gridPx = gridWorld * m_zoom;
        if (gridPx > 8.0f) {
            const float startX = std::fmod(m_panX, gridPx);
            const float startY = std::fmod(m_panY, gridPx);
            const ImU32 gridCol = IM_COL32(255, 255, 255, 14);
            for (float x = startX; x < avail.x; x += gridPx) {
                dl->AddLine(ImVec2(origin.x + x, origin.y), ImVec2(origin.x + x, origin.y + avail.y),
                            gridCol);
            }
            for (float y = startY; y < avail.y; y += gridPx) {
                dl->AddLine(ImVec2(origin.x, origin.y + y), ImVec2(origin.x + avail.x, origin.y + y),
                            gridCol);
            }
        }

        // Compute pin screen positions for all nodes.
        std::vector<PinHit> pins;
        std::vector<NodeRect> rects;
        std::unordered_map<std::string, ImVec2> nodeOrigin;
        for (const auto& node : m_graph.Nodes()) {
            const ImVec2 base = toScreen(node.x, node.y);
            nodeOrigin[node.id] = base;
            const ImVec2 size(kNodeWidth * m_zoom, (kHeader + 10.0f) * m_zoom);
            rects.push_back({node.id, base, ImVec2(base.x + size.x, base.y + size.y)});
            for (size_t i = 0; i < node.inputs.size(); ++i) {
                const PinHit hit{node.id, node.inputs[i].name, false, node.inputs[i].type,
                                 ImVec2(base.x, base.y + (kHeader + 6.0f + i * kPinRow) * m_zoom)};
                pins.push_back(hit);
            }
            for (size_t i = 0; i < node.outputs.size(); ++i) {
                const PinHit hit{node.id, node.outputs[i].name, true, node.outputs[i].type,
                                 ImVec2(base.x + kNodeWidth * m_zoom,
                                        base.y + (kHeader + 6.0f + i * kPinRow) * m_zoom)};
                pins.push_back(hit);
            }
        }
        auto findPin = [&](const std::string& nodeId, const std::string& pinName,
                           bool isOutput) -> const PinHit* {
            for (const auto& p : pins) {
                if (p.nodeId == nodeId && p.pinName == pinName && p.isOutput == isOutput) return &p;
            }
            return nullptr;
        };

        // Links (behind nodes).
        for (const auto& link : m_graph.Links()) {
            const PinHit* from = findPin(link.fromNode, link.fromPin, true);
            const PinHit* to = findPin(link.toNode, link.toPin, false);
            if (from == nullptr || to == nullptr) continue;
            const ImVec2 p1 = from->screen;
            const ImVec2 p4 = to->screen;
            const float bend = std::max(40.0f, std::fabs(p4.x - p1.x) * 0.5f) * m_zoom;
            const ImVec2 p2(p1.x + bend, p1.y);
            const ImVec2 p3(p4.x - bend, p4.y);
            dl->AddBezierCubic(p1, p2, p3, p4, PinColor(from->type), 2.4f * m_zoom, 0);
        }

        // Nodes.
        const float fontSize = std::max(9.0f, 15.0f * m_zoom);
        for (const auto& node : m_graph.Nodes()) {
            const ImVec2 base = nodeOrigin[node.id];
            const int rows = std::max(static_cast<int>(node.inputs.size()),
                                      static_cast<int>(node.outputs.size()));
            const ImVec2 size(kNodeWidth * m_zoom, (kHeader + 10.0f + rows * kPinRow) * m_zoom);
            const bool selected = (node.id == m_selectedId);
            dl->AddRectFilled(base, ImVec2(base.x + size.x, base.y + size.y),
                              ImGui::GetColorU32(GodotTheme::PanelColor()), 6.0f);
            const BlueprintNodeDef* def = registry.Find(node.type);
            const ImU32 headerCol = CategoryColor(def != nullptr ? def->category : "debug");
            dl->AddRectFilled(base, ImVec2(base.x + size.x, base.y + kHeader * m_zoom), headerCol,
                              6.0f, ImDrawFlags_RoundCornersTop);
            const std::string title = def != nullptr ? def->title : node.type;
            dl->AddText(ImGui::GetFont(), fontSize, ImVec2(base.x + 8.0f * m_zoom, base.y + 4.0f * m_zoom),
                        IM_COL32(240, 244, 250, 255), title.c_str());
            dl->AddRect(base, ImVec2(base.x + size.x, base.y + size.y),
                        selected ? IM_COL32(94, 151, 214, 255) : IM_COL32(18, 22, 28, 255),
                        selected ? 2.5f : 1.0f, 0, 6.0f);

            for (size_t i = 0; i < node.inputs.size(); ++i) {
                const ImVec2 pos = findPin(node.id, node.inputs[i].name, false)->screen;
                dl->AddCircleFilled(pos, 4.5f * m_zoom, PinColor(node.inputs[i].type));
                dl->AddText(ImGui::GetFont(), fontSize * 0.85f,
                            ImVec2(pos.x + 9.0f * m_zoom, pos.y - 8.0f * m_zoom),
                            IM_COL32(200, 210, 222, 255), node.inputs[i].name.c_str());
            }
            for (size_t i = 0; i < node.outputs.size(); ++i) {
                const ImVec2 pos = findPin(node.id, node.outputs[i].name, true)->screen;
                dl->AddCircleFilled(pos, 4.5f * m_zoom, PinColor(node.outputs[i].type));
                const float tw = ImGui::CalcTextSize(node.outputs[i].name.c_str()).x * 0.85f * m_zoom;
                dl->AddText(ImGui::GetFont(), fontSize * 0.85f,
                            ImVec2(pos.x - tw - 9.0f * m_zoom, pos.y - 8.0f * m_zoom),
                            IM_COL32(200, 210, 222, 255), node.outputs[i].name.c_str());
            }
        }

        // Link drag preview.
        const PinHit* hitPin = nullptr;
        for (const auto& p : pins) {
            const float dx = mouse.x - p.screen.x;
            const float dy = mouse.y - p.screen.y;
            if (dx * dx + dy * dy <= 100.0f) {
                hitPin = &p;
                break;
            }
        }
        if (m_linkDragging) {
            const PinHit* from = findPin(m_linkFromNode, m_linkFromPin, true);
            if (from != nullptr) {
                const float bend = std::max(40.0f, std::fabs(mouse.x - from->screen.x) * 0.5f);
                dl->AddBezierCubic(from->screen, ImVec2(from->screen.x + bend, from->screen.y),
                                   ImVec2(mouse.x - bend, mouse.y), mouse,
                                   PinColor(from->type), 2.0f, 0);
            }
        }
        if (hitPin != nullptr && !m_linkDragging) {
            dl->AddCircle(hitPin->screen, 8.0f * m_zoom, IM_COL32_WHITE, 0, 1.5f);
        }

        // ---- interaction ----
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && canvasHovered) {
            if (hitPin != nullptr) {
                if (hitPin->isOutput) {
                    m_linkFromNode = hitPin->nodeId;
                    m_linkFromPin = hitPin->pinName;
                    m_linkDragging = true;
                } else if (m_linkDragging) {
                    AddLink({m_linkFromNode, m_linkFromPin, hitPin->nodeId, hitPin->pinName});
                    m_linkDragging = false;
                }
            } else {
                if (m_linkDragging) m_linkDragging = false;
                // Node selection (topmost first: iterate reverse).
                bool hitNode = false;
                for (auto it = rects.rbegin(); it != rects.rend(); ++it) {
                    if (mouse.x >= it->min.x && mouse.x <= it->max.x && mouse.y >= it->min.y &&
                        mouse.y <= it->max.y) {
                        m_selectedId = it->nodeId;
                        hitNode = true;
                        break;
                    }
                }
                if (!hitNode) m_selectedId.clear();
            }
        }

        // Node dragging (left mouse on node, not started on a pin).
        static std::string dragNodeId;
        static float dragOrigX = 0.0f, dragOrigY = 0.0f;
        static ImVec2 dragMouseWorld{};
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && canvasHovered && hitPin == nullptr &&
            !m_selectedId.empty()) {
            const BlueprintNode* node = m_graph.FindNode(m_selectedId);
            if (node != nullptr) {
                dragNodeId = m_selectedId;
                dragOrigX = node->x;
                dragOrigY = node->y;
                dragMouseWorld = toWorld(mouse);
            }
        }
        if (!dragNodeId.empty()) {
            if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
                BlueprintNode* node = m_graph.FindNode(dragNodeId);
                if (node != nullptr) {
                    const ImVec2 world = toWorld(mouse);
                    float nx = dragOrigX + (world.x - dragMouseWorld.x);
                    float ny = dragOrigY + (world.y - dragMouseWorld.y);
                    if (ctx.gizmoSnap) SnapPosition(nx, ny);
                    node->x = nx;
                    node->y = ny;
                }
            } else {
                BlueprintNode* node = m_graph.FindNode(dragNodeId);
                if (node != nullptr) {
                    if (ctx.gizmoSnap) SnapPosition(node->x, node->y);
                    const bool moved = std::fabs(node->x - dragOrigX) > 0.01f ||
                                       std::fabs(node->y - dragOrigY) > 0.01f;
                    if (moved) {
                        const float fx = node->x, fy = node->y;
                        // Restore original then apply through the undo stack.
                        node->x = dragOrigX;
                        node->y = dragOrigY;
                        SetNodePosition(dragNodeId, fx, fy);
                        m_dirty = true;
                    }
                }
                dragNodeId.clear();
            }
        }

        // Keyboard shortcuts while the canvas is hovered.
        if (canvasHovered) {
            if (ImGui::IsKeyPressed(ImGuiKey_Delete, false) && !m_selectedId.empty()) {
                RemoveNode(m_selectedId);
            }
            if (ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_D, false)) {
                CopySelected();
                Paste();
            }
            if (ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_C, false)) {
                CopySelected();
            }
            if (ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_V, false)) {
                Paste();
            }
        }
    }
    ImGui::EndChild();

    ImGui::SameLine();

    // ---- right: node inspector + variables ----
    ImGui::BeginChild("##bp_right_panel", ImVec2(rightWidth > 120.0f ? rightWidth : 120.0f, 0.0f),
                      true);
    ImGui::TextUnformatted("Node");
    ImGui::Separator();
    BlueprintNode* selected = m_graph.FindNode(m_selectedId);
    if (selected != nullptr) {
        ImGui::TextDisabled("%s", selected->type.c_str());
        for (auto& pin : selected->inputs) {
            if (pin.isExec()) continue;
            ImGui::PushID(pin.name.c_str());
            switch (pin.type) {
                case PinType::Bool: {
                    bool v = pin.value.AsBool();
                    if (ImGui::Checkbox(pin.name.c_str(), &v)) {
                        SetPinValue(selected->id, pin.name, BlueprintValue::Bool(v));
                    }
                    break;
                }
                case PinType::Int: {
                    int v = static_cast<int>(pin.value.AsInt());
                    if (ImGui::DragInt(pin.name.c_str(), &v)) {
                        SetPinValue(selected->id, pin.name, BlueprintValue::Int(v));
                    }
                    break;
                }
                case PinType::Float: {
                    float v = static_cast<float>(pin.value.AsFloat());
                    if (ImGui::DragFloat(pin.name.c_str(), &v, 0.1f)) {
                        SetPinValue(selected->id, pin.name, BlueprintValue::Float(v));
                    }
                    break;
                }
                default: {
                    char buf[160];
                    const std::string cur = pin.value.AsString();
                    std::snprintf(buf, sizeof(buf), "%s", cur.c_str());
                    if (ImGui::InputText(pin.name.c_str(), buf, sizeof(buf),
                                         ImGuiInputTextFlags_EnterReturnsTrue)) {
                        SetPinValue(selected->id, pin.name,
                                    BlueprintValue::String(std::string(buf)));
                    }
                    break;
                }
            }
            ImGui::PopID();
        }
        if (ImGui::Button("Delete Node")) RemoveNode(selected->id);
    } else {
        ImGui::TextDisabled("Click a node to select it.");
    }

    ImGui::Spacing();
    ImGui::TextUnformatted("Variables");
    ImGui::Separator();
    std::string removeName;
    for (const auto& var : m_graph.Variables()) {
        ImGui::PushID(var.name.c_str());
        ImGui::Text("%s : %s = %s", var.name.c_str(), PinTypeName(var.type),
                    var.defaultValue.AsString().c_str());
        ImGui::SameLine();
        if (ImGui::SmallButton("x")) removeName = var.name;
        ImGui::PopID();
    }
    if (!removeName.empty()) RemoveVariable(removeName);
    if (ImGui::Button("Add Float Variable")) {
        const std::string name = "var" + std::to_string(m_graph.Variables().size() + 1);
        AddVariable(name, PinType::Float, BlueprintValue::Float(0.0));
    }
    ImGui::EndChild();
}

} // namespace ge
