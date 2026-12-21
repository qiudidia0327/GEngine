#include "editor/panels/Panels.h"
#include "editor/lighting/LightingPanel.h"

#include "components/CameraComponent.h"
#include "components/LightComponent.h"
#include "components/MeshComponent.h"
#include "editor/i18n/I18n.h"
#include "editor/scene_editor/GizmoMath3D.h"
#include "editor/scene_editor/Scene3DPicking.h"
#include "editor/scene_editor/SceneEditor.h"
#include "editor/shell/EditorContext.h"
#include "editor/theme/GodotTheme.h"
#include "render/SceneRenderer.h"
#include "scene/Node.h"
#include "scene/Scene.h"
#include "scene/SceneModule.h"
#include "scene/Uid.h"

#include "imgui.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <string>

namespace ge::editor {

namespace {

struct Viewport3DState {
    SceneRenderer renderer;
    bool initTried = false;
    bool ready = false;
    Vec3 target{0.0f, 1.3f, -3.0f};
    float yawDeg = 28.0f;
    float pitchDeg = -18.0f;
    float distance = 12.0f;
    RenderStats stats;
    bool hasRendered = false;
    // ---- 3D gizmo drag state (move / rotate / scale share the same slot) ----
    int hoverAxis = -1; // 0=X 1=Y 2=Z while hovering a handle
    int dragAxis = -1;  // axis currently being dragged (-1 = idle)
    int dragKind = 0;   // 0 none, 1 move, 2 rotate, 3 scale
    Uid dragNodeUid;    // node being edited (by uid so undo/scene edits stay safe)
    Vec3 dragStartWorld{};
    Transform dragBefore{};
    Vec3 dragAccum{};
    // Rotate gizmo extras
    Vec3 dragOrigin{};
    Quat dragStartWorldRot{};
    float dragStartAngle = 0.0f;
};

bool SceneHasGeometry(const Scene* scene) {
    if (scene == nullptr || scene->Root() == nullptr) return false;
    bool found = false;
    std::function<void(const Node*)> visit = [&](const Node* n) {
        if (n == nullptr || found) return;
        if (n->GetComponent<MeshComponent>() != nullptr) {
            found = true;
            return;
        }
        for (const auto& child : n->Children()) visit(child.get());
    };
    visit(scene->Root());
    return found;
}

// Distance from point p to segment [a, b] in screen space.
float DistancePointSegment(const ImVec2& p, const ImVec2& a, const ImVec2& b) {
    const float abx = b.x - a.x;
    const float aby = b.y - a.y;
    const float len2 = abx * abx + aby * aby;
    if (len2 < 1e-6f) return std::hypot(p.x - a.x, p.y - a.y);
    float t = ((p.x - a.x) * abx + (p.y - a.y) * aby) / len2;
    t = std::clamp(t, 0.0f, 1.0f);
    const float cx = a.x + abx * t;
    const float cy = a.y + aby * t;
    return std::hypot(p.x - cx, p.y - cy);
}

Vec3 AxisVector(int axis) {
    if (axis == 0) return Vec3{1.0f, 0.0f, 0.0f};
    if (axis == 1) return Vec3{0.0f, 1.0f, 0.0f};
    return Vec3{0.0f, 0.0f, 1.0f};
}

Quat NodeWorldRotation(const Node* node) {
    if (node == nullptr) return Quat::Identity();
    const Quat local = node->LocalTransform().RotationQuat();
    const Node* parent = node->Parent();
    return parent != nullptr ? (NodeWorldRotation(parent) * local).Normalized() : local;
}

Ray3D MouseRay(const ImVec2& mousePos, const ImVec2& origin, float availW, float availH,
               const Mat4& viewProj) {
    const float ndcX = ((mousePos.x - origin.x) / availW) * 2.0f - 1.0f;
    const float ndcY = 1.0f - ((mousePos.y - origin.y) / availH) * 2.0f;
    return ScreenPointToRay(ndcX, ndcY, viewProj);
}

// Angle (radians) of the mouse ray hit on the rotation ring plane (normal = axis).
bool RingAngleAtMouse(int axis, const Vec3& center, const Ray3D& ray, float& outAngle) {
    const Vec3 n = AxisVector(axis);
    const float denom = ray.direction.Dot(n);
    if (std::fabs(denom) < 1e-5f) return false;
    const float t = (center - ray.origin).Dot(n) / denom;
    if (t <= 0.0f) return false;
    const Vec3 p = ray.origin + ray.direction * t;
    Vec3 u, v;
    RingBasis(axis, u, v);
    const Vec3 d = p - center;
    outAngle = std::atan2(d.Dot(v), d.Dot(u));
    return true;
}

} // namespace

void DrawScene3DViewport(EditorContext& ctx) {
    using ge::editor::tr;
    Scene* scene = nullptr;
    if (ctx.sceneModule != nullptr) scene = &ctx.sceneModule->GetScene();
    else if (ctx.sceneEditor != nullptr) scene = ctx.sceneEditor->GetScene();

    static Viewport3DState state; // function-local static: no heap allocation, released at exit
    Viewport3DState& st = state;
    // Viewport rect captured inside the child; the lighting overlay is drawn after
    // EndChild() so its floating windows are top-level ImGui windows (WS0/WS2 visible).
    ImVec2 vpOrigin{};
    ImVec2 vpAvail{};
    bool vpChildActive = false;
    if (ImGui::BeginChild("##scene3d_root", ImVec2(0.0f, 0.0f), false,
                          ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
        const ImVec2 origin = ImGui::GetCursorScreenPos();
        const ImVec2 avail = ImGui::GetContentRegionAvail();
        vpOrigin = origin;
        vpAvail = avail;
        vpChildActive = true;
        const ImVec2 end(origin.x + std::max(32.0f, avail.x), origin.y + std::max(32.0f, avail.y));
        const float availW = std::max(32.0f, avail.x);
        const float availH = std::max(32.0f, avail.y);
        ImGui::InvisibleButton("##scene3d_input", ImVec2(availW, availH),
                               ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight |
                                   ImGuiButtonFlags_MouseButtonMiddle);
        const bool hovered = ImGui::IsItemHovered();
        const bool active = ImGui::IsItemActive();
        const ImGuiIO& io = ImGui::GetIO();

        if (!st.initTried) {
            st.initTried = true;
            st.ready = st.renderer.Initialize();
        }
        const bool playing = ctx.playState != PlayState::Stopped;

        // Camera navigation: right / Alt+left orbit, middle / Shift+right pan, wheel zoom.
        if (!playing && hovered && io.MouseWheel != 0.0f) {
            st.distance = std::clamp(st.distance * std::pow(0.88f, io.MouseWheel), 1.5f, 80.0f);
        }
        const bool orbiting = !playing && (hovered || active) &&
                              (ImGui::IsMouseDragging(ImGuiMouseButton_Right, 0.0f) ||
                               (io.KeyAlt && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0.0f)));
        if (orbiting && !io.KeyShift) {
            st.yawDeg += io.MouseDelta.x * 0.35f;
            st.pitchDeg = std::clamp(st.pitchDeg + io.MouseDelta.y * 0.30f, -85.0f, 85.0f);
        }
        const bool panning = !playing && (hovered || active) &&
                             (ImGui::IsMouseDragging(ImGuiMouseButton_Middle, 0.0f) ||
                              (io.KeyShift && ImGui::IsMouseDragging(ImGuiMouseButton_Right, 0.0f)));
        if (panning) {
            const Mat4 view = SceneRenderer::BuildOrbitView(st.target, st.yawDeg, st.pitchDeg,
                                                            st.distance);
            const Vec3 forward = view.TransformDirection(Vec3{0.0f, 0.0f, -1.0f});
            const Vec3 right = forward.Cross(Vec3{0.0f, 1.0f, 0.0f}).Normalized();
            const Vec3 up = right.Cross(forward).Normalized();
            const float k = st.distance * 0.0016f;
            st.target -= right * (io.MouseDelta.x * k);
            st.target += up * (io.MouseDelta.y * k);
        }
        if (!playing && hovered && ImGui::IsKeyPressed(ImGuiKey_Home, false)) {
            st.target = Vec3{0.0f, 1.3f, -3.0f};
            st.yawDeg = 28.0f;
            st.pitchDeg = -18.0f;
            st.distance = 12.0f;
        }
        if (!playing && hovered && ImGui::IsKeyPressed(ImGuiKey_F, false) &&
            ctx.sceneEditor != nullptr && ctx.sceneEditor->SelectedNode() != nullptr) {
            st.target = ctx.sceneEditor->SelectedNode()->WorldPosition();
        }

        const float aspect = availW / availH;
        Mat4 view = SceneRenderer::BuildOrbitView(st.target, st.yawDeg, st.pitchDeg, st.distance);
        Mat4 proj = SceneRenderer::BuildPerspective(55.0f, aspect, 0.1f, 300.0f);
        Vec4 playClear{0.035f, 0.05f, 0.08f, 1.0f};
        bool playCamera = false;
        if (playing && scene != nullptr) {
            playCamera = SceneRenderer::ComputeSceneCamera(*scene, aspect, view, proj, playClear);
        }

        // ---- world -> screen projection (for picking + gizmo overlay) ----
        const Mat4 viewProj = proj * view;
        auto worldToScreen = [&](const Vec3& w, ImVec2& out) -> bool {
            const Vec4 clip = viewProj * Vec4{w.x, w.y, w.z, 1.0f};
            if (clip.w <= 0.0001f) return false;
            out.x = origin.x + (clip.x / clip.w * 0.5f + 0.5f) * availW;
            out.y = origin.y + (1.0f - (clip.y / clip.w * 0.5f + 0.5f)) * availH;
            return true;
        };

        // ---- 3D picking + gizmo interaction (edit mode only; 0=select 1=move 2=rotate 3=scale) ----
        const int gizmoMode = ctx.gizmoMode;
        const bool canEdit = !playing && ctx.sceneEditor != nullptr && scene != nullptr &&
                             ctx.sceneEditor->IsEditable() && !io.KeyAlt && !io.KeyShift;
        bool gizmoConsumedClick = false;
        Node* sel = ctx.sceneEditor != nullptr ? ctx.sceneEditor->SelectedNode() : nullptr;
        if (sel != nullptr && sel->GetScene() != scene) sel = nullptr;

        // Screen-space handle data, also reused by the overlay pass below.
        constexpr int kRingSegments = 48;
        ImVec2 handleOrigin2d{};
        bool handleOriginOk = false;
        ImVec2 axisEnd2d[3]{};
        bool axisVisible[3] = {false, false, false};
        float pxPerUnit[3] = {0.0f, 0.0f, 0.0f};
        ImVec2 ringPts[3][kRingSegments + 1]{};
        bool ringOk[3] = {false, false, false};
        float gizmoAxisLen = 1.0f;

        if (canEdit && sel != nullptr) {
            const Vec3 gizmoOrigin = sel->WorldPosition();
            gizmoAxisLen = std::max(0.5f, st.distance * 0.11f);
            const Quat selWorldRot = NodeWorldRotation(sel);
            handleOriginOk = worldToScreen(gizmoOrigin, handleOrigin2d);
            if (handleOriginOk && gizmoMode >= 1 && gizmoMode <= 3) {
                if (gizmoMode == 2) {
                    const float ringR = gizmoAxisLen * 0.9f;
                    for (int a = 0; a < 3; ++a) {
                        Vec3 u, v;
                        RingBasis(a, u, v);
                        bool allOk = true;
                        for (int s = 0; s <= kRingSegments; ++s) {
                            const float ang = (6.2831853f * static_cast<float>(s)) / kRingSegments;
                            const Vec3 wp = gizmoOrigin +
                                            (u * std::cos(ang) + v * std::sin(ang)) * ringR;
                            if (!worldToScreen(wp, ringPts[a][s])) {
                                allOk = false;
                                break;
                            }
                        }
                        ringOk[a] = allOk;
                    }
                } else {
                    for (int a = 0; a < 3; ++a) {
                        // Scale handles follow the node's local axes; move handles use world axes.
                        const Vec3 dir = gizmoMode == 3 ? selWorldRot.Rotate(AxisVector(a))
                                                        : AxisVector(a);
                        ImVec2 e2d;
                        if (!worldToScreen(gizmoOrigin + dir * gizmoAxisLen, e2d)) continue;
                        axisEnd2d[a] = e2d;
                        axisVisible[a] = true;
                        pxPerUnit[a] =
                            std::hypot(e2d.x - handleOrigin2d.x, e2d.y - handleOrigin2d.y) /
                            gizmoAxisLen;
                    }
                }
                // Hover test (nearest handle within threshold).
                st.hoverAxis = -1;
                if (hovered && st.dragAxis < 0) {
                    float best = gizmoMode == 2 ? 9.0f : 10.0f;
                    if (gizmoMode == 2) {
                        for (int a = 0; a < 3; ++a) {
                            if (!ringOk[a]) continue;
                            for (int s = 0; s < kRingSegments; ++s) {
                                const float d = DistancePointSegment(io.MousePos, ringPts[a][s],
                                                                     ringPts[a][s + 1]);
                                if (d < best) {
                                    best = d;
                                    st.hoverAxis = a;
                                }
                            }
                        }
                    } else {
                        for (int a = 0; a < 3; ++a) {
                            if (!axisVisible[a]) continue;
                            const float d = DistancePointSegment(io.MousePos, handleOrigin2d,
                                                                 axisEnd2d[a]);
                            if (d < best) {
                                best = d;
                                st.hoverAxis = a;
                            }
                        }
                    }
                }
                if (st.hoverAxis >= 0 && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                    bool started = true;
                    if (gizmoMode == 2) {
                        const Ray3D ray = MouseRay(io.MousePos, origin, availW, availH, viewProj);
                        started = RingAngleAtMouse(st.hoverAxis, gizmoOrigin, ray,
                                                   st.dragStartAngle);
                    }
                    if (started) {
                        st.dragAxis = st.hoverAxis;
                        st.dragKind = gizmoMode;
                        st.dragNodeUid = sel->Id();
                        st.dragStartWorld = gizmoOrigin;
                        st.dragBefore = sel->LocalTransform();
                        st.dragAccum = Vec3{};
                        st.dragOrigin = gizmoOrigin;
                        st.dragStartWorldRot = selWorldRot;
                        gizmoConsumedClick = true;
                    }
                }
                // Active drag (move / rotate / scale share dragNodeUid + dragBefore for undo).
                if (st.dragAxis >= 0) {
                    Node* dragNode = scene->FindNodeByUid(st.dragNodeUid);
                    if (dragNode == nullptr || !ctx.sceneEditor->IsEditable()) {
                        st.dragAxis = -1;
                        st.dragKind = 0;
                    } else if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
                        Transform restore = st.dragBefore;
                        dragNode->SetLocalTransform(restore);
                        st.dragAxis = -1;
                        st.dragKind = 0;
                    } else {
                        const int a = st.dragAxis;
                        const int kind = st.dragKind;
                        if (kind == 1) {
                            // Translate along the world axis: project mouse delta onto the screen axis.
                            if (pxPerUnit[a] > 0.01f) {
                                const ImVec2 d2(axisEnd2d[a].x - handleOrigin2d.x,
                                                axisEnd2d[a].y - handleOrigin2d.y);
                                const float len = std::hypot(d2.x, d2.y);
                                if (len > 0.001f) {
                                    const float along =
                                        (io.MouseDelta.x * d2.x + io.MouseDelta.y * d2.y) / len;
                                    float& acc = a == 0 ? st.dragAccum.x
                                                        : (a == 1 ? st.dragAccum.y : st.dragAccum.z);
                                    acc += along / pxPerUnit[a];
                                }
                                const Vec3 newWorld = st.dragStartWorld + st.dragAccum;
                                Vec3 local = newWorld;
                                if (dragNode->Parent() != nullptr) {
                                    local = dragNode->Parent()
                                                ->WorldMatrix()
                                                .Inverse()
                                                .TransformPoint(newWorld);
                                }
                                Transform t = dragNode->LocalTransform();
                                t.position = local;
                                dragNode->SetLocalTransform(t);
                            }
                        } else if (kind == 3) {
                            // Scale one local axis: 1 world unit of drag == 1 gizmo length of growth.
                            if (pxPerUnit[a] > 0.01f) {
                                const ImVec2 d2(axisEnd2d[a].x - handleOrigin2d.x,
                                                axisEnd2d[a].y - handleOrigin2d.y);
                                const float len = std::hypot(d2.x, d2.y);
                                if (len > 0.001f) {
                                    const float along =
                                        (io.MouseDelta.x * d2.x + io.MouseDelta.y * d2.y) / len;
                                    float& acc = a == 0 ? st.dragAccum.x
                                                        : (a == 1 ? st.dragAccum.y : st.dragAccum.z);
                                    acc += along / pxPerUnit[a];
                                }
                            }
                            const float acc = a == 0 ? st.dragAccum.x
                                                     : (a == 1 ? st.dragAccum.y : st.dragAccum.z);
                            const float beforeScale = a == 0 ? st.dragBefore.scale.x
                                                             : (a == 1 ? st.dragBefore.scale.y
                                                                       : st.dragBefore.scale.z);
                            const float factor =
                                std::clamp(1.0f + acc / std::max(0.1f, gizmoAxisLen), 0.05f, 50.0f);
                            Transform t = dragNode->LocalTransform();
                            t.scale = st.dragBefore.scale;
                            if (a == 0) t.scale.x = beforeScale * factor;
                            else if (a == 1) t.scale.y = beforeScale * factor;
                            else t.scale.z = beforeScale * factor;
                            dragNode->SetLocalTransform(t);
                        } else if (kind == 2) {
                            // Rotate around a world axis: intersect mouse ray with the ring plane.
                            const Ray3D ray =
                                MouseRay(io.MousePos, origin, availW, availH, viewProj);
                            float nowAngle = 0.0f;
                            if (RingAngleAtMouse(a, st.dragOrigin, ray, nowAngle)) {
                                const float delta = WrapAnglePi(nowAngle - st.dragStartAngle);
                                const Quat rot = Quat::FromAxisAngle(AxisVector(a), delta);
                                const Quat newWorld = (rot * st.dragStartWorldRot).Normalized();
                                Quat parentWorld = Quat::Identity();
                                if (dragNode->Parent() != nullptr) {
                                    parentWorld = NodeWorldRotation(dragNode->Parent());
                                }
                                const Quat newLocal =
                                    (parentWorld.Inverse() * newWorld).Normalized();
                                Transform t = dragNode->LocalTransform();
                                t.position = st.dragBefore.position;
                                t.scale = st.dragBefore.scale;
                                t.rotationEuler = QuatToEulerDegYXZ(newLocal);
                                dragNode->SetLocalTransform(t);
                            }
                        }
                        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
                            std::vector<Node*> nodes{dragNode};
                            std::vector<Transform> before{st.dragBefore};
                            const char* label = kind == 2 ? "Rotate (3D)"
                                                          : (kind == 3 ? "Scale (3D)" : "Move (3D)");
                            ctx.sceneEditor->CommitTransforms(nodes, before, label);
                            st.dragAxis = -1;
                            st.dragKind = 0;
                        }
                    }
                    if (st.dragAxis >= 0) st.hoverAxis = st.dragAxis;
                }
            } else if (st.dragAxis < 0) {
                st.hoverAxis = -1;
            }
        } else if (st.dragAxis < 0) {
            st.hoverAxis = -1;
        }

