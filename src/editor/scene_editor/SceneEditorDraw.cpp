#include "editor/scene_editor/SceneEditor.h"

#include "components/Collider2D.h"
#include "components/SpriteComponent.h"
#include "editor/i18n/I18n.h"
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

    // Grid (adaptive spacing so lines never get denser than ~16 px).
    float step = 1.0f;
    while (step * zppu < 16.0f) step *= 2.0f;
    const ImU32 gridColor = ToU32(GodotTheme::SeparatorColor());
    const ImU32 axisXColor = ToU32(WithAlpha(GodotTheme::ErrorColor(), 0.55f));
    const ImU32 axisYColor = ToU32(WithAlpha(GodotTheme::SuccessColor(), 0.55f));
    const float firstX = std::floor(worldMin.x / step) * step;
    for (float x = firstX; x <= worldMax.x + step; x += step) {
        const Vec2 p0 = WorldToCanvas(Vec2{x, worldMin.y}, origin, avail);
        const Vec2 p1 = WorldToCanvas(Vec2{x, worldMax.y}, origin, avail);
        const ImU32 color = std::fabs(x) < 1e-4f ? axisYColor : gridColor;
        drawList->AddLine(ImVec2(p0.x, origin.y), ImVec2(p1.x, canvasEnd.y), color, 1.0f);
    }
    const float firstY = std::floor(worldMin.y / step) * step;
    for (float y = firstY; y <= worldMax.y + step; y += step) {
        const Vec2 p0 = WorldToCanvas(Vec2{worldMin.x, y}, origin, avail);
        const Vec2 p1 = WorldToCanvas(Vec2{worldMax.x, y}, origin, avail);
        const ImU32 color = std::fabs(y) < 1e-4f ? axisXColor : gridColor;
        drawList->AddLine(ImVec2(origin.x, p0.y), ImVec2(canvasEnd.x, p1.y), color, 1.0f);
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

    // Overlay info.
    char info[256];
    std::snprintf(info, sizeof(info), "%s  |  %s: %d  |  Zoom: %d%%",
                  scene != nullptr ? scene->Name().c_str() : "Scene",
                  tr("status.nodes").c_str(),
                  scene != nullptr ? static_cast<int>(scene->NodeCount()) : 0,
                  static_cast<int>(std::lround(m_zoom * 100.0f)));
    drawList->AddText(ImVec2(origin.x + 10.0f, origin.y + 8.0f),
                      ToU32(GodotTheme::TextDimColor()), info);
    if (!editable) {
        const std::string locked = tr("scene.locked");
        const ImVec2 textSize = ImGui::CalcTextSize(locked.c_str());
        drawList->AddText(ImVec2(origin.x + avail.x * 0.5f - textSize.x * 0.5f, origin.y + 10.0f),
                          ToU32(GodotTheme::WarnColor()), locked.c_str());
    }
    drawList->PopClipRect();
    if (m_drag != DragMode::None) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
}

} // namespace ge::editor
