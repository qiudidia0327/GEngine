#include "editor/panels/Panels.h"

#include "components/CameraComponent.h"
#include "components/LightComponent.h"
#include "components/MeshComponent.h"
#include "editor/i18n/I18n.h"
#include "editor/scene_editor/SceneEditor.h"
#include "editor/shell/EditorContext.h"
#include "editor/theme/GodotTheme.h"
#include "render/SceneRenderer.h"
#include "scene/Node.h"
#include "scene/Scene.h"
#include "scene/SceneModule.h"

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

} // namespace

void DrawScene3DViewport(EditorContext& ctx) {
    using ge::editor::tr;
    Scene* scene = nullptr;
    if (ctx.sceneModule != nullptr) scene = &ctx.sceneModule->GetScene();
    else if (ctx.sceneEditor != nullptr) scene = ctx.sceneEditor->GetScene();

    static Viewport3DState* state = new Viewport3DState();
    Viewport3DState& st = *state;
    if (ImGui::BeginChild("##scene3d_root", ImVec2(0.0f, 0.0f), false,
                          ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
        const ImVec2 origin = ImGui::GetCursorScreenPos();
        const ImVec2 avail = ImGui::GetContentRegionAvail();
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
        const int rw = std::clamp(static_cast<int>(availW), 64, 1920);
        const int rh = std::clamp(static_cast<int>(availH), 64, 1080);
        unsigned int tex = 0;
        RenderStats stats;
        if (st.ready && scene != nullptr) {
            tex = st.renderer.RenderToTexture(*scene, view, proj, rw, rh, !playCamera, &stats,
                                              playCamera ? &playClear : nullptr);
            if (tex != 0) {
                st.stats = stats;
                st.hasRendered = true;
            }
        }

        ImDrawList* dl = ImGui::GetWindowDrawList();
        if (tex != 0) {
            dl->AddImage((ImTextureID)(intptr_t)tex, origin, end,
                         ImVec2(0.0f, 1.0f), ImVec2(1.0f, 0.0f));
            // Subtle border.
            dl->AddRect(origin, end, IM_COL32(12, 16, 22, 200), 0.0f, 0, 1.0f);
        } else {
            dl->AddRectFilled(origin, end, IM_COL32(18, 22, 29, 255));
            const char* msg = st.ready ? tr("scene3d.empty").c_str()
                                       : "3D renderer unavailable (OpenGL 3.3 required)";
            const ImVec2 ts = ImGui::CalcTextSize(msg);
            dl->AddText(ImVec2(origin.x + (availW - ts.x) * 0.5f,
                               origin.y + (availH - ts.y) * 0.5f),
                        IM_COL32(150, 162, 178, 255), msg);
        }

        // Selected node marker projected to screen (edit mode only).
        if (tex != 0 && !playing && ctx.sceneEditor != nullptr &&
            ctx.sceneEditor->SelectedNode() != nullptr) {
            const Node* sel = ctx.sceneEditor->SelectedNode();
            const Vec3 wp = sel->WorldPosition();
            const Mat4 vp = proj * view;
            const Vec4 clip = vp * Vec4{wp.x, wp.y, wp.z, 1.0f};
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
                                IM_COL32(235, 242, 250, 255), sel->Name().c_str());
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

        // Overlay: stats and navigation hint (top-left).
        {
            const RenderStats& rs = st.hasRendered ? st.stats : stats;
            const float s = ctx.uiScale > 0.0f ? ctx.uiScale : 1.0f;
            const ImVec2 boxMin(origin.x + 8.0f * s, origin.y + 8.0f * s);
            char statsText[192];
            std::snprintf(statsText, sizeof(statsText), tr("scene3d.stats").c_str(),
                          rs.drawCalls, rs.triangles, rs.culled, rs.lights);
            const char* hintText = playing ? tr("scene3d.play_hint").c_str()
                                           : tr("scene3d.hint").c_str();
            const float boxW = std::max(ImGui::CalcTextSize(statsText).x,
                                        ImGui::CalcTextSize(hintText).x) +
                               16.0f * s;
            const ImVec2 boxMax(boxMin.x + boxW, boxMin.y + ImGui::GetFontSize() * 2.0f + 14.0f * s);
            dl->AddRectFilled(boxMin, boxMax, IM_COL32(12, 16, 22, 170), 6.0f * s);
            dl->AddText(ImVec2(boxMin.x + 8.0f * s, boxMin.y + 5.0f * s),
                        IM_COL32(200, 212, 226, 235), statsText);
            dl->AddText(ImVec2(boxMin.x + 8.0f * s, boxMin.y + 8.0f * s + ImGui::GetFontSize()),
                        IM_COL32(140, 154, 174, 235), hintText);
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
}

} // namespace ge::editor