        // Click in empty space / on a mesh: pick the nearest node, or clear the selection.
        if (canEdit && !gizmoConsumedClick && hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left) &&
            !ImGui::IsMouseDragging(ImGuiMouseButton_Left, 2.0f)) {
            const float ndcX = ((io.MousePos.x - origin.x) / availW) * 2.0f - 1.0f;
            const float ndcY = 1.0f - ((io.MousePos.y - origin.y) / availH) * 2.0f;
            const Ray3D ray = ScreenPointToRay(ndcX, ndcY, viewProj);
            Node* hit = PickNode3D(*scene, ray);
            if (hit != nullptr) {
                ctx.sceneEditor->SelectSingle(hit);
            } else {
                ctx.sceneEditor->ClearSelection();
            }
        }

        const int rw = std::clamp(static_cast<int>(availW), 64, 1920);
        const int rh = std::clamp(static_cast<int>(availH), 64, 1080);
        // GL returns a texture name (vertically flipped FBO) and Vulkan an ImGui texture handle
        // (upright image) - both fit into ImTextureID via intptr_t/uintptr_t.
        unsigned long long tex = 0;
        RenderStats stats;
        if (st.ready && scene != nullptr) {
            tex = st.renderer.RenderToTexture(*scene, view, proj, rw, rh, !playCamera, &stats,
                                              playCamera ? &playClear : nullptr);
            if (tex != 0) {
                st.stats = stats;
                st.hasRendered = true;
            }
        }

        // Accept drops of .geprefab / .gescene from the file manager: instantiate and drop
        // onto the ground plane (y = 0) under the cursor.
        if (!playing && ctx.sceneEditor != nullptr && ctx.sceneEditor->IsEditable()) {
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
                        const float ndcX = ((io.MousePos.x - origin.x) / availW) * 2.0f - 1.0f;
                        const float ndcY = 1.0f - ((io.MousePos.y - origin.y) / availH) * 2.0f;
                        const Ray3D ray = ScreenPointToRay(ndcX, ndcY, viewProj);
                        Vec3 hit{st.target.x, 0.0f, st.target.z};
                        if (std::fabs(ray.direction.y) > 1e-4f) {
                            const float t = -ray.origin.y / ray.direction.y;
                            if (t > 0.0f) hit = ray.origin + ray.direction * t;
                        }
                        if (Node* created =
                                InstantiateDroppedAsset(ctx, rel, nullptr, false, Vec2{})) {
                            Transform tr = created->LocalTransform();
                            tr.position = hit;
                            ctx.sceneEditor->SetNodeTransform(created, tr, "Place Dropped Node");
                        }
                    }
                }
                ImGui::EndDragDropTarget();
            }
        }

        ImDrawList* dl = ImGui::GetWindowDrawList();
        if (tex != 0) {
            if (st.renderer.UsingVulkan()) {
                dl->AddImage((ImTextureID)(uintptr_t)tex, origin, end, ImVec2(0.0f, 0.0f),
                             ImVec2(1.0f, 1.0f));
            } else {
                dl->AddImage((ImTextureID)(uintptr_t)tex, origin, end, ImVec2(0.0f, 1.0f),
                             ImVec2(1.0f, 0.0f));
            }
            // Subtle border.
            dl->AddRect(origin, end, IM_COL32(12, 16, 22, 200), 0.0f, 0, 1.0f);
        } else {
            dl->AddRectFilled(origin, end, IM_COL32(18, 22, 29, 255));
            const char* msg = st.ready ? tr("scene3d.empty").c_str()
                                       : "3D renderer unavailable (OpenGL 3.3 or Vulkan required)";
            const ImVec2 ts = ImGui::CalcTextSize(msg);
            dl->AddText(ImVec2(origin.x + (availW - ts.x) * 0.5f,
                               origin.y + (availH - ts.y) * 0.5f),
                        IM_COL32(150, 162, 178, 255), msg);
        }

        // ---- gizmo overlay (move arrows / rotate rings / scale cubes) ----
        if (tex != 0 && !playing && sel != nullptr && ctx.sceneEditor->IsEditable() &&
            gizmoMode >= 1 && gizmoMode <= 3 && handleOriginOk) {
            static const ImU32 kAxisColors[3] = {IM_COL32(236, 92, 92, 255),
                                                 IM_COL32(104, 206, 122, 255),
                                                 IM_COL32(88, 162, 238, 255)};
            static const ImU32 kAxisHot[3] = {IM_COL32(255, 170, 120, 255),
                                              IM_COL32(180, 255, 170, 255),
                                              IM_COL32(160, 215, 255, 255)};
            static const char* kAxisLabels[3] = {"X", "Y", "Z"};
            const ImVec2 sp = handleOrigin2d;
            if (gizmoMode == 2) {
                for (int a = 0; a < 3; ++a) {
                    if (!ringOk[a]) continue;
                    const bool hot = st.hoverAxis == a || st.dragAxis == a;
                    const ImU32 color = hot ? kAxisHot[a] : kAxisColors[a];
                    dl->AddPolyline(ringPts[a], kRingSegments + 1, color, 0, hot ? 3.5f : 2.2f);
                }
                dl->AddCircleFilled(sp, 4.0f, IM_COL32(240, 244, 250, 255));
            } else {
                for (int a = 0; a < 3; ++a) {
                    if (!axisVisible[a]) continue;
                    const bool hot = st.hoverAxis == a || st.dragAxis == a;
                    const ImU32 color = hot ? kAxisHot[a] : kAxisColors[a];
                    const float thick = hot ? 3.5f : 2.5f;
                    const ImVec2 tip = axisEnd2d[a];
                    dl->AddLine(sp, tip, color, thick);
                    if (gizmoMode == 3) {
                        const float hs = hot ? 6.5f : 5.0f;
                        dl->AddRectFilled(ImVec2(tip.x - hs, tip.y - hs),
                                          ImVec2(tip.x + hs, tip.y + hs), color, 1.5f);
                    } else {
                        dl->AddCircleFilled(tip, hot ? 7.0f : 5.5f, color);
                    }
                    dl->AddText(ImVec2(tip.x + 7.0f, tip.y - 8.0f), color, kAxisLabels[a]);
                }
                dl->AddCircleFilled(sp, 4.0f, IM_COL32(240, 244, 250, 255));
            }
        }

        // Selected node marker projected to screen (edit mode only).
        if (tex != 0 && !playing && ctx.sceneEditor != nullptr &&
            ctx.sceneEditor->SelectedNode() != nullptr) {
            const Node* selNode = ctx.sceneEditor->SelectedNode();
            const Vec3 wp = selNode->WorldPosition();
            const Vec4 clip = viewProj * Vec4{wp.x, wp.y, wp.z, 1.0f};
            if (clip.w > 0.001f) {
                const float ndcX = clip.x / clip.w;
                const float ndcY = clip.y / clip.w;
                if (ndcX >= -1.0f && ndcX <= 1.0f && ndcY >= -1.0f && ndcY <= 1.0f) {
                    const ImVec2 sp(origin.x + (ndcX * 0.5f + 0.5f) * availW,
                                    origin.y + (1.0f - (ndcY * 0.5f + 0.5f)) * availH);
                    dl->AddCircle(sp, 12.0f, IM_COL32(94, 151, 214, 240), 0, 2.0f);
                    dl->AddLine(ImVec2(sp.x - 17, sp.y), ImVec2(sp.x + 17, sp.y),
                                IM_COL32(94, 151, 214, 180), 1.5f);
                    dl->AddLine(ImVec2(sp.x, sp.y - 17), ImVec2(sp.x, sp.y + 17),
                                IM_COL32(94, 151, 214, 180), 1.5f);
                    dl->AddText(ImVec2(sp.x + 15, sp.y - 8),
                                IM_COL32(235, 242, 250, 255), selNode->Name().c_str());
                }
            }
        }

        // Lightweight axis gizmo (bottom-right).
        {
            const float giz = 28.0f;
            const ImVec2 gc(end.x - 46.0f, end.y - 46.0f);
            dl->AddCircleFilled(gc, giz + 8.0f, IM_COL32(12, 16, 22, 150));
            auto axis = [&](const Vec3& world, ImU32 color, const char* label) {
                const Vec3 dir = view.TransformDirection(world);
                const ImVec2 to(gc.x + dir.x * giz, gc.y - dir.y * giz);
                dl->AddLine(gc, to, color, 2.0f);
                dl->AddText(ImVec2(to.x + 2.0f, to.y - 7.0f), color, label);
            };
            axis(Vec3{1, 0, 0}, IM_COL32(232, 96, 96, 255), "X");
            axis(Vec3{0, 1, 0}, IM_COL32(104, 198, 122, 255), "Y");
            axis(Vec3{0, 0, 1}, IM_COL32(86, 160, 230, 255), "Z");
        }

        // Overlay: stats and navigation hint as capsule pills (matches the 2D viewport HUD).
        {
            const RenderStats& rs = st.hasRendered ? st.stats : stats;
            const float s = ctx.uiScale > 0.0f ? ctx.uiScale : 1.0f;
            auto toU32 = [](const ImVec4& c, float a) -> ImU32 {
                auto ch = [](float v) -> unsigned {
                    if (v < 0.0f) v = 0.0f;
                    if (v > 1.0f) v = 1.0f;
                    return static_cast<unsigned>(v * 255.0f + 0.5f);
                };
                return IM_COL32(ch(c.x), ch(c.y), ch(c.z), ch(a));
            };
            const ImVec4 bg = theme::GodotTheme::PanelAltColor();
            const ImVec4 border = theme::GodotTheme::BorderColor();
            const ImU32 bgU = toU32(bg, theme::GodotTheme::IsLightTheme() ? 0.88f : 0.82f);
            const ImU32 borderU = toU32(border, 0.85f);
            auto drawPill = [&](const char* text, float x, float y, ImU32 fg) -> ImVec2 {
                const ImVec2 ts = ImGui::CalcTextSize(text);
                const float padX = 10.0f * s;
                const float padY = 5.0f * s;
                const ImVec2 pmin(x, y);
                const ImVec2 pmax(x + ts.x + padX * 2.0f, y + ts.y + padY * 2.0f);
                const float round = (pmax.y - pmin.y) * 0.5f;
                dl->AddRectFilled(pmin, pmax, bgU, round);
                dl->AddRect(pmin, pmax, borderU, round, 0, 1.0f);
                dl->AddText(ImVec2(pmin.x + padX, pmin.y + padY), fg, text);
                return pmax;
            };
            char statsText[192];
            std::snprintf(statsText, sizeof(statsText), tr("scene3d.stats").c_str(),
                          rs.drawCalls, rs.triangles, rs.culled, rs.lights);
            const char* hintText = playing ? tr("scene3d.play_hint").c_str()
                                           : tr("scene3d.hint").c_str();
            const ImVec2 statsMax = drawPill(statsText, origin.x + 10.0f * s, origin.y + 8.0f * s,
                                             toU32(theme::GodotTheme::TextColor(), 0.95f));
            drawPill(hintText, origin.x + 10.0f * s, statsMax.y + 5.0f * s,
                     toU32(theme::GodotTheme::TextDimColor(), 0.95f));
        }

        // Empty scene hint (when no geometry but renderer works).
        if (tex != 0 && !playing && (scene == nullptr || !SceneHasGeometry(scene))) {
            const char* msg = tr("scene3d.empty").c_str();
            const ImVec2 ts = ImGui::CalcTextSize(msg);
            const ImVec2 boxMin(origin.x + (availW - ts.x) * 0.5f - 18.0f,
                                origin.y + (availH - ts.y) * 0.5f - 12.0f);
            const ImVec2 boxMax(boxMin.x + ts.x + 36.0f, boxMin.y + ts.y + 24.0f);
            dl->AddRectFilled(boxMin, boxMax, IM_COL32(20, 26, 35, 210), 8.0f);
            dl->AddText(ImVec2(boxMin.x + 18.0f, boxMin.y + 12.0f), IM_COL32(180, 192, 208, 255),
                        msg);
        }

    }
    ImGui::EndChild();

    // GEngine 4.1 lighting overlay: toggle button + default-open panel (visible in
    // Workspace 0 Scene and Workspace 2 3D viewport). Drawn after EndChild so the
    // floating panel is a normal top-level ImGui window.
    if (vpChildActive) DrawLightingOverlay(ctx, vpOrigin, vpAvail);
}

} // namespace ge::editor