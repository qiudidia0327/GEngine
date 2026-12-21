#include "editor/blueprint_editor/BlueprintEditor.h"

#include "blueprint/BlueprintNodeRegistry.h"
#include "editor/i18n/I18n.h"
#include "editor/shell/EditorContext.h"
#include "editor/theme/GodotTheme.h"
#include "editor/ui/Widgets.h"
#include "log/Logger.h"

#include "imgui.h"

#include <algorithm>
#include <cctype>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <string>
#include <unordered_map>
#include <vector>

namespace ge {

namespace {

using namespace ge::editor::theme;
using namespace ge::editor::ui;

// World-space (logical 96-dpi) node metrics; multiplied by zoom * uiScale on screen.
constexpr float kW = 214.0f;
constexpr float kHeaderH = 30.0f;
constexpr float kRowH = 22.5f;
constexpr float kPadTop = 8.0f;
constexpr float kPadBottom = 10.0f;
constexpr float kPinR = 5.0f;
constexpr float kPinInset = 12.0f;

ImU32 PinColor(PinType type, int alpha = 255) {
    switch (type) {
        case PinType::Exec: return IM_COL32(232, 238, 246, alpha);
        case PinType::Bool: return IM_COL32(226, 96, 96, alpha);
        case PinType::Int: return IM_COL32(86, 178, 226, alpha);
        case PinType::Float: return IM_COL32(104, 198, 122, alpha);
        case PinType::String: return IM_COL32(202, 122, 214, alpha);
        case PinType::Vec2: return IM_COL32(232, 160, 82, alpha);
        case PinType::Vec3: return IM_COL32(232, 208, 92, alpha);
        default: return IM_COL32(150, 162, 178, alpha);
    }
}

ImVec4 CategoryColor(const std::string& category) {
    if (category == "flow") return ImVec4(0.24f, 0.45f, 0.70f, 1.0f);
    if (category == "debug") return ImVec4(0.45f, 0.36f, 0.28f, 1.0f);
    if (category == "variable") return ImVec4(0.42f, 0.32f, 0.58f, 1.0f);
    if (category == "math") return ImVec4(0.24f, 0.48f, 0.40f, 1.0f);
    if (category == "logic") return ImVec4(0.52f, 0.38f, 0.24f, 1.0f);
    if (category == "const") return ImVec4(0.33f, 0.38f, 0.46f, 1.0f);
    if (category == "script") return ImVec4(0.48f, 0.32f, 0.54f, 1.0f);
    return ImVec4(0.34f, 0.39f, 0.47f, 1.0f);
}

std::string CategoryLabel(const std::string& category) {
    const std::string key = "bp.category." + category;
    const std::string translated = ge::editor::tr(key);
    return translated == key ? category : translated;
}

std::string FitFontText(ImFont* font, float fontSize, const std::string& text, float maxWidth) {
    if (font == nullptr || maxWidth <= 0.0f) return std::string();
    if (font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, text.c_str()).x <= maxWidth) return text;
    std::string out = text;
    const char* ellipsis = "…";
    while (!out.empty() &&
           font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, (out + ellipsis).c_str()).x > maxWidth) {
        out.pop_back();
        while (!out.empty() && (static_cast<unsigned char>(out.back()) & 0xC0) == 0x80) {
            out.pop_back();
        }
    }
    return out + ellipsis;
}

struct PinHit {
    std::string nodeId;
    std::string pinName;
    bool isOutput = false;
    PinType type = PinType::Exec;
    ImVec2 screen;
};

struct NodeGeom {
    ImVec2 base;
    ImVec2 size;
    float scale = 1.0f;
};

// Node type clicked in the library; consumed by the canvas block below (same frame).
std::string g_pendingBlueprintAdd;

void NodeMetrics(const BlueprintNode& node, float scale, ImVec2& outSize, float& outRows) {
    outRows = static_cast<float>(std::max(node.inputs.size(), node.outputs.size()));
    const float height =
        (kHeaderH + kPadTop + kPadBottom + std::max(1.0f, outRows) * kRowH) * scale;
    outSize = ImVec2(kW * scale, height);
}

float PinRowY(const NodeGeom& g, size_t index) {
    return g.base.y + (kHeaderH + kPadTop + (static_cast<float>(index) + 0.5f) * kRowH) * g.scale;
}

} // namespace

