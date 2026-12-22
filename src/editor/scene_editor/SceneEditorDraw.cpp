#include "editor/scene_editor/SceneEditor.h"

#include "components/Collider2D.h"
#include "components/SpriteComponent.h"
#include "components/TileMapComponent.h"
#include "tilemap/TileMapRuntime.h"
#include "editor/i18n/I18n.h"
#include "editor/panels/Panels.h"
#include "editor/shell/EditorContext.h"
#include "editor/theme/GodotTheme.h"
#include "scene/Node.h"
#include "scene/Scene.h"

#include "imgui.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

namespace ge::editor {

namespace {

ImU32 ToU32(const ImVec4& c, float alphaOverride = -1.0f) {
    auto ch = [](float v) -> unsigned {
        if (v < 0.0f) v = 0.0f;
        if (v > 1.0f) v = 1.0f;
        return static_cast<unsigned>(v * 255.0f + 0.5f);
    };
    const float a = alphaOverride >= 0.0f ? alphaOverride : c.w;
    return IM_COL32(ch(c.x), ch(c.y), ch(c.z), ch(a));
}

ImVec4 WithAlpha(const ImVec4& c, float a) { return ImVec4(c.x, c.y, c.z, a); }

} // namespace

void SceneEditor::DrawViewport(EditorContext& ctx) {
    using namespace theme;
    Scene* scene = GetScene();
    ValidateSelection();
    const bool editable = IsEditable();

    ImVec2 avail = ImGui::GetContentRegionAvail();
    if (avail.x < 32.0f) avail.x = 32.0f;
    if (avail.y < 32.0f) avail.y = 32.0f;
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    m_canvasPos = origin;
    m_canvasSize = avail;
    m_lastCanvasSize = avail;

    ImGui::InvisibleButton("##scene_viewport_canvas", avail,
                           ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight |
                               ImGuiButtonFlags_MouseButtonMiddle);
    const bool hovered = ImGui::IsItemHovered();

    // Accept drops of .geprefab / .gescene files dragged from the file manager.
    if (editable) {
        if (ImGui::BeginDragDropTarget()) {
            if (const ImGuiPayload* payload =
                    ImGui::AcceptDragDropPayload("GE_ASSET_PATH")) {
                std::string rel(static_cast<const char*>(payload->Data),
                                static_cast<size_t>(payload->DataSize));
                const size_t nul = rel.find('\0');
                if (nul != std::string::npos) rel.resize(nul);
                while (!rel.empty() && (rel.back() == '\n' || rel.back() == '\r' ||
                                        rel.back() == ' '))
                    rel.pop_back();
                if (!rel.empty()) {
                    const Vec2 world = CanvasToWorld(ImGui::GetIO().MousePos, origin, avail);
                    InstantiateDroppedAsset(ctx, rel, nullptr, true, world);
                }
            }
            ImGui::EndDragDropTarget();
        }
    }
    ImGuiIO& io = ImGui::GetIO();
    ImDrawList* drawList = ImGui::GetWindowDrawList();

    // ---- navigation: wheel zooms around the cursor ----
    if (hovered && io.MouseWheel != 0.0f) {
        const Vec2 worldBefore = CanvasToWorld(io.MousePos, origin, avail);
        SetZoom(m_zoom * std::pow(1.15f, io.MouseWheel));
        const Vec2 worldAfter = CanvasToWorld(io.MousePos, origin, avail);
        m_cameraPos.x += worldBefore.x - worldAfter.x;
        m_cameraPos.y += worldBefore.y - worldAfter.y;
    }

    // ---- pan: middle mouse drag, or Space + left mouse drag ----
    const bool spacePan = ImGui::IsKeyDown(ImGuiKey_Space);
    const bool panGesture =
        ImGui::IsItemActive() &&
        (ImGui::IsMouseDown(ImGuiMouseButton_Middle) ||
         (spacePan && ImGui::IsMouseDown(ImGuiMouseButton_Left)));
    if (panGesture) {
        const float zppu = kBasePixelsPerUnit * m_zoom;
        m_cameraPos.x -= io.MouseDelta.x / zppu;
        m_cameraPos.y += io.MouseDelta.y / zppu;
    }
    if (hovered && !io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_F, false)) {
        if (Node* selected = SelectedNode()) FrameNode(selected);
    }
    if (hovered && ImGui::IsKeyPressed(ImGuiKey_Home, false)) FrameAll();