void BlueprintEditor::Draw(editor::EditorContext& ctx) {
    using ge::editor::tr;
    using namespace ge::editor::theme;
    using namespace ge::editor::ui;
    const BlueprintNodeRegistry& registry = BlueprintNodeRegistry::Get();
    const float s = ctx.uiScale > 0.0f ? ctx.uiScale : 1.0f;
    const float baseFont = ImGui::GetFontSize();
    ImFont* font = ImGui::GetFont();

    // ---- top toolbar ----
    const float barH = 34.0f * s;
    if (IconTextButton("bp_save", Icon::Save, tr("bp.save").c_str(), ImVec2(112.0f * s, barH),
                       false, false)) {
        SaveToFile();
        ctx.statusMessage = "Blueprint saved";
    }
    ImGui::SameLine();
    if (IconTextButton("bp_preview", Icon::Play, tr("bp.preview").c_str(),
                       ImVec2(122.0f * s, barH), false, true)) {
        RunPreview();
        for (const auto& line : m_previewLog) {
            log::Logger::Get().Log(log::Level::Info, "blueprint", 0, "Preview: " + line);
        }
    }
    ImGui::SameLine();
    if (IconTextButton("bp_add_comment", Icon::Info, tr("bp.add_comment").c_str(),
                       ImVec2(122.0f * s, barH))) {
        const float sc = m_zoom * s;
        const float wx = (300.0f - m_panX) / std::max(0.01f, sc);
        const float wy = (140.0f - m_panY) / std::max(0.01f, sc);
        AddComment(wx, wy);
    }
    ImGui::SameLine();
    if (IconTextButton("bp_fit", Icon::Scene, tr("bp.fit").c_str(), ImVec2(108.0f * s, barH))) {
        if (!m_graph.Nodes().empty()) {
            float minX = m_graph.Nodes().front().x;
            float minY = m_graph.Nodes().front().y;
            float maxX = minX + kW;
            float maxY = minY + kHeaderH + 80.0f;
            for (const auto& n : m_graph.Nodes()) {
                ImVec2 sz;
                float rows = 0.0f;
                NodeMetrics(n, 1.0f, sz, rows);
                minX = std::min(minX, n.x);
                minY = std::min(minY, n.y);
                maxX = std::max(maxX, n.x + kW);
                maxY = std::max(maxY, n.y + kHeaderH + kPadTop + kPadBottom +
                                             std::max(1.0f, rows) * kRowH);
            }
            m_zoom = 1.0f;
            m_panX = -minX * s + 40.0f * s;
            m_panY = -minY * s + 30.0f * s;
        } else {
            m_zoom = 1.0f;
            m_panX = 0.0f;
            m_panY = 0.0f;
        }
    }
    ImGui::SameLine();
    if (IconTextButton("bp_templates", Icon::Sparkle, tr("bp.templates").c_str(),
                       ImVec2(132.0f * s, barH), false, false)) {
        ImGui::OpenPopup("##bp_template_popup");
    }
    if (ImGui::BeginPopup("##bp_template_popup")) {
        ImGui::TextColored(GodotTheme::AccentColor(), "%s", tr("bp.templates").c_str());
        ImGui::TextDisabled("%s", tr("bp.templates_hint").c_str());
        ImGui::Separator();
        for (const auto& preset : Presets()) {
            ImGui::PushID(preset.id.c_str());
            if (ImGui::Selectable(tr(preset.titleKey).c_str())) {
                if (InsertPreset(preset.id)) {
                    ctx.statusMessage = tr(preset.titleKey);
                    if (m_graph.Nodes().size() <= 48) RunPreview();
                }
            }
            ImGui::TextDisabled("%s", tr(preset.descKey).c_str());
            ImGui::Spacing();
            ImGui::PopID();
        }
        ImGui::EndPopup();
    }
    ImGui::SameLine();
    ImGui::TextColored(GodotTheme::TextColor(), "%s%s", m_graph.Name().c_str(),
                       m_dirty ? " *" : "");
    ImGui::SameLine();
    const std::string counts = ge::editor::trf("bp.nodes_links", static_cast<int>(m_graph.Nodes().size()),
                                             static_cast<int>(m_graph.Links().size()));
    ImGui::TextDisabled(" | %s", counts.c_str());
    ImGui::SameLine();
    ImGui::TextDisabled(" | %s", tr("bp.hint_link").c_str());
    ImGui::Separator();

    // ---- left: node library ----
    const float leftW = 198.0f * s;
    const float rightW = 236.0f * s;
    ImGui::BeginChild("##bp_library", ImVec2(leftW, 0.0f), true);
    {
        ImGui::TextColored(GodotTheme::AccentColor(), "%s", tr("bp.library").c_str());
        static char searchBuf[96] = "";
        ImGui::SetNextItemWidth(-1.0f);
        ImGui::InputTextWithHint("##bp_search", tr("bp.search_hint").c_str(), searchBuf,
                                 sizeof(searchBuf));
        std::string filter = searchBuf;
        std::string filterLower = filter;
        for (char& c : filterLower) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        ImGui::Separator();
        std::string lastCategory;
        int shown = 0;
        for (const auto& def : registry.All()) {
            if (!filterLower.empty()) {
                std::string hay = def.title + " " + def.type + " " + def.description;
                for (char& c : hay) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                if (hay.find(filterLower) == std::string::npos) continue;
            }
            if (def.category != lastCategory) {
                lastCategory = def.category;
                ImGui::Spacing();
                const ImVec4 cat = CategoryColor(def.category);
                ImGui::PushStyleColor(ImGuiCol_Text, cat);
                ImGui::TextUnformatted(CategoryLabel(def.category).c_str());
                ImGui::PopStyleColor();
                ImGui::Separator();
            }
            ImGui::PushID(def.type.c_str());
            const ImVec2 p = ImGui::GetCursorScreenPos();
            const float rowH = 26.0f * s;
            const float rowW = std::max(24.0f * s, ImGui::GetContentRegionAvail().x);
            const bool clicked = ImGui::InvisibleButton("##bp_lib_item", ImVec2(rowW, rowH));
            const bool hovered = ImGui::IsItemHovered();
            ImDrawList* dl = ImGui::GetWindowDrawList();
            if (hovered || ImGui::IsItemActive()) {
                dl->AddRectFilled(p, ImVec2(p.x + rowW, p.y + rowH),
                                  ColorU32(ImVec4(GodotTheme::PanelHeaderColor().x,
                                                  GodotTheme::PanelHeaderColor().y,
                                                  GodotTheme::PanelHeaderColor().z, 0.95f)),
                                  5.0f * s);
            }
            const ImVec4 cat = CategoryColor(def.category);
            DrawIcon(dl, Icon::Dot, ImVec2(p.x + 10.0f * s, p.y + rowH * 0.5f), 8.0f * s,
                     ColorU32(cat));
            const float ty = p.y + (rowH - baseFont) * 0.5f;
            const std::string label =
                FitFontText(font, baseFont, def.title, rowW - 26.0f * s);
            dl->AddText(font, baseFont, ImVec2(p.x + 20.0f * s, ty),
                        ColorU32(GodotTheme::TextColor()), label.c_str());
            if (hovered) {
                ImGui::SetTooltip("%s\n%s", def.type.c_str(), def.description.c_str());
            }
            if (clicked) g_pendingBlueprintAdd = def.type;
            ++shown;
            ImGui::PopID();
        }
        if (shown == 0) ImGui::TextDisabled("(%s)", tr("bp.search_hint").c_str());
    }
    ImGui::EndChild();

    ImGui::SameLine();

    const float canvasW = ImGui::GetContentRegionAvail().x - rightW - 8.0f * s;
    ImGui::BeginChild("##bp_canvas", ImVec2(std::max(100.0f * s, canvasW), 0.0f), true,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse |
                          ImGuiWindowFlags_NoMove);
    {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 origin = ImGui::GetCursorScreenPos();
        const ImVec2 avail = ImGui::GetContentRegionAvail();
        const ImVec2 canvasEnd(origin.x + avail.x, origin.y + avail.y);
        ImGui::InvisibleButton("##bp_canvas_input", avail,
                               ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight |
                                   ImGuiButtonFlags_MouseButtonMiddle);
        const ImVec2 mouse = ImGui::GetMousePos();
        const bool canvasHovered = ImGui::IsItemHovered();
        const bool canvasActive = ImGui::IsItemActive();
        const bool canvasInput = canvasHovered || canvasActive;
        const float scale = m_zoom * s;

        auto toScreen = [&](float wx, float wy) {
            return ImVec2(origin.x + m_panX + wx * scale, origin.y + m_panY + wy * scale);
        };
        auto toWorld = [&](const ImVec2& scr) {
            return ImVec2((scr.x - origin.x - m_panX) / scale, (scr.y - origin.y - m_panY) / scale);
        };

        // Pan: middle drag, right drag, or Space/Alt + left drag. (Plain left drag on empty canvas is
        // a marquee box-selection instead of panning.)
        const ImGuiIO& io = ImGui::GetIO();
        const bool spaceHeld = ImGui::IsKeyDown(ImGuiKey_Space);
        const bool altHeld = ImGui::IsKeyDown(ImGuiKey_LeftAlt) ||
                             ImGui::IsKeyDown(ImGuiKey_RightAlt);
        const bool panning =
            canvasInput &&
            (ImGui::IsMouseDragging(ImGuiMouseButton_Middle, 0.0f) ||
             ImGui::IsMouseDragging(ImGuiMouseButton_Right, 0.0f) ||
             ((spaceHeld || altHeld) && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0.0f)));
        if (panning) {
            m_panX += io.MouseDelta.x;
            m_panY += io.MouseDelta.y;
        }
        // Zoom around cursor.
        if (canvasHovered && io.MouseWheel != 0.0f) {
            const float oldZoom = m_zoom;
            m_zoom = std::clamp(m_zoom * (1.0f + 0.12f * io.MouseWheel), 0.4f, 2.2f);
            const float oldScale = oldZoom * s;
            const float newScale = m_zoom * s;
            const ImVec2 worldBefore((mouse.x - origin.x - m_panX) / oldScale,
                                     (mouse.y - origin.y - m_panY) / oldScale);
            m_panX = mouse.x - origin.x - worldBefore.x * newScale;
            m_panY = mouse.y - origin.y - worldBefore.y * newScale;
        }
        // Keyboard navigation while the canvas is hovered: arrows pan, +/- zoom, Home resets.
        if (canvasHovered) {
            const float dt = io.DeltaTime > 0.0f ? io.DeltaTime : (1.0f / 60.0f);
            const float panSpeed = 420.0f * s * dt;
            if (ImGui::IsKeyDown(ImGuiKey_LeftArrow)) m_panX += panSpeed;
            if (ImGui::IsKeyDown(ImGuiKey_RightArrow)) m_panX -= panSpeed;
            if (ImGui::IsKeyDown(ImGuiKey_UpArrow)) m_panY += panSpeed;
            if (ImGui::IsKeyDown(ImGuiKey_DownArrow)) m_panY -= panSpeed;
            float zoomStep = 0.0f;
            if (ImGui::IsKeyPressed(ImGuiKey_Equal, true)) zoomStep += 0.05f;
            if (ImGui::IsKeyPressed(ImGuiKey_Minus, true)) zoomStep -= 0.05f;
            if (zoomStep != 0.0f) {
                const float oldZoom = m_zoom;
                m_zoom = std::clamp(m_zoom + zoomStep, 0.4f, 2.2f);
                const ImVec2 center(origin.x + avail.x * 0.5f, origin.y + avail.y * 0.5f);
                const float oldScale = oldZoom * s;
                const float newScale = m_zoom * s;
                const ImVec2 worldBefore((center.x - origin.x - m_panX) / oldScale,
                                         (center.y - origin.y - m_panY) / oldScale);
                m_panX = center.x - origin.x - worldBefore.x * newScale;
                m_panY = center.y - origin.y - worldBefore.y * newScale;
            }
            if (ImGui::IsKeyPressed(ImGuiKey_Home, false)) {
                m_zoom = 1.0f;
                m_panX = 0.0f;
                m_panY = 0.0f;
            }
        }

        // Background.
        dl->AddRectFilled(origin, canvasEnd, ColorU32(GodotTheme::BaseColor()));
        // Grid lines: subtle minor grid every 32 world units, brighter major grid every 128.
        const float minor = 32.0f * scale;
        const float major = 128.0f * scale;
        if (minor > 6.0f) {
            auto drawGrid = [&](float step, ImU32 color, float thickness) {
                float startX = std::fmod(m_panX, step);
                if (startX < 0.0f) startX += step;
                float startY = std::fmod(m_panY, step);
                if (startY < 0.0f) startY += step;
                for (float x = startX; x < avail.x; x += step) {
                    dl->AddLine(ImVec2(origin.x + x, origin.y), ImVec2(origin.x + x, canvasEnd.y),
                                color, thickness);
                }
                for (float y = startY; y < avail.y; y += step) {
                    dl->AddLine(ImVec2(origin.x, origin.y + y), ImVec2(canvasEnd.x, origin.y + y),
                                color, thickness);
                }
            };
            drawGrid(minor, IM_COL32(255, 255, 255, 10), 1.0f);
            if (major > 12.0f) drawGrid(major, IM_COL32(255, 255, 255, 20), 1.0f);
        }
        dl->PushClipRect(origin, canvasEnd, true);

        // Geometry for every node.
        std::unordered_map<std::string, NodeGeom> geoms;
        std::vector<PinHit> pins;
        std::vector<std::string> drawOrder;
        drawOrder.reserve(m_graph.Nodes().size());
        for (const auto& node : m_graph.Nodes()) {
            NodeGeom g;
            g.base = toScreen(node.x, node.y);
            g.scale = scale;
            float rows = 0.0f;
            NodeMetrics(node, scale, g.size, rows);
            geoms[node.id] = g;
            drawOrder.push_back(node.id);
            for (size_t i = 0; i < node.inputs.size(); ++i) {
                pins.push_back({node.id, node.inputs[i].name, false, node.inputs[i].type,
                                ImVec2(g.base.x, PinRowY(g, i))});
            }
            for (size_t i = 0; i < node.outputs.size(); ++i) {
                pins.push_back({node.id, node.outputs[i].name, true, node.outputs[i].type,
                                ImVec2(g.base.x + g.size.x, PinRowY(g, i))});
            }
        }
        auto findPin = [&](const std::string& nodeId, const std::string& pinName,
                           bool isOutput) -> const PinHit* {
            for (const auto& p : pins) {
                if (p.nodeId == nodeId && p.pinName == pinName && p.isOutput == isOutput) return &p;
            }
            return nullptr;
        };

        // Comment boxes (drawn behind links/nodes).
        for (const auto& comment : m_comments) {
            const ImVec2 a = toScreen(comment.x, comment.y);
            const ImVec2 b = toScreen(comment.x + comment.w, comment.y + comment.h);
            dl->AddRectFilled(a, b, IM_COL32(230, 180, 60, 26), 8.0f * scale);
            dl->AddRect(a, b, IM_COL32(230, 180, 60, 140), 8.0f * scale, 0, 1.5f * scale);
            const float headH = 24.0f * scale;
            dl->AddRectFilled(a, ImVec2(b.x, a.y + headH), IM_COL32(230, 180, 60, 58), 8.0f * scale,
                              ImDrawFlags_RoundCornersTop);
            const std::string fit =
                FitFontText(font, baseFont * 0.92f, comment.text, b.x - a.x - 16.0f * scale);
            dl->AddText(font, baseFont * 0.92f,
                        ImVec2(a.x + 8.0f * scale, a.y + (headH - baseFont * 0.92f) * 0.5f),
                        IM_COL32(245, 220, 160, 235), fit.c_str());
        }

        // Links (drawn behind nodes).
        for (const auto& link : m_graph.Links()) {
            const PinHit* from = findPin(link.fromNode, link.fromPin, true);
            const PinHit* to = findPin(link.toNode, link.toPin, false);
            if (from == nullptr || to == nullptr) continue;
            const ImVec2 p1 = from->screen;
            const ImVec2 p4 = to->screen;
            const float dx = p4.x - p1.x;
            const float bend = std::max(48.0f * scale, std::fabs(dx) * 0.5f);
            const ImVec2 p2(p1.x + bend, p1.y);
            const ImVec2 p3(p4.x - bend, p4.y);
            dl->AddBezierCubic(ImVec2(p1.x + 1.5f * scale, p1.y + 2.0f * scale),
                               ImVec2(p2.x + 1.5f * scale, p2.y + 2.0f * scale),
                               ImVec2(p3.x + 1.5f * scale, p3.y + 2.0f * scale),
                               ImVec2(p4.x + 1.5f * scale, p4.y + 2.0f * scale),
                               IM_COL32(0, 0, 0, 70), 4.0f * scale, 0);
            dl->AddBezierCubic(p1, p2, p3, p4, PinColor(from->type), 2.6f * scale, 0);
        }

        // Hovered pin (for both visuals and interaction).
        const PinHit* hoverPin = nullptr;
        if (canvasHovered) {
            const float hitR = std::max(11.0f * scale, 8.0f);
            float bestDist = hitR * hitR;
            for (const auto& p : pins) {
                const float dx = mouse.x - p.screen.x;
                const float dy = mouse.y - p.screen.y;
                const float d2 = dx * dx + dy * dy;
                if (d2 <= bestDist) {
                    bestDist = d2;
                    hoverPin = &p;
                }
            }
        }

        // Nodes.
        for (const auto& id : drawOrder) {
            const BlueprintNode* node = m_graph.FindNode(id);
            if (node == nullptr) continue;
            const NodeGeom& g = geoms[id];
            const ImVec2 p2(g.base.x + g.size.x, g.base.y + g.size.y);
            const bool selected = IsNodeSelected(node->id);
            const float rounding = 8.0f * scale;
            // Soft shadow.
            dl->AddRectFilled(ImVec2(g.base.x + 2.0f * scale, g.base.y + 4.0f * scale),
                              ImVec2(p2.x + 2.0f * scale, p2.y + 4.0f * scale),
                              IM_COL32(0, 0, 0, 55), rounding);
            dl->AddRectFilled(g.base, p2, ColorU32(GodotTheme::PanelColor()), rounding);
            const BlueprintNodeDef* def = registry.Find(node->type);
            const ImVec4 cat = CategoryColor(def != nullptr ? def->category : "debug");
            const float headerH = kHeaderH * scale;
            dl->AddRectFilled(g.base, ImVec2(p2.x, g.base.y + headerH),
                              ColorU32(ImVec4(cat.x * 0.9f, cat.y * 0.9f, cat.z * 0.9f, 1.0f)),
                              rounding, ImDrawFlags_RoundCornersTop);
            // Header divider.
            dl->AddLine(ImVec2(g.base.x, g.base.y + headerH), ImVec2(p2.x, g.base.y + headerH),
                        IM_COL32(0, 0, 0, 70), 1.0f * scale);
            // Border (rounding, flags, thickness order fixed).
            dl->AddRect(g.base, p2,
                        selected ? ColorU32(GodotTheme::AccentHover()) : IM_COL32(14, 18, 24, 230),
                        rounding, 0, (selected ? 2.2f : 1.0f) * scale);
            if (selected) {
                dl->AddRect(ImVec2(g.base.x - 2.0f * scale, g.base.y - 2.0f * scale),
                            ImVec2(p2.x + 2.0f * scale, p2.y + 2.0f * scale), IM_COL32(94, 151, 214, 60),
                            rounding + 2.0f * scale, 0, 3.0f * scale);
            }
            const float titleFont = baseFont * m_zoom;
            const std::string title = def != nullptr ? def->title : node->type;
            const std::string titleFit =
                FitFontText(font, titleFont, title, g.size.x - 22.0f * scale);
            dl->AddText(font, titleFont,
                        ImVec2(g.base.x + 11.0f * scale,
                               g.base.y + (headerH - titleFont) * 0.5f),
                        IM_COL32(244, 247, 252, 255), titleFit.c_str());

            const float pinFont = baseFont * m_zoom * 0.86f;
            const float labelMaxW = (kW - 2.0f * kPinInset - 20.0f) * scale;
            for (size_t i = 0; i < node->inputs.size(); ++i) {
                const PinHit* hit = findPin(node->id, node->inputs[i].name, false);
                if (hit == nullptr) continue;
                bool highlight = false;
                if (m_linkDragging) {
                    const PinHit* from = findPin(m_linkFromNode, m_linkFromPin, true);
                    if (from != nullptr && ArePinTypesCompatible(from->type, hit->type)) {
                        highlight = true;
                    }
                }
                const bool hot = (hoverPin == hit);
                const float r = (hot ? kPinR * 1.25f : kPinR) * scale;
                dl->AddCircleFilled(hit->screen, r + 1.5f * scale, IM_COL32(14, 18, 24, 230));
                dl->AddCircleFilled(hit->screen, r, PinColor(hit->type));
                if (highlight) {
                    dl->AddCircle(hit->screen, r + 4.0f * scale, IM_COL32(255, 255, 255, 180), 0,
                                  1.6f * scale);
                }
                const std::string nameFit =
                    FitFontText(font, pinFont, node->inputs[i].name, labelMaxW);
                dl->AddText(font, pinFont,
                            ImVec2(hit->screen.x + 11.0f * scale, hit->screen.y - pinFont * 0.5f),
                            IM_COL32(205, 214, 226, 255), nameFit.c_str());
            }
            for (size_t i = 0; i < node->outputs.size(); ++i) {
                const PinHit* hit = findPin(node->id, node->outputs[i].name, true);
                if (hit == nullptr) continue;
                const bool hot = (hoverPin == hit);
                const float r = (hot ? kPinR * 1.25f : kPinR) * scale;
                dl->AddCircleFilled(hit->screen, r + 1.5f * scale, IM_COL32(14, 18, 24, 230));
                dl->AddCircleFilled(hit->screen, r, PinColor(hit->type));
                const std::string nameFit =
                    FitFontText(font, pinFont, node->outputs[i].name, labelMaxW);
                const float tw = font->CalcTextSizeA(pinFont, FLT_MAX, 0.0f, nameFit.c_str()).x;
                dl->AddText(font, pinFont,
                            ImVec2(hit->screen.x - 11.0f * scale - tw,
                                   hit->screen.y - pinFont * 0.5f),
                            IM_COL32(205, 214, 226, 255), nameFit.c_str());
            }
        }

        // Link drag preview.
        if (m_linkDragging) {
            const PinHit* from = findPin(m_linkFromNode, m_linkFromPin, true);
            if (from != nullptr) {
                const float bend = std::max(48.0f * scale, std::fabs(mouse.x - from->screen.x) * 0.5f);
                dl->AddBezierCubic(from->screen, ImVec2(from->screen.x + bend, from->screen.y),
                                   ImVec2(mouse.x - bend, mouse.y), mouse,
                                   PinColor(from->type, 210), 2.4f * scale, 0);
                dl->AddCircleFilled(mouse, 4.0f * scale, PinColor(from->type));
            }
        }
        if (hoverPin != nullptr && !m_linkDragging) {
            dl->AddCircle(hoverPin->screen, 9.0f * scale, IM_COL32(255, 255, 255, 190), 0,
                          1.5f * scale);
        }
        dl->PopClipRect();

        // Navigation hint in the bottom-left corner.
        dl->AddText(font, baseFont * 0.85f,
                    ImVec2(origin.x + 10.0f * s, canvasEnd.y - 22.0f * s),
                    IM_COL32(150, 164, 184, 200), tr("bp.hint_nav").c_str());

        // Empty canvas hint.
        if (m_graph.Nodes().empty()) {
            const char* hint = tr("bp.empty_hint").c_str();
            const ImVec2 ts = ImGui::CalcTextSize(hint);
            const ImVec2 c(origin.x + avail.x * 0.5f, origin.y + avail.y * 0.5f);
            const ImVec2 boxMin(c.x - ts.x * 0.5f - 22.0f * s, c.y - ts.y * 0.5f - 18.0f * s);
            const ImVec2 boxMax(c.x + ts.x * 0.5f + 22.0f * s, c.y + ts.y * 0.5f + 18.0f * s);
            dl->AddRectFilled(boxMin, boxMax, IM_COL32(35, 42, 51, 210), 10.0f * s);
            dl->AddRect(boxMin, boxMax, IM_COL32(78, 136, 199, 150), 10.0f * s, 0, 1.5f * s);
            dl->AddText(font, baseFont, ImVec2(c.x - ts.x * 0.5f, c.y - ts.y * 0.5f),
                        ColorU32(GodotTheme::TextDimColor()), hint);
        }

        // Apply pending library add at canvas center.
        if (!g_pendingBlueprintAdd.empty() && !panning) {
            const ImVec2 center = toWorld(ImVec2(origin.x + avail.x * 0.5f, origin.y + avail.y * 0.5f));
            const float cascade = static_cast<float>(m_spawnCounter % 6) * 26.0f;
            ++m_spawnCounter;
            BlueprintNode* added = AddNode(g_pendingBlueprintAdd, center.x - kW * 0.5f + cascade,
                                           center.y - 60.0f + cascade * 0.6f);
            if (added != nullptr) SelectNode(added->id);
            g_pendingBlueprintAdd.clear();
        }

        // ---- interaction ----
        const bool leftClicked = ImGui::IsMouseClicked(ImGuiMouseButton_Left);
        const bool leftReleased = ImGui::IsMouseReleased(ImGuiMouseButton_Left);
        static std::string dragNodeId;
        static std::vector<std::pair<std::string, ImVec2>> dragOrigins;
        static ImVec2 dragMouseWorld{};
        static bool dragMoved = false;
        static bool marqueeActive = false;
        static ImVec2 marqueeStart{};
        static bool marqueeAdditive = false;

        auto hitNode = [&](const ImVec2& m) -> const BlueprintNode* {
            for (auto it = drawOrder.rbegin(); it != drawOrder.rend(); ++it) {
                const auto git = geoms.find(*it);
                if (git == geoms.end()) continue;
                const NodeGeom& g = git->second;
                if (m.x >= g.base.x && m.x <= g.base.x + g.size.x && m.y >= g.base.y &&
                    m.y <= g.base.y + g.size.y) {
                    return m_graph.FindNode(*it);
                }
            }
            return nullptr;
        };
        auto restoreDragOrigins = [&]() {
            for (const auto& entry : dragOrigins) {
                if (BlueprintNode* node = m_graph.FindNode(entry.first)) {
                    node->x = entry.second.x;
                    node->y = entry.second.y;
                }
            }
            dragOrigins.clear();
            dragNodeId.clear();
        };
        auto commitDragOrigins = [&]() {
            bool anyMoved = false;
            for (const auto& entry : dragOrigins) {
                BlueprintNode* node = m_graph.FindNode(entry.first);
                if (node == nullptr) continue;
                if (ctx.gizmoSnap) SnapPosition(node->x, node->y);
                const float fx = node->x;
                const float fy = node->y;
                const bool moved = std::fabs(fx - entry.second.x) > 0.01f ||
                                   std::fabs(fy - entry.second.y) > 0.01f;
                node->x = entry.second.x;
                node->y = entry.second.y;
                if (moved) {
                    SetNodePosition(entry.first, fx, fy);
                    anyMoved = true;
                }
            }
            if (anyMoved) m_dirty = true;
            dragOrigins.clear();
            dragNodeId.clear();
        };

        if (canvasInput && !panning) {
            if (leftClicked) {
                if (hoverPin != nullptr) {
                    if (hoverPin->isOutput) {
                        m_linkFromNode = hoverPin->nodeId;
                        m_linkFromPin = hoverPin->pinName;
                        m_linkDragging = true;
                        dragNodeId.clear();
                        dragOrigins.clear();
                    } else if (m_linkDragging) {
                        BlueprintLink link{m_linkFromNode, m_linkFromPin, hoverPin->nodeId,
                                           hoverPin->pinName};
                        std::string err;
                        if (!AddLink(link)) ctx.statusMessage = err;
                        m_linkDragging = false;
                    }
                } else {
                    if (m_linkDragging) m_linkDragging = false;
                    const BlueprintNode* hit = hitNode(mouse);
                    if (hit != nullptr) {
                        m_selectedComment = -1;
                        if (io.KeyCtrl) {
                            ToggleNodeSelection(hit->id);
                        } else if (!IsNodeSelected(hit->id)) {
                            SelectNode(hit->id);
                        } else {
                            m_selectedId = hit->id;
                        }
                        if (IsNodeSelected(hit->id)) {
                            dragNodeId = hit->id;
                            dragOrigins.clear();
                            for (const std::string& id : m_selectedIds) {
                                const BlueprintNode* n = m_graph.FindNode(id);
                                if (n != nullptr) dragOrigins.push_back({id, ImVec2(n->x, n->y)});
                            }
                            dragMouseWorld = toWorld(mouse);
                            dragMoved = false;
                        }
                    } else {
                        // Comment box click selects the comment; otherwise start a marquee.
                        bool hitComment = false;
                        for (int ci = static_cast<int>(m_comments.size()) - 1; ci >= 0; --ci) {
                            const auto& c = m_comments[static_cast<size_t>(ci)];
                            if (mouse.x >= c.x && mouse.x <= c.x + c.w && mouse.y >= c.y &&
                                mouse.y <= c.y + c.h) {
                                m_selectedComment = ci;
                                ClearSelection();
                                hitComment = true;
                                break;
                            }
                        }
                        if (!hitComment && !spaceHeld && !altHeld) {
                            marqueeActive = true;
                            marqueeStart = mouse;
                            marqueeAdditive = io.KeyCtrl;
                            if (!marqueeAdditive) ClearSelection();
                            m_selectedComment = -1;
                            dragNodeId.clear();
                            dragOrigins.clear();
                        }
                    }
                }
            }
            if (leftReleased) {
                if (m_linkDragging) {
                    if (hoverPin != nullptr && !hoverPin->isOutput &&
                        hoverPin->nodeId != m_linkFromNode) {
                        BlueprintLink link{m_linkFromNode, m_linkFromPin, hoverPin->nodeId,
                                           hoverPin->pinName};
                        std::string err;
                        if (!AddLink(link)) ctx.statusMessage = err;
                    }
                    m_linkDragging = false;
                }
                if (!dragNodeId.empty() || !dragOrigins.empty()) commitDragOrigins();
                if (marqueeActive) {
                    marqueeActive = false;
                    const float x0 = std::min(marqueeStart.x, mouse.x);
                    const float x1 = std::max(marqueeStart.x, mouse.x);
                    const float y0 = std::min(marqueeStart.y, mouse.y);
                    const float y1 = std::max(marqueeStart.y, mouse.y);
                    if (x1 - x0 > 3.0f || y1 - y0 > 3.0f) {
                        if (!marqueeAdditive) ClearSelection();
                        for (const auto& id : drawOrder) {
                            const auto git = geoms.find(id);
                            if (git == geoms.end()) continue;
                            const NodeGeom& g = git->second;
                            const bool intersect = g.base.x <= x1 && g.base.x + g.size.x >= x0 &&
                                                   g.base.y <= y1 && g.base.y + g.size.y >= y0;
                            if (intersect && !IsNodeSelected(id)) {
                                m_selectedIds.push_back(id);
                            }
                        }
                        m_selectedId = m_selectedIds.empty() ? std::string() : m_selectedIds.back();
                    }
                }
            }
            if (!dragNodeId.empty() && ImGui::IsMouseDown(ImGuiMouseButton_Left) &&
                !m_linkDragging && !marqueeActive) {
                const ImVec2 world = toWorld(mouse);
                const float dx = world.x - dragMouseWorld.x;
                const float dy = world.y - dragMouseWorld.y;
                for (const auto& entry : dragOrigins) {
                    BlueprintNode* node = m_graph.FindNode(entry.first);
                    if (node == nullptr) continue;
                    node->x = entry.second.x + dx;
                    node->y = entry.second.y + dy;
                    if (ctx.gizmoSnap) SnapPosition(node->x, node->y);
                    if (std::fabs(node->x - entry.second.x) > 0.01f ||
                        std::fabs(node->y - entry.second.y) > 0.01f) {
                        dragMoved = true;
                    }
                }
            }
            if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
                m_linkDragging = false;
                marqueeActive = false;
                restoreDragOrigins();
            }
            // Keyboard shortcuts while the canvas is hovered.
            if (ImGui::IsKeyPressed(ImGuiKey_Delete, false) && !m_selectedIds.empty()) {
                const std::vector<std::string> ids = m_selectedIds;
                for (const std::string& id : ids) RemoveNode(id);
                ClearSelection();
            }
            if (ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_D, false)) {
                DuplicateSelected();
            }
            if (ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_C, false)) {
                CopySelected();
            }
            if (ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_V, false)) {
                Paste();
            }
        } else if (leftReleased) {
            // Release outside the canvas: finish any pending link/drag/marquee cleanly.
            if (m_linkDragging) m_linkDragging = false;
            if (!dragOrigins.empty()) commitDragOrigins();
            marqueeActive = false;
        }
        if (marqueeActive) {
            const ImVec2 a(std::min(marqueeStart.x, mouse.x), std::min(marqueeStart.y, mouse.y));
            const ImVec2 b(std::max(marqueeStart.x, mouse.x), std::max(marqueeStart.y, mouse.y));
            dl->AddRectFilled(a, b, IM_COL32(78, 136, 199, 46));
            dl->AddRect(a, b, ColorU32(GodotTheme::AccentHover()), 0.0f, 0, 1.5f * scale);
        }
        (void)dragMoved;
    }
    ImGui::EndChild();

    ImGui::SameLine();

    // ---- right: node inspector + variables + preview log ----
    ImGui::BeginChild("##bp_right_panel", ImVec2(std::max(120.0f * s, rightW), 0.0f), true);
    {
        ImGui::TextColored(GodotTheme::AccentColor(), "%s", tr("bp.node_props").c_str());
        ImGui::Separator();
        BlueprintNode* selected = m_graph.FindNode(m_selectedId);
        if (m_selectedIds.size() > 1) {
            ImGui::TextColored(GodotTheme::AccentTextColor(), "%s",
                               editor::trf("bp.multi_selected", static_cast<int>(m_selectedIds.size())).c_str());
            ImGui::TextDisabled("%s", tr("bp.multi_hint").c_str());
            ImGui::Spacing();
        }
        if (selected != nullptr) {
            const BlueprintNodeDef* def = registry.Find(selected->type);
            const std::string title = def != nullptr ? def->title : selected->type;
            ImGui::TextUnformatted(title.c_str());
            ImGui::TextDisabled("%s", selected->type.c_str());
            ImGui::Spacing();
            for (auto& pin : selected->inputs) {
                if (pin.isExec()) continue;
                ImGui::PushID(pin.name.c_str());
                const ImVec4 pinCol = [&]() {
                    const ImU32 c = PinColor(pin.type);
                    return ImVec4(((c >> IM_COL32_R_SHIFT) & 0xFF) / 255.0f,
                                  ((c >> IM_COL32_G_SHIFT) & 0xFF) / 255.0f,
                                  ((c >> IM_COL32_B_SHIFT) & 0xFF) / 255.0f, 1.0f);
                }();
                ImGui::TextColored(pinCol, "%s", pin.name.c_str());
                ImGui::SetNextItemWidth(-1.0f);
                switch (pin.type) {
                    case PinType::Bool: {
                        bool v = pin.value.AsBool();
                        if (ImGui::Checkbox("##v", &v)) {
                            SetPinValue(selected->id, pin.name, BlueprintValue::Bool(v));
                        }
                        break;
                    }
                    case PinType::Int: {
                        int v = static_cast<int>(pin.value.AsInt());
                        if (ImGui::DragInt("##v", &v)) {
                            SetPinValue(selected->id, pin.name, BlueprintValue::Int(v));
                        }
                        break;
                    }
                    case PinType::Float: {
                        float v = static_cast<float>(pin.value.AsFloat());
                        if (ImGui::DragFloat("##v", &v, 0.1f)) {
                            SetPinValue(selected->id, pin.name, BlueprintValue::Float(v));
                        }
                        break;
                    }
                    default: {
                        char buf[192];
                        const std::string cur = pin.value.AsString();
                        std::snprintf(buf, sizeof(buf), "%s", cur.c_str());
                        if (ImGui::InputText("##v", buf, sizeof(buf),
                                             ImGuiInputTextFlags_EnterReturnsTrue)) {
                            SetPinValue(selected->id, pin.name,
                                        BlueprintValue::String(std::string(buf)));
                        }
                        break;
                    }
                }
                ImGui::PopID();
            }
            if (selected->inputs.size() <= 1 && selected->outputs.empty()) {
                ImGui::TextDisabled("%s", tr("bp.no_values").c_str());
            }
            ImGui::Spacing();
            if (IconTextButton("bp_delete_node", Icon::Trash, tr("bp.delete_node").c_str(),
                               ImVec2(-1.0f, 30.0f * s), false, false, true)) {
                RemoveNode(selected->id);
                ClearSelection();
            }
        } else if (m_selectedIds.empty()) {
            ImGui::TextWrapped("%s", tr("bp.no_selection").c_str());
        }

        ImGui::Spacing();
        ImGui::TextColored(GodotTheme::AccentColor(), "%s", tr("bp.variables").c_str());
        ImGui::Separator();
        std::string removeName;
        for (const auto& var : m_graph.Variables()) {
            ImGui::PushID(var.name.c_str());
            const float rowH = 24.0f * s;
            const ImVec2 p = ImGui::GetCursorScreenPos();
            ImDrawList* dl = ImGui::GetWindowDrawList();
            const float rowW = ImGui::GetContentRegionAvail().x;
            dl->AddRectFilled(p, ImVec2(p.x + rowW, p.y + rowH),
                              ColorU32(GodotTheme::PanelHeaderColor()), 5.0f * s);
            const std::string text =
                var.name + " : " + PinTypeName(var.type) + " = " + var.defaultValue.AsString();
            const std::string fit = FitFontText(font, baseFont, text, rowW - 34.0f * s);
            dl->AddText(font, baseFont, ImVec2(p.x + 8.0f * s, p.y + (rowH - baseFont) * 0.5f),
                        ColorU32(GodotTheme::TextColor()), fit.c_str());
            ImGui::Dummy(ImVec2(rowW - 26.0f * s, rowH));
            ImGui::SameLine();
            if (IconOnlyButton("##var_del", Icon::Close, ImVec2(22.0f * s, 22.0f * s), false,
                               tr("bp.var_remove").c_str())) {
                removeName = var.name;
            }
            ImGui::PopID();
        }
        if (!removeName.empty()) RemoveVariable(removeName);
        if (IconTextButton("bp_add_var", Icon::Plus, tr("bp.add_float_var").c_str(),
                           ImVec2(-1.0f, 28.0f * s))) {
            const std::string name = "var" + std::to_string(m_graph.Variables().size() + 1);
            AddVariable(name, PinType::Float, BlueprintValue::Float(0.0));
        }

        // ---- comment boxes ----
        ImGui::Spacing();
        ImGui::TextColored(GodotTheme::AccentColor(), "%s", tr("bp.comments").c_str());
        ImGui::Separator();
        static char commentBuf[512] = "";
        static int commentBufIndex = -1;
        for (int i = 0; i < static_cast<int>(m_comments.size()); ++i) {
            auto& c = m_comments[static_cast<size_t>(i)];
            ImGui::PushID(i);
            std::string label = c.text;
            const size_t nl = label.find('\n');
            if (nl != std::string::npos) label = label.substr(0, nl);
            if (label.empty()) label = tr("bp.comment_default");
            if (ImGui::Selectable((label + "##comment").c_str(), m_selectedComment == i)) {
                m_selectedComment = i;
                ClearSelection();
            }
            ImGui::PopID();
        }
        if (m_selectedComment >= 0 && m_selectedComment < static_cast<int>(m_comments.size())) {
            auto& c = m_comments[static_cast<size_t>(m_selectedComment)];
            if (commentBufIndex != m_selectedComment) {
                std::snprintf(commentBuf, sizeof(commentBuf), "%s", c.text.c_str());
                commentBufIndex = m_selectedComment;
            }
            ImGui::SetNextItemWidth(-1.0f);
            if (ImGui::InputTextMultiline("##comment_edit", commentBuf, sizeof(commentBuf),
                                          ImVec2(-1.0f, 70.0f * s))) {
                c.text = commentBuf;
            }
            if (IconTextButton("bp_comment_del", Icon::Trash, tr("bp.delete_comment").c_str(),
                               ImVec2(-1.0f, 28.0f * s), false, false, true)) {
                m_comments.erase(m_comments.begin() + m_selectedComment);
                m_selectedComment = -1;
                commentBufIndex = -1;
            }
        }
        if (IconTextButton("bp_add_comment_side", Icon::Plus, tr("bp.add_comment").c_str(),
                           ImVec2(-1.0f, 28.0f * s))) {
            const float sc = m_zoom * s;
            const float wx = (280.0f - m_panX) / std::max(0.01f, sc);
            const float wy = (140.0f - m_panY) / std::max(0.01f, sc);
            AddComment(wx, wy);
        }

        if (!m_previewLog.empty()) {
            ImGui::Spacing();
            ImGui::TextColored(GodotTheme::AccentColor(), "%s", tr("bp.preview_log").c_str());
            ImGui::Separator();
            ImGui::PushStyleColor(ImGuiCol_Text, GodotTheme::TextDimColor());
            for (const auto& line : m_previewLog) {
                ImGui::TextWrapped("%s", line.c_str());
            }
            ImGui::PopStyleColor();
        }
    }
    ImGui::EndChild();
}

} // namespace ge