    // ---- selection / drag start (left click while editable) ----
    const int gizmoMode = ctx.gizmoMode;
    if (m_drag == DragMode::None && editable && hovered &&
        ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !panGesture && !spacePan) {
        const Vec2 world = CanvasToWorld(io.MousePos, origin, avail);
        Node* hit = HitTestWorld(world);
        if (hit == nullptr) {
            if (gizmoMode == 0) {
                if (!io.KeyCtrl) ClearSelection();
                m_additiveBoxSelect = io.KeyCtrl;
                m_drag = DragMode::BoxSelect;
                m_dragStartScreen = io.MousePos;
                m_dragStartWorld = world;
            } else if (!io.KeyCtrl) {
                ClearSelection();
            }
        } else {
            if (io.KeyCtrl) {
                if (!IsSelected(hit)) AddToSelection(hit);
            } else if (!IsSelected(hit) || hit != SelectedNode()) {
                SelectSingle(hit);
            }
            if (gizmoMode >= 1 && gizmoMode <= 3) {
                const std::vector<Node*> nodes = SelectedNodes();
                if (!nodes.empty()) {
                    m_drag = gizmoMode == 1 ? DragMode::Move
                                            : (gizmoMode == 2 ? DragMode::Rotate : DragMode::Scale);
                    m_dragStartScreen = io.MousePos;
                    m_dragStartWorld = world;
                    m_dragNodes = nodes;
                    m_dragBefore.clear();
                    m_dragBefore.reserve(nodes.size());
                    for (Node* node : nodes) m_dragBefore.push_back(node->LocalTransform());
                    m_dragChanged = false;
                }
            }
        }
    }

    // ---- drag update / finish ----
    if (m_drag != DragMode::None) {
        const bool leftDown = ImGui::IsMouseDown(ImGuiMouseButton_Left);
        if (m_drag == DragMode::BoxSelect) {
            if (!leftDown) FinishDrag(ctx);
        } else if (!leftDown) {
            FinishDrag(ctx);
        } else if (!editable) {
            CancelDrag();
        } else {
            const Vec2 world = CanvasToWorld(io.MousePos, origin, avail);
            const float dxWorld = world.x - m_dragStartWorld.x;
            const float dyWorld = world.y - m_dragStartWorld.y;
            const float dxPixels = io.MousePos.x - m_dragStartScreen.x;
            for (size_t i = 0; i < m_dragNodes.size() && i < m_dragBefore.size(); ++i) {
                Node* node = m_dragNodes[i];
                if (node == nullptr || node->GetScene() != scene) continue;
                Transform t = m_dragBefore[i];
                if (m_drag == DragMode::Move) {
                    t.position.x += dxWorld;
                    t.position.y += dyWorld;
                    if (ctx.gizmoSnap) {
                        t.position.x = std::round(t.position.x / kSnapPosition) * kSnapPosition;
                        t.position.y = std::round(t.position.y / kSnapPosition) * kSnapPosition;
                    }
                } else if (m_drag == DragMode::Rotate) {
                    float angle = dxPixels * 0.5f;
                    if (ctx.gizmoSnap) {
                        angle = std::round(angle / kSnapRotationDeg) * kSnapRotationDeg;
                    }
                    t.rotationEuler.z += angle;
                } else if (m_drag == DragMode::Scale) {
                    const float factor = std::max(0.01f, 1.0f + dxPixels * 0.01f);
                    float sx = t.scale.x * factor;
                    float sy = t.scale.y * factor;
                    if (ctx.gizmoSnap) {
                        sx = std::round(sx / kSnapScale) * kSnapScale;
                        sy = std::round(sy / kSnapScale) * kSnapScale;
                        if (std::fabs(sx) < kSnapScale) sx = sx < 0.0f ? -kSnapScale : kSnapScale;
                        if (std::fabs(sy) < kSnapScale) sy = sy < 0.0f ? -kSnapScale : kSnapScale;
                    }
                    t.scale.x = sx;
                    t.scale.y = sy;
                }
                if (t != m_dragBefore[i]) {
                    node->SetLocalTransform(t);
                    m_dragChanged = true;
                }
            }
        }
        if (m_drag != DragMode::None && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
            CancelDrag();
        }
    }

    // ---- drawing ----
    const ImVec2 canvasEnd(origin.x + avail.x, origin.y + avail.y);
    drawList->PushClipRect(origin, canvasEnd, true);
    drawList->AddRectFilled(origin, canvasEnd, ToU32(GodotTheme::BaseColor()));

    const Vec2 worldMin = CanvasToWorld(origin, origin, avail);
    const Vec2 worldMax = CanvasToWorld(canvasEnd, origin, avail);
    const float zppu = kBasePixelsPerUnit * m_zoom;

    // Grid: calm dot matrix at half-step intersections plus faint major lines (adaptive so
    // dots never get denser than ~16 px). Far less busy than the old full-line grid.
    float step = 1.0f;
    while (step * zppu < 28.0f) step *= 2.0f;
    const float halfStep = step * 0.5f;
    const float dotPx = std::max(0.75f, 1.0f * (ctx.uiScale > 0.0f ? ctx.uiScale : 1.0f));
    const ImU32 dotColor = ToU32(WithAlpha(GodotTheme::SeparatorColor(), 0.78f));
    const ImU32 gridColor = ToU32(WithAlpha(GodotTheme::SeparatorColor(), 0.36f));
    const ImU32 axisXColor = ToU32(WithAlpha(GodotTheme::ErrorColor(), 0.36f));
    const ImU32 axisYColor = ToU32(WithAlpha(GodotTheme::SuccessColor(), 0.36f));
    const float firstDotX = std::floor(worldMin.x / halfStep) * halfStep;
    const float firstDotY = std::floor(worldMin.y / halfStep) * halfStep;
    for (float x = firstDotX; x <= worldMax.x + halfStep; x += halfStep) {
        const float px = origin.x + (x - static_cast<float>(m_cameraPos.x)) * zppu + avail.x * 0.5f;
        if (px < origin.x || px > canvasEnd.x) continue;
        for (float y = firstDotY; y <= worldMax.y + halfStep; y += halfStep) {
            const float py = origin.y + (y - static_cast<float>(m_cameraPos.y)) * zppu + avail.y * 0.5f;
            if (py < origin.y || py > canvasEnd.y) continue;
            drawList->AddRectFilled(ImVec2(px - dotPx * 0.5f, py - dotPx * 0.5f),
                                    ImVec2(px + dotPx * 0.5f, py + dotPx * 0.5f), dotColor);
        }
    }
    const float firstX = std::floor(worldMin.x / step) * step;
    for (float x = firstX; x <= worldMax.x + step; x += step) {
        if (std::fabs(x) < 1e-4f) continue;
        const Vec2 wc = WorldToCanvas(Vec2{x, worldMin.y}, origin, avail);
        drawList->AddLine(ImVec2(wc.x, origin.y), ImVec2(wc.x, canvasEnd.y), gridColor, 1.0f);
    }
    const float firstY = std::floor(worldMin.y / step) * step;
    for (float y = firstY; y <= worldMax.y + step; y += step) {
        if (std::fabs(y) < 1e-4f) continue;
        const Vec2 wc = WorldToCanvas(Vec2{worldMin.x, y}, origin, avail);
        drawList->AddLine(ImVec2(origin.x, wc.y), ImVec2(canvasEnd.x, wc.y), gridColor, 1.0f);
    }
    // World axes (drawn once, slightly brighter than the major grid).
    const Vec2 axisOrigin = WorldToCanvas(Vec2{0.0f, 0.0f}, origin, avail);
    if (axisOrigin.x >= origin.x && axisOrigin.x <= canvasEnd.x) {
        drawList->AddLine(ImVec2(axisOrigin.x, origin.y), ImVec2(axisOrigin.x, canvasEnd.y),
                          axisYColor, 1.2f);
    }
    if (axisOrigin.y >= origin.y && axisOrigin.y <= canvasEnd.y) {
        drawList->AddLine(ImVec2(origin.x, axisOrigin.y), ImVec2(canvasEnd.x, axisOrigin.y),
                          axisXColor, 1.2f);
    }

    Node* hoverNode = nullptr;
    if (hovered && m_drag == DragMode::None && scene != nullptr) {
        hoverNode = HitTestWorld(CanvasToWorld(io.MousePos, origin, avail));
    }

    if (scene != nullptr && scene->Root() != nullptr) {
        std::function<void(Node*)> drawNode = [&](Node* node) {
            if (node == nullptr) return;
            if (node != scene->Root()) {
                Vec2 center;
                Vec2 half;
                bool circle = false;
                float radius = 0.0f;
                NodeWorldBounds2D(node, center, half, circle, radius);
                const Vec2 cs = WorldToCanvas(center, origin, avail);
                const ImVec2 sc(cs.x, cs.y);
                if (sc.x > origin.x - 240.0f && sc.x < canvasEnd.x + 240.0f &&
                    sc.y > origin.y - 240.0f && sc.y < canvasEnd.y + 240.0f) {
                    const bool active = node->IsActiveInHierarchy();
                    const float alpha = active ? 1.0f : 0.45f;
                    ImVec4 fill = GodotTheme::PanelHeaderColor();
                    ImVec4 outline = GodotTheme::TextDimColor();
                    if (const auto* sprite = node->GetComponent<SpriteComponent>()) {
                        fill = ImVec4(sprite->color.x, sprite->color.y, sprite->color.z, sprite->color.w);
                        outline = GodotTheme::TextColor();
                    } else if (node->GetComponent<BoxCollider2D>() != nullptr ||
                               node->GetComponent<CircleCollider2D>() != nullptr) {
                        fill = GodotTheme::SuccessColor();
                        outline = GodotTheme::SuccessColor();
                    }
                    const float hw = half.x * zppu;
                    const float hh = half.y * zppu;
                    if (circle) {
                        const float r = radius * zppu;
                        drawList->AddCircleFilled(sc, r, ToU32(WithAlpha(fill, 0.30f * alpha)));
                        drawList->AddCircle(sc, r, ToU32(WithAlpha(outline, 0.85f * alpha)), 0,
                                            1.5f);
                    } else {
                        const ImVec2 minPt(sc.x - hw, sc.y - hh);
                        const ImVec2 maxPt(sc.x + hw, sc.y + hh);
                        drawList->AddRectFilled(minPt, maxPt, ToU32(WithAlpha(fill, 0.30f * alpha)));
                        drawList->AddRect(minPt, maxPt, ToU32(WithAlpha(outline, 0.85f * alpha)), 0.0f,
                                          0, 1.5f);
                    }
                    drawList->AddCircleFilled(
                        sc, 2.5f, ToU32(WithAlpha(GodotTheme::AccentColor(), alpha)));
                    if (zppu >= 14.0f || IsSelected(node) || node == hoverNode) {
                        drawList->AddText(
                            ImVec2(sc.x - hw, sc.y - hh - 15.0f),
                            ToU32(WithAlpha(GodotTheme::TextColor(), 0.8f * alpha)),
                            node->Name().c_str());
                    }
                    if (node == hoverNode && !IsSelected(node)) {
                        const ImU32 hover = ToU32(GodotTheme::AccentHover());
                        if (circle) drawList->AddCircle(sc, radius * zppu + 2.0f, hover, 0, 2.0f);
                        else drawList->AddRect(ImVec2(sc.x - hw - 2.0f, sc.y - hh - 2.0f),
                                               ImVec2(sc.x + hw + 2.0f, sc.y + hh + 2.0f), hover, 0.0f,
                                               0, 2.0f);
                    }
                    if (IsSelected(node)) {
                        const ImU32 accent = ToU32(GodotTheme::AccentColor());
                        if (circle) drawList->AddCircle(sc, radius * zppu + 3.0f, accent, 0, 2.5f);
                        else drawList->AddRect(ImVec2(sc.x - hw - 3.0f, sc.y - hh - 3.0f),
                                               ImVec2(sc.x + hw + 3.0f, sc.y + hh + 3.0f), accent, 0.0f,
                                               0, 2.5f);
                    }
                    // Tile map preview (v2: legacy grid + atlas map, via TileMapRuntime).
                    if (auto* tm = node->GetComponent<TileMapComponent>()) {
                        if (tm->visible) {
                            tm->EnsureMapLoaded();
                            std::vector<TileQuad> tileQuads;
                            TileMapRuntime::CollectQuadsForNode(*node, tileQuads);
                            for (const TileQuad& q : tileQuads) {
                                const Vec2 c = WorldToCanvas(Vec2{q.center.x, q.center.y}, origin, avail);
                                const Vec2 h = WorldToCanvas(
                                                    Vec2{q.center.x + q.size.x * 0.5f,
                                                         q.center.y + q.size.y * 0.5f},
                                                    origin, avail) - c;
                                const float shade = 0.55f + static_cast<float>(q.gid % 5) * 0.08f;
                                const ImVec4 base = ImVec4(tm->color.x * shade, tm->color.y * shade,
                                                           tm->color.z * shade, tm->color.w);
                                const float x0 = std::min(c.x - h.x, c.x + h.x);
                                const float x1 = std::max(c.x - h.x, c.x + h.x);
                                const float y0 = std::min(c.y - h.y, c.y + h.y);
                                const float y1 = std::max(c.y - h.y, c.y + h.y);
                                drawList->AddRectFilled(ImVec2(x0, y0), ImVec2(x1, y1),
                                                        ToU32(WithAlpha(base, 0.55f * alpha)));
                                drawList->AddRect(ImVec2(x0, y0), ImVec2(x1, y1),
                                                  ToU32(WithAlpha(GodotTheme::BorderColor(),
                                                                  0.65f * alpha)),
                                                  0.0f, 0, 1.0f);
                            }
                        }
                    }
                    // Collider wireframe overlays (always on top of the fill; green = trigger
                    // tinted differently so designers can spot sensors at a glance).
                    {
                        const Vec3 nwp = node->WorldPosition();
                        if (const auto* box = node->GetComponent<BoxCollider2D>()) {
                            const Vec2 ctr{nwp.x + box->offset.x, nwp.y + box->offset.y};
                            const Vec2 a = WorldToCanvas(
                                Vec2{ctr.x - box->size.x * 0.5f, ctr.y - box->size.y * 0.5f}, origin, avail);
                            const Vec2 b = WorldToCanvas(
                                Vec2{ctr.x + box->size.x * 0.5f, ctr.y + box->size.y * 0.5f}, origin, avail);
                            const float x0 = std::min(a.x, b.x), x1 = std::max(a.x, b.x);
                            const float y0 = std::min(a.y, b.y), y1 = std::max(a.y, b.y);
                            const ImVec4 col = box->trigger ? GodotTheme::WarnColor()
                                                            : GodotTheme::SuccessColor();
                            const ImU32 line = ToU32(WithAlpha(col, 0.95f * alpha));
                            drawList->AddRect(ImVec2(x0, y0), ImVec2(x1, y1), line, 0.0f, 0, 1.6f);
                            // Corner ticks to make small collider boxes readable.
                            const float tick = std::min(6.0f, std::min(x1 - x0, y1 - y0) * 0.3f);
                            if (tick > 1.0f) {
                                drawList->AddLine(ImVec2(x0, y0), ImVec2(x0 + tick, y0), line, 2.6f);
                                drawList->AddLine(ImVec2(x1, y0), ImVec2(x1 - tick, y0), line, 2.6f);
                                drawList->AddLine(ImVec2(x0, y1), ImVec2(x0 + tick, y1), line, 2.6f);
                                drawList->AddLine(ImVec2(x1, y1), ImVec2(x1 - tick, y1), line, 2.6f);
                            }
                        }
                        if (const auto* circ = node->GetComponent<CircleCollider2D>()) {
                            const Vec2 ctr{nwp.x + circ->offset.x, nwp.y + circ->offset.y};
                            const Vec2 cc = WorldToCanvas(ctr, origin, avail);
                            const float rr = std::max(1.0f, circ->radius * zppu);
                            const ImVec4 col = circ->trigger ? GodotTheme::WarnColor()
                                                             : GodotTheme::SuccessColor();
                            const ImU32 line = ToU32(WithAlpha(col, 0.95f * alpha));
                            drawList->AddCircle(ImVec2(cc.x, cc.y), rr, line, 0, 1.6f);
                            drawList->AddLine(ImVec2(cc.x - 3.0f, cc.y), ImVec2(cc.x + 3.0f, cc.y), line, 1.2f);
                            drawList->AddLine(ImVec2(cc.x, cc.y - 3.0f), ImVec2(cc.x, cc.y + 3.0f), line, 1.2f);
                        }
                    }
                }
            }
            for (const auto& child : node->Children()) drawNode(child.get());
        };
        drawNode(scene->Root());
    }

    // Gizmo for the primary selected node (visual indicator of the active tool mode).
    if (Node* primary = SelectedNode()) {
        const Vec3 wp = primary->WorldPosition();
        const Vec2 cs = WorldToCanvas(Vec2{wp.x, wp.y}, origin, avail);
        const ImVec2 c(cs.x, cs.y);
        const ImU32 accent = ToU32(GodotTheme::AccentColor());
        const ImU32 accentHover = ToU32(GodotTheme::AccentHover());
        const ImU32 axisX = ToU32(WithAlpha(GodotTheme::ErrorColor(), 0.95f));
        const ImU32 axisY = ToU32(WithAlpha(GodotTheme::SuccessColor(), 0.95f));
        if (gizmoMode == 1) { // move
            const float len = 60.0f;
            drawList->AddLine(c, ImVec2(c.x + len, c.y), axisX, 2.5f);
            drawList->AddTriangleFilled(ImVec2(c.x + len + 9.0f, c.y),
                                        ImVec2(c.x + len, c.y - 5.0f),
                                        ImVec2(c.x + len, c.y + 5.0f), axisX);
            drawList->AddLine(c, ImVec2(c.x, c.y - len), axisY, 2.5f);
            drawList->AddTriangleFilled(ImVec2(c.x, c.y - len - 9.0f),
                                        ImVec2(c.x - 5.0f, c.y - len),
                                        ImVec2(c.x + 5.0f, c.y - len), axisY);
            drawList->AddRectFilled(ImVec2(c.x - 4.0f, c.y - 4.0f),
                                    ImVec2(c.x + 4.0f, c.y + 4.0f), accent);
        } else if (gizmoMode == 2) { // rotate
            const float r = 46.0f;
            drawList->AddCircle(c, r, accent, 0, 2.5f);
            drawList->AddLine(ImVec2(c.x, c.y - r - 8.0f), ImVec2(c.x, c.y - r + 8.0f), accentHover,
                              2.5f);
        } else if (gizmoMode == 3) { // scale
            const float len = 54.0f;
            drawList->AddLine(c, ImVec2(c.x + len, c.y), accent, 2.5f);
            drawList->AddLine(c, ImVec2(c.x, c.y - len), accent, 2.5f);
            drawList->AddRectFilled(ImVec2(c.x + len - 4.0f, c.y - 4.0f),
                                    ImVec2(c.x + len + 4.0f, c.y + 4.0f), accentHover);
            drawList->AddRectFilled(ImVec2(c.x - 4.0f, c.y - len - 4.0f),
                                    ImVec2(c.x + 4.0f, c.y - len + 4.0f), accentHover);
        }
    }

    // Box-select rectangle.
    if (m_drag == DragMode::BoxSelect) {
        const ImVec2 mn(std::min(m_dragStartScreen.x, io.MousePos.x),
                        std::min(m_dragStartScreen.y, io.MousePos.y));
        const ImVec2 mx(std::max(m_dragStartScreen.x, io.MousePos.x),
                        std::max(m_dragStartScreen.y, io.MousePos.y));
        drawList->AddRectFilled(mn, mx, ToU32(GodotTheme::SelectionColor()));
        drawList->AddRect(mn, mx, ToU32(GodotTheme::AccentColor()));
    }

    // Overlay HUD pills (unified capsule style with the 3D viewport).
    {
        const float hs = ctx.uiScale > 0.0f ? ctx.uiScale : 1.0f;
        auto drawPill = [&](const char* text, float x, float y, const ImVec4& textCol,
                            const ImVec4& bgCol) -> ImVec2 {
            const ImVec2 ts = ImGui::CalcTextSize(text);
            const float padX = 9.0f * hs;
            const float padY = 4.0f * hs;
            const ImVec2 pmin(x, y);
            const ImVec2 pmax(x + ts.x + padX * 2.0f, y + ts.y + padY * 2.0f);
            const float round = 7.0f * hs;
            drawList->AddRectFilled(pmin, pmax, ToU32(bgCol), round);
            drawList->AddRect(pmin, pmax, ToU32(WithAlpha(GodotTheme::SeparatorColor(), 0.70f)),
                              round, 0, 1.0f);
            drawList->AddText(ImVec2(pmin.x + padX, pmin.y + padY), ToU32(textCol), text);
            return pmax;
        };
        char info[256];
        std::snprintf(info, sizeof(info), "%s  |  %s: %d  |  Zoom: %d%%",
                      scene != nullptr ? scene->Name().c_str() : "Scene",
                      tr("status.nodes").c_str(),
                      scene != nullptr ? static_cast<int>(scene->NodeCount()) : 0,
                      static_cast<int>(std::lround(m_zoom * 100.0f)));
        const ImVec4 pillBg =
            WithAlpha(theme::GodotTheme::PanelAltColor(), GodotTheme::IsLightTheme() ? 0.86f : 0.68f);
        const ImVec2 statsMax = drawPill(info, origin.x + 10.0f * hs, origin.y + 8.0f * hs,
                                         GodotTheme::TextColor(), pillBg);
        const std::string hint = tr("scene2d.hud_hint");
        const ImVec2 hintSize = ImGui::CalcTextSize(hint.c_str());
        const float hintW = hintSize.x + 20.0f * hs;
        if (canvasEnd.x - 10.0f * hs - hintW > statsMax.x + 8.0f * hs) {
            drawPill(hint.c_str(), canvasEnd.x - 10.0f * hs - hintW, origin.y + 8.0f * hs,
                     GodotTheme::TextDimColor(), pillBg);
        }
        if (!editable) {
            const std::string locked = tr("scene.locked");
            const ImVec2 ls = ImGui::CalcTextSize(locked.c_str());
            const float lw = ls.x + 20.0f * hs;
            drawPill(locked.c_str(), origin.x + avail.x * 0.5f - lw * 0.5f,
                     origin.y + 8.0f * hs, GodotTheme::WarnColor(),
                     WithAlpha(GodotTheme::WarnColor(), 0.16f));
        }
    }
    drawList->PopClipRect();
    if (m_drag != DragMode::None) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
}

} // namespace ge::editor
