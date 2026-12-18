#include "editor/panels/Panels.h"

#include "core/Version.h"
#include "components/AudioSourceComponent.h"
#include "components/CameraComponent.h"
#include "components/Collider2D.h"
#include "components/ComponentRegistry.h"
#include "components/MaterialComponent.h"
#include "components/MeshComponent.h"
#include "components/RigidBody2DComponent.h"
#include "components/SpriteComponent.h"
#include "editor/i18n/I18n.h"
#include "editor/ai_panel/AiPanel.h"
#include "editor/code_editor/CodeEditorBuffer.h"
#include "editor/scene_editor/SceneEditor.h"
#include "editor/theme/GodotTheme.h"
#include "platform/Desktop.h"
#include "platform/FileSystem.h"
#include "platform/Paths.h"
#include "resource/ResourceManager.h"
#include "scene/Node.h"
#include "scene/ProjectTemplate.h"
#include "scene/Scene.h"
#include "scene/SceneModule.h"

#include "imgui.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace ge::editor {

namespace {
using namespace ge::editor::theme;

struct SceneTreeUiState {
    Uid renameUid;
    char renameBuf[128] = "";
    bool requestRenamePopup = false;
};

SceneTreeUiState& TreeUi() {
    static SceneTreeUiState state;
    return state;
}

// Lists project asset files under <root>/assets only (never scans .git/.toolchain/build dirs,
// and avoids per-file std::filesystem::relative calls). Returns project-relative paths.
std::vector<std::string> ListProjectAssetFiles(const std::string& projectRoot,
                                               const std::vector<std::string>& extensions) {
    std::vector<std::string> files;
    const std::string base = fs::Normalize(fs::Absolute(projectRoot));
    const std::string assetsDir = fs::JoinPath(base, "assets");
    if (!fs::IsDirectory(assetsDir)) return files;
    for (const auto& file : fs::ListDirectory(assetsDir, true)) {
        const std::string abs = fs::Normalize(fs::Absolute(file));
        if (abs.size() <= base.size() + 1) continue;
        const std::string rel = abs.substr(base.size() + 1);
        const std::string ext = fs::Extension(rel);
        for (const auto& allowed : extensions) {
            if (ext == allowed) {
                files.push_back(rel);
                break;
            }
        }
    }
    std::sort(files.begin(), files.end());
    return files;
}

std::vector<std::string> ListProjectPrefabs() {
    return ListProjectAssetFiles(paths::ProjectRoot(), {".geprefab"});
}

void DrawInstantiatePrefabItems(EditorContext& ctx, Node* parent) {
    if (ctx.sceneEditor == nullptr) return;
    const std::vector<std::string> prefabs = ListProjectPrefabs();
    if (prefabs.empty()) {
        ImGui::MenuItem("(no .geprefab files)", nullptr, false, false);
        return;
    }
    for (const std::string& rel : prefabs) {
        if (ImGui::MenuItem(rel.c_str())) ctx.sceneEditor->InstantiatePrefab(rel, parent);
    }
}

void DrawNodeTreeRecursive(EditorContext& ctx, Node* node, bool isRoot) {
    SceneEditor* editor = ctx.sceneEditor;
    ImGui::PushID(node);
    ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth |
                               ImGuiTreeNodeFlags_DefaultOpen;
    const bool selected = editor != nullptr ? editor->IsSelected(node) : (ctx.selectedNode == node);
    if (selected) flags |= ImGuiTreeNodeFlags_Selected;
    const bool leaf = node->ChildCount() == 0;
    if (leaf) flags |= ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen;

    const std::string label = (node->IsActiveSelf() ? "" : "(off) ") + node->Name();
    const bool opened = ImGui::TreeNodeEx(label.c_str(), flags);
    if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen()) {
        if (editor != nullptr) editor->SelectSingle(node);
        else ctx.selectedNode = node;
    }
    if (!isRoot && ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) &&
        editor != nullptr && editor->IsEditable()) {
        TreeUi().renameUid = node->Id();
        std::snprintf(TreeUi().renameBuf, sizeof(TreeUi().renameBuf), "%s", node->Name().c_str());
        TreeUi().requestRenamePopup = true;
    }
    // Drag-and-drop reparenting (drop on a node makes it the new parent).
    if (!isRoot && editor != nullptr && editor->IsEditable()) {
        if (ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceNoDisableHover)) {
            Node* payload = node;
            ImGui::SetDragDropPayload("GE_SCENE_NODE", &payload, sizeof(payload));
            ImGui::Text("%s %s", tr("scene.rename").c_str(), node->Name().c_str());
            ImGui::EndDragDropSource();
        }
    }
    if (ImGui::BeginDragDropTarget()) {
        if (editor != nullptr && editor->IsEditable()) {
            if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("GE_SCENE_NODE")) {
                Node* dragged = nullptr;
                std::memcpy(&dragged, payload->Data, sizeof(dragged));
                if (dragged != nullptr && dragged != node) editor->ReparentNode(dragged, node);
            }
        }
        ImGui::EndDragDropTarget();
    }
    // Context menu.
    if (ImGui::BeginPopupContextItem("##node_context")) {
        if (editor != nullptr && editor->IsEditable()) {
            if (ImGui::MenuItem(tr("scene.add_child").c_str())) editor->AddNode("", node);
            if (ImGui::BeginMenu(tr("scene.instantiate_prefab").c_str())) {
                DrawInstantiatePrefabItems(ctx, node);
                ImGui::EndMenu();
            }
            if (SceneEditor::IsPrefabInstance(node)) {
                ImGui::Separator();
                ImGui::TextDisabled("%s: %s", tr("inspector.prefab").c_str(),
                                    node->PrefabPath().c_str());
                if (ImGui::MenuItem(tr("scene.sync_prefab").c_str())) editor->SyncPrefabInstance(node);
                if (ImGui::MenuItem(tr("scene.disconnect_prefab").c_str())) {
                    editor->DisconnectPrefabInstance(node);
                }
            }
            ImGui::Separator();
            if (ImGui::MenuItem(tr("scene.rename").c_str(), "F2")) {
                TreeUi().renameUid = node->Id();
                std::snprintf(TreeUi().renameBuf, sizeof(TreeUi().renameBuf), "%s",
                              node->Name().c_str());
                TreeUi().requestRenamePopup = true;
            }
            if (!isRoot && ImGui::MenuItem(tr("scene.delete_node").c_str(), "Del")) {
                editor->RemoveNode(node);
            }
        } else {
            ImGui::MenuItem(tr("scene.locked").c_str(), nullptr, false, false);
        }
        ImGui::EndPopup();
    }
    if (opened && !leaf) {
        for (const auto& child : node->Children()) {
            if (child) DrawNodeTreeRecursive(ctx, child.get(), false);
        }
        ImGui::TreePop();
    }
    ImGui::PopID();
}

bool DragVec3Row(const char* label, Vec3& value, float speed) {
    float v[3] = {value.x, value.y, value.z};
    if (!ImGui::DragFloat3(label, v, speed, 0.0f, 0.0f, "%.3f")) return false;
    value = Vec3{v[0], v[1], v[2]};
    return true;
}

// Inspector editor for one component: fields are edited live and the change is recorded as one
// undoable ApplyComponentJson command when the widget interaction ends.
void DrawComponentEditor(EditorContext& ctx, Node* node, Component* component) {
    SceneEditor* editor = ctx.sceneEditor;
    ComponentRegistry& registry = ComponentRegistry::Get();
    static bool s_editing = false;
    static nlohmann::json s_before;
    static Component* s_lastComponent = nullptr;
    if (s_lastComponent != component) {
        s_lastComponent = component;
        s_editing = false;
    }
    auto beginDrag = [&]() {
        if (!s_editing) s_before = registry.ToJson(*component);
    };
    auto endDrag = [&](const char* desc) {
        if (!ImGui::IsItemDeactivatedAfterEdit()) return;
        s_editing = false;
        const nlohmann::json after = registry.ToJson(*component);
        if (after != s_before && editor != nullptr) {
            editor->ApplyComponentJson(node, component, s_before, after, desc);
        }
    };
    auto dragFloat = [&](const char* label, float& value, float speed, const char* desc) {
        beginDrag();
        if (ImGui::DragFloat(label, &value, speed, 0.0f, 0.0f, "%.3f")) s_editing = true;
        endDrag(desc);
    };
    auto dragVec2 = [&](const char* label, Vec2& value, float speed, const char* desc) {
        float v[2] = {value.x, value.y};
        beginDrag();
        if (ImGui::DragFloat2(label, v, speed, 0.0f, 0.0f, "%.3f")) {
            value = Vec2{v[0], v[1]};
            s_editing = true;
        }
        endDrag(desc);
    };
    auto color4 = [&](const char* label, Vec4& value, const char* desc) {
        float v[4] = {value.x, value.y, value.z, value.w};
        beginDrag();
        if (ImGui::ColorEdit4(label, v)) {
            value = Vec4{v[0], v[1], v[2], v[3]};
            s_editing = true;
        }
        endDrag(desc);
    };
    auto inputText = [&](const char* label, std::string& value, const char* desc) {
        char buf[256];
        std::snprintf(buf, sizeof(buf), "%s", value.c_str());
        beginDrag();
        if (ImGui::InputText(label, buf, sizeof(buf))) {
            value = buf;
            s_editing = true;
        }
        endDrag(desc);
    };
    auto checkbox = [&](const char* label, bool& value, const char* desc) {
        const nlohmann::json before = registry.ToJson(*component);
        if (ImGui::Checkbox(label, &value)) {
            const nlohmann::json after = registry.ToJson(*component);
            if (editor != nullptr) editor->ApplyComponentJson(node, component, before, after, desc);
        }
    };

    if (auto* sprite = dynamic_cast<SpriteComponent*>(component)) {
        inputText("Texture", sprite->texturePath, "Edit Sprite");
        color4("Color", sprite->color, "Edit Sprite");
        dragVec2("Size", sprite->size, 0.05f, "Edit Sprite");
        checkbox("Flip X", sprite->flipX, "Edit Sprite");
        ImGui::SameLine();
        checkbox("Flip Y", sprite->flipY, "Edit Sprite");
        checkbox("Visible", sprite->visible, "Edit Sprite");
    } else if (auto* mesh = dynamic_cast<MeshComponent*>(component)) {
        inputText("Mesh", mesh->meshPath, "Edit Mesh");
        color4("Color", mesh->color, "Edit Mesh");
        checkbox("Visible", mesh->visible, "Edit Mesh");
    } else if (auto* material = dynamic_cast<MaterialComponent*>(component)) {
        inputText("Material", material->materialPath, "Edit Material");
        inputText("Shader", material->shaderPath, "Edit Material");
        color4("Albedo Tint", material->albedoTint, "Edit Material");
        dragVec2("Tiling", material->tiling, 0.05f, "Edit Material");
        dragVec2("UV Offset", material->uvOffset, 0.05f, "Edit Material");
        dragFloat("Metallic", material->metallic, 0.01f, "Edit Material");
        dragFloat("Roughness", material->roughness, 0.01f, "Edit Material");
    } else if (auto* camera = dynamic_cast<CameraComponent*>(component)) {
        checkbox("Orthographic", camera->orthographic, "Edit Camera");
        dragFloat("Ortho Size", camera->orthoSize, 0.1f, "Edit Camera");
        dragFloat("FOV Y", camera->fovY, 0.5f, "Edit Camera");
        dragFloat("Near", camera->nearZ, 0.05f, "Edit Camera");
        dragFloat("Far", camera->farZ, 1.0f, "Edit Camera");
        color4("Clear Color", camera->clearColor, "Edit Camera");
        checkbox("Primary", camera->primary, "Edit Camera");
    } else if (auto* rb = dynamic_cast<RigidBody2DComponent*>(component)) {
        const nlohmann::json before = registry.ToJson(*component);
        int type = static_cast<int>(rb->bodyType);
        const char* types[] = {"Static", "Dynamic", "Kinematic"};
        if (ImGui::Combo("Body Type", &type, types, 3)) {
            rb->bodyType = static_cast<BodyType2D>(type);
            const nlohmann::json after = registry.ToJson(*component);
            if (editor != nullptr) {
                editor->ApplyComponentJson(node, component, before, after, "Edit RigidBody");
            }
        }
        dragFloat("Gravity Scale", rb->gravityScale, 0.05f, "Edit RigidBody");
        dragFloat("Linear Damping", rb->linearDamping, 0.01f, "Edit RigidBody");
        dragFloat("Angular Damping", rb->angularDamping, 0.01f, "Edit RigidBody");
        checkbox("Fixed Rotation", rb->fixedRotation, "Edit RigidBody");
        checkbox("Bullet", rb->bullet, "Edit RigidBody");
    } else if (auto* box = dynamic_cast<BoxCollider2D*>(component)) {
        dragVec2("Offset", box->offset, 0.05f, "Edit BoxCollider");
        dragVec2("Size", box->size, 0.05f, "Edit BoxCollider");
        checkbox("Trigger", box->trigger, "Edit BoxCollider");
        dragFloat("Density", box->density, 0.05f, "Edit BoxCollider");
        dragFloat("Friction", box->friction, 0.01f, "Edit BoxCollider");
        dragFloat("Restitution", box->restitution, 0.01f, "Edit BoxCollider");
    } else if (auto* circle = dynamic_cast<CircleCollider2D*>(component)) {
        dragVec2("Offset", circle->offset, 0.05f, "Edit CircleCollider");
        dragFloat("Radius", circle->radius, 0.05f, "Edit CircleCollider");
        checkbox("Trigger", circle->trigger, "Edit CircleCollider");
        dragFloat("Density", circle->density, 0.05f, "Edit CircleCollider");
        dragFloat("Friction", circle->friction, 0.01f, "Edit CircleCollider");
        dragFloat("Restitution", circle->restitution, 0.01f, "Edit CircleCollider");
    } else if (auto* audio = dynamic_cast<AudioSourceComponent*>(component)) {
        inputText("Clip", audio->clipPath, "Edit AudioSource");
        dragFloat("Volume", audio->volume, 0.02f, "Edit AudioSource");
        checkbox("Loop", audio->loop, "Edit AudioSource");
        checkbox("Play On Start", audio->playOnStart, "Edit AudioSource");
    } else {
        ImGui::TextDisabled("(no custom editor)");
    }
}
} // namespace

void DrawSceneTreePanel(EditorContext& ctx) {
    if (!ImGui::Begin(tr("panel.scene_tree").c_str())) {
        ImGui::End();
        return;
    }
    const bool locked = (ctx.playState != PlayState::Stopped);
    if (locked) {
        ImGui::TextDisabled("%s", tr("scene.locked").c_str());
        ImGui::Separator();
    }
    SceneEditor* editor = ctx.sceneEditor;
    if (locked) ImGui::BeginDisabled(true); // Play mode locks scene editing
    if (ImGui::Button(tr("scene.add_node").c_str()) && editor != nullptr) {
        Node* parent = editor->SelectedNode();
        if (parent == nullptr || editor->GetScene() == nullptr || parent == editor->GetScene()->Root()) {
            parent = nullptr;
        }
        editor->AddNode("", parent);
    }
    ImGui::SameLine();
    const bool canDelete = editor != nullptr && editor->SelectedNode() != nullptr &&
                           editor->GetScene() != nullptr &&
                           editor->SelectedNode() != editor->GetScene()->Root();
    if (ImGui::Button(tr("scene.delete_node").c_str()) && canDelete) editor->DeleteSelected();
    ImGui::SameLine();
    if (ImGui::Button(tr("scene.prefab_menu").c_str())) ImGui::OpenPopup("##prefab_menu");
    if (ImGui::BeginPopup("##prefab_menu")) {
        Node* parent = editor != nullptr ? editor->SelectedNode() : nullptr;
        if (parent != nullptr && editor->GetScene() != nullptr &&
            parent == editor->GetScene()->Root()) {
            parent = nullptr;
        }
        DrawInstantiatePrefabItems(ctx, parent);
        ImGui::EndPopup();
    }
    ImGui::Separator();
    if (ctx.sceneModule != nullptr) {
        Scene& scene = ctx.sceneModule->GetScene();
        if (scene.Root() != nullptr) DrawNodeTreeRecursive(ctx, scene.Root(), true);
    }
    if (locked) ImGui::EndDisabled();

    SceneTreeUiState& ui = TreeUi();
    if (ui.requestRenamePopup) {
        ImGui::OpenPopup(tr("scene.rename_title").c_str());
        ui.requestRenamePopup = false;
    }
    if (ImGui::BeginPopupModal(tr("scene.rename_title").c_str(), nullptr,
                               ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::InputText("##rename", ui.renameBuf, sizeof(ui.renameBuf));
        const bool enter = ImGui::IsKeyPressed(ImGuiKey_Enter);
        if (ImGui::Button(tr("scene.ok").c_str()) || enter) {
            if (editor != nullptr && editor->GetScene() != nullptr) {
                Node* target = editor->GetScene()->FindNodeByUid(ui.renameUid);
                if (target != nullptr) editor->RenameNode(target, ui.renameBuf);
            }
            ui.renameUid = Uid{};
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button(tr("scene.cancel").c_str()) || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            ui.renameUid = Uid{};
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    ImGui::End();
}

void DrawFileSystemPanel(EditorContext& ctx) {
    if (!ImGui::Begin(tr("panel.file_system").c_str())) {
        ImGui::End();
        return;
    }
    static const std::vector<std::string> kExtensions = {
        ".gelua", ".gescene", ".gebp", ".geshader", ".geprefab",
        ".png",   ".jpg",     ".obj", ".ogg",       ".wav"};
    const std::string root = paths::ProjectRoot();
    // Refresh the (assets-only) file list at most once per second to keep the frame cheap.
    static std::string s_cachedRoot;
    static double s_lastRefresh = -1000.0;
    static std::vector<std::string> s_cachedFiles;
    const double now = ImGui::GetTime();
    if (s_cachedRoot != root || now - s_lastRefresh > 1.0 || s_lastRefresh < 0.0) {
        s_cachedFiles = ListProjectAssetFiles(root, kExtensions);
        s_cachedRoot = root;
        s_lastRefresh = now;
    }
    const std::vector<std::string>& files = s_cachedFiles;
    for (const auto& rel : files) {
        const bool selected = (ctx.selectedAssetPath == rel);
        if (ImGui::Selectable(rel.c_str(), selected, ImGuiSelectableFlags_AllowDoubleClick)) {
            ctx.selectedAssetPath = rel;
            // Double click on a Lua script opens it in the built-in code editor.
            if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) &&
                fs::Extension(rel) == ".gelua" && ctx.openScriptFile) {
                ctx.openScriptFile(rel);
            }
        }
    }
    if (files.empty()) ImGui::TextDisabled("(%s)", tr("panel.file_system").c_str());
    ImGui::End();
}

void DrawInspectorPanel(EditorContext& ctx) {
    if (!ImGui::Begin(tr("panel.inspector").c_str())) {
        ImGui::End();
        return;
    }
    SceneEditor* editor = ctx.sceneEditor;
    if (editor != nullptr) editor->ValidateSelection();
    Node* node = editor != nullptr ? editor->SelectedNode() : ctx.selectedNode;
    if (node == nullptr) {
        ImGui::TextDisabled("%s", tr("inspector.empty").c_str());
        ImGui::End();
        return;
    }
    const bool editable = editor != nullptr && editor->IsEditable();
    if (editable) {
        static Node* lastEditedNode = nullptr;
        static char nameBuf[128] = "";
        if (lastEditedNode != node) {
            lastEditedNode = node;
            std::snprintf(nameBuf, sizeof(nameBuf), "%s", node->Name().c_str());
        }
        if (ImGui::InputText(tr("inspector.name").c_str(), nameBuf, sizeof(nameBuf),
                             ImGuiInputTextFlags_EnterReturnsTrue)) {
            if (editor->RenameNode(node, nameBuf)) lastEditedNode = nullptr;
        }
        if (ImGui::IsItemDeactivatedAfterEdit()) {
            if (editor->RenameNode(node, nameBuf)) lastEditedNode = nullptr;
        }
    } else {
        ImGui::Text("%s: %s", tr("inspector.name").c_str(), node->Name().c_str());
    }
    ImGui::TextDisabled("UID: %s", node->Id().ToString().c_str());
    if (SceneEditor::IsPrefabInstance(node)) {
        ImGui::TextDisabled("%s: %s", tr("inspector.prefab").c_str(), node->PrefabPath().c_str());
        if (editable) {
            if (ImGui::SmallButton(tr("scene.sync_prefab").c_str())) {
                editor->SyncPrefabInstance(node);
            }
            ImGui::SameLine();
            if (ImGui::SmallButton(tr("scene.disconnect_prefab").c_str())) {
                editor->DisconnectPrefabInstance(node);
            }
        }
    }
    if (editable) {
        bool active = node->IsActiveSelf();
        if (ImGui::Checkbox(tr("inspector.active").c_str(), &active)) {
            editor->SetNodeActive(node, active);
        }
    } else {
        ImGui::Text("%s: %s", tr("inspector.active").c_str(), node->IsActiveSelf() ? "true" : "false");
    }
    ImGui::Separator();
    if (editable) {
        ImGui::TextUnformatted(tr("inspector.transform").c_str());
        static bool s_dragging = false;
        static Transform s_before;
        auto beginEdit = [&]() {
            if (!s_dragging) s_before = node->LocalTransform();
        };
        auto endEdit = [&](const char* desc) {
            if (!ImGui::IsItemDeactivatedAfterEdit()) return;
            s_dragging = false;
            if (editor != nullptr) editor->CommitTransforms({node}, {s_before}, desc);
        };
        beginEdit();
        Vec3 p = node->Position();
        if (DragVec3Row(tr("inspector.position").c_str(), p, 0.1f)) {
            node->SetPosition(p);
            s_dragging = true;
        }
        endEdit("Move Node");
        beginEdit();
        Vec3 r = node->RotationEuler();
        if (DragVec3Row(tr("inspector.rotation").c_str(), r, 0.5f)) {
            node->SetRotationEuler(r);
            s_dragging = true;
        }
        endEdit("Rotate Node");
        beginEdit();
        Vec3 s = node->Scale();
        if (DragVec3Row(tr("inspector.scale").c_str(), s, 0.05f)) {
            node->SetScale(s);
            s_dragging = true;
        }
        endEdit("Scale Node");

        static Node* scriptNode = nullptr;
        static char scriptBuf[256] = "";
        if (scriptNode != node) {
            scriptNode = node;
            std::snprintf(scriptBuf, sizeof(scriptBuf), "%s", node->ScriptPath().c_str());
        }
        if (ImGui::InputText(tr("inspector.script").c_str(), scriptBuf, sizeof(scriptBuf),
                             ImGuiInputTextFlags_EnterReturnsTrue)) {
            if (editor->SetNodeScriptPath(node, scriptBuf)) scriptNode = nullptr;
        }
        if (ImGui::IsItemDeactivatedAfterEdit()) {
            if (editor->SetNodeScriptPath(node, scriptBuf)) scriptNode = nullptr;
        }
    } else {
        const Vec3 p = node->Position();
        const Vec3 r = node->RotationEuler();
        const Vec3 s = node->Scale();
        ImGui::Text("%s: (%.3f, %.3f, %.3f)", tr("inspector.position").c_str(), p.x, p.y, p.z);
        ImGui::Text("%s: (%.1f, %.1f, %.1f)", tr("inspector.rotation").c_str(), r.x, r.y, r.z);
        ImGui::Text("%s: (%.3f, %.3f, %.3f)", tr("inspector.scale").c_str(), s.x, s.y, s.z);
        if (!node->ScriptPath().empty()) {
            ImGui::Text("%s: %s", tr("inspector.script").c_str(), node->ScriptPath().c_str());
        }
    }
    ImGui::Separator();
    ImGui::Text("%s (%d)", tr("inspector.components").c_str(),
                static_cast<int>(node->Components().size()));
    if (editable) {
        int removeIndex = -1;
        for (int i = 0; i < static_cast<int>(node->Components().size()); ++i) {
            Component* comp = node->Components()[static_cast<size_t>(i)].get();
            if (comp == nullptr) continue;
            ImGui::PushID(i);
            if (ImGui::CollapsingHeader(comp->ClassName().c_str(), ImGuiTreeNodeFlags_DefaultOpen)) {
                if (ImGui::SmallButton(tr("inspector.remove_component").c_str())) removeIndex = i;
                DrawComponentEditor(ctx, node, comp);
            }
            ImGui::PopID();
        }
        if (removeIndex >= 0) {
            Component* comp = node->Components()[static_cast<size_t>(removeIndex)].get();
            if (comp != nullptr) editor->RemoveComponent(node, comp);
        }
        if (ImGui::Button(tr("inspector.add_component").c_str())) ImGui::OpenPopup("##add_component");
        if (ImGui::BeginPopup("##add_component")) {
            for (const std::string& className : ComponentRegistry::Get().Names()) {
                if (ImGui::MenuItem(className.c_str())) editor->AddComponent(node, className);
            }
            ImGui::EndPopup();
        }
    } else {
        for (const auto& comp : node->Components()) {
            if (comp) ImGui::BulletText("%s", comp->ClassName().c_str());
        }
    }
    ImGui::End();
}

void DrawOutputPanel(EditorContext& ctx) {
    if (!ImGui::Begin(tr("panel.output").c_str())) {
        ImGui::End();
        return;
    }
    static char filter[128] = "";
    if (ImGui::Button(tr("output.clear").c_str())) ctx.ClearLogs();
    ImGui::SameLine();
    ImGui::SetNextItemWidth(220.0f);
    ImGui::InputTextWithHint("##filter", tr("output.filter").c_str(), filter, sizeof(filter));
    ImGui::Separator();

    std::vector<LogRecord> snapshot;
    {
        std::lock_guard<std::mutex> lock(ctx.logMutex);
        snapshot = ctx.logs;
    }
    const std::string filterStr(filter);
    ImGui::BeginChild("##output_scroll", ImVec2(0, 0), false, ImGuiWindowFlags_HorizontalScrollbar);
    for (size_t lineIndex = 0; lineIndex < snapshot.size(); ++lineIndex) {
        const auto& rec = snapshot[lineIndex];
        if (!filterStr.empty() && rec.raw.find(filterStr) == std::string::npos) continue;
        ImGui::PushID(static_cast<int>(lineIndex));
        ImVec4 color = GodotTheme::TextColor();
        if (rec.level >= log::Level::Error) color = GodotTheme::ErrorColor();
        else if (rec.level == log::Level::Warn) color = GodotTheme::WarnColor();
        else if (rec.level == log::Level::Debug || rec.level == log::Level::Trace) {
            color = GodotTheme::TextDimColor();
        }
        ImGui::PushStyleColor(ImGuiCol_Text, color);
        ScriptErrorLocation loc;
        const bool jumpable = ctx.jumpToScriptLocation && ParseScriptErrorLocation(rec.raw, loc);
        if (jumpable) {
            const bool clicked =
                ImGui::Selectable(rec.raw.c_str(), false, ImGuiSelectableFlags_AllowDoubleClick);
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%s (%s:%d)", tr("output.jump_hint").c_str(), loc.path.c_str(),
                                  loc.line);
            }
            if (clicked && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                ctx.jumpToScriptLocation(loc.path, loc.line, loc.message);
            }
        } else {
            ImGui::Selectable(rec.raw.c_str(), false);
        }
        ImGui::PopStyleColor();
        if (ImGui::BeginPopupContextItem("##output_ctx")) {
            if (ImGui::MenuItem(tr("output.send_to_ai").c_str(), nullptr, false,
                                ctx.aiRuntime != nullptr)) {
                SendLogToAi(ctx, rec.raw);
            }
            ImGui::EndPopup();
        }
        ImGui::PopID();
    }
    if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 20.0f) {
        ImGui::SetScrollHereY(1.0f);
    }
    ImGui::EndChild();
    ImGui::End();
}

void DrawDebuggerPanel(EditorContext& ctx) {
    if (!ImGui::Begin(tr("panel.debugger").c_str())) {
        ImGui::End();
        return;
    }
    std::vector<LogRecord> snapshot;
    {
        std::lock_guard<std::mutex> lock(ctx.logMutex);
        snapshot = ctx.logs;
    }
    int shown = 0;
    for (const auto& rec : snapshot) {
        if (rec.level < log::Level::Warn) continue;
        ImGui::PushStyleColor(ImGuiCol_Text, rec.level >= log::Level::Error
                                                 ? GodotTheme::ErrorColor()
                                                 : GodotTheme::WarnColor());
        ImGui::Text("[%s][%s][%d] %s", rec.level >= log::Level::Error ? "ERROR" : "WARN",
                    rec.module.c_str(), rec.code, rec.message.c_str());
        ImGui::PopStyleColor();
        ++shown;
    }
    if (shown == 0) ImGui::TextDisabled("No warnings or errors.");
    ImGui::End();
}

void DrawResourcePanel(EditorContext& ctx) {
    (void)ctx;
    if (!ImGui::Begin(tr("panel.resources").c_str())) {
        ImGui::End();
        return;
    }
    const ResourceManager& rm = ResourceManager::Get();
    ImGui::Text("Cached: %d  Loaded: %d", static_cast<int>(rm.CachedCount()),
                static_cast<int>(rm.LoadedCount()));
    ImGui::Text("Hits: %llu  Misses: %llu  Bytes: %llu",
                static_cast<unsigned long long>(rm.CacheHits()),
                static_cast<unsigned long long>(rm.CacheMisses()),
                static_cast<unsigned long long>(rm.TotalBytesLoaded()));
    ImGui::End();
}

void DrawSearchPanel(EditorContext& ctx) {
    (void)ctx;
    if (!ImGui::Begin(tr("panel.search").c_str())) {
        ImGui::End();
        return;
    }
    static char query[128] = "";
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputTextWithHint("##search", tr("output.filter").c_str(), query, sizeof(query));
    ImGui::TextDisabled("%s", query);
    ImGui::End();
}

void DrawShortcutsWindow(EditorContext& ctx) {
    if (!ctx.showShortcutsWindow) return;
    ImGui::SetNextWindowSize(ImVec2(560, 520), ImGuiCond_FirstUseEver);
    if (ImGui::Begin(tr("shortcuts.title").c_str(), &ctx.showShortcutsWindow)) {
        const std::vector<std::string> conflicts = ctx.shortcuts.FindConflicts();
        if (ImGui::BeginTable("##shortcuts", 3,
                              ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY)) {
            ImGui::TableSetupColumn(tr("shortcuts.title").c_str());
            ImGui::TableSetupColumn(tr("shortcuts.context").c_str());
            ImGui::TableSetupColumn("Key");
            ImGui::TableHeadersRow();
            for (const auto& sc : ctx.shortcuts.All()) {
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                const bool conflict =
                    std::find(conflicts.begin(), conflicts.end(), sc.def.id) != conflicts.end();
                if (conflict) ImGui::PushStyleColor(ImGuiCol_Text, GodotTheme::ErrorColor());
                ImGui::TextUnformatted(sc.def.name.c_str());
                if (conflict) {
                    ImGui::PopStyleColor();
                    ImGui::SameLine();
                    ImGui::TextColored(GodotTheme::ErrorColor(), "(%s)", tr("shortcuts.conflict").c_str());
                }
                ImGui::TableSetColumnIndex(1);
                ImGui::TextUnformatted(sc.def.panel.c_str());
                ImGui::TableSetColumnIndex(2);
                ImGui::TextUnformatted(sc.binding.ToString().c_str());
            }
            ImGui::EndTable();
        }
    }
    ImGui::End();
}

void DrawAboutWindow(EditorContext& ctx) {
    if (!ctx.showAboutWindow) return;
    ImGui::SetNextWindowSize(ImVec2(380, 150), ImGuiCond_FirstUseEver);
    if (ImGui::Begin(tr("about.title").c_str(), &ctx.showAboutWindow)) {
        ImGui::TextUnformatted(tr("about.version").c_str());
        ImGui::TextUnformatted(kEngineTagline);
    }
    ImGui::End();
}

void DrawProjectWizard(EditorContext& ctx) {
    if (!ctx.showProjectWizard) return;
    ImGui::SetNextWindowSize(ImVec2(580, 440), ImGuiCond_FirstUseEver);
    if (ImGui::Begin(tr("wizard.title").c_str(), &ctx.showProjectWizard)) {
        static std::vector<ProjectTemplateInfo> s_templates;
        static bool s_loaded = false;
        static int s_selected = 0;
        static char s_name[128] = "My Game";
        static char s_dest[512] = "";
        static std::string s_result;
        if (!s_loaded) {
            s_templates = ProjectTemplate::ListTemplates();
            s_loaded = true;
        }
        if (s_dest[0] == '\0') {
            const std::string defaultDir =
                fs::JoinPath(paths::ProjectRoot(),
                             "projects/" + ProjectTemplate::SanitizeProjectDirName(s_name));
            std::snprintf(s_dest, sizeof(s_dest), "%s", defaultDir.c_str());
        }
        ImGui::TextUnformatted(tr("wizard.template").c_str());
        if (ImGui::BeginChild("##wizard_templates", ImVec2(0.0f, 150.0f), true)) {
            if (s_templates.empty()) {
                ImGui::TextDisabled("%s", tr("wizard.no_templates").c_str());
            }
            for (int i = 0; i < static_cast<int>(s_templates.size()); ++i) {
                ImGui::PushID(i);
                if (ImGui::Selectable(s_templates[static_cast<size_t>(i)].name.c_str(),
                                      s_selected == i)) {
                    s_selected = i;
                }
                if (ImGui::IsItemHovered()) {
                    ImGui::BeginTooltip();
                    ImGui::TextUnformatted(s_templates[static_cast<size_t>(i)].description.c_str());
                    ImGui::TextDisabled("%s", s_templates[static_cast<size_t>(i)].path.c_str());
                    ImGui::EndTooltip();
                }
                ImGui::PopID();
            }
        }
        ImGui::EndChild();
        ImGui::Separator();
        ImGui::InputText(tr("wizard.project_name").c_str(), s_name, sizeof(s_name));
        const float destBrowseW = 88.0f;
        ImGui::SetNextItemWidth(-(destBrowseW + 8.0f));
        ImGui::InputText(tr("wizard.destination").c_str(), s_dest, sizeof(s_dest));
        ImGui::SameLine();
        if (ImGui::Button(tr("common.browse").c_str(), ImVec2(destBrowseW, 0.0f))) {
            std::string picked;
            if (platform::PickFolder(picked, tr("wizard.destination"))) {
                std::snprintf(s_dest, sizeof(s_dest), "%s", picked.c_str());
            }
        }
        if (s_templates.empty()) ImGui::BeginDisabled(true);
        if (ImGui::Button(tr("wizard.create").c_str())) {
            if (s_selected >= 0 && s_selected < static_cast<int>(s_templates.size())) {
                const TemplateCreateResult res = ProjectTemplate::CreateProject(
                    s_templates[static_cast<size_t>(s_selected)].id, s_name, s_dest);
                if (res.ok) {
                    s_result = res.message + "\n" + res.projectDir + "\n" +
                               tr("wizard.start_scene") + ": " + res.startScene;
                    ctx.statusMessage = res.message;
                } else {
                    s_result = std::string(tr("wizard.failed")) + ": " + res.message;
                    ctx.statusMessage = std::string(tr("wizard.failed"));
                }
            }
        }
        if (s_templates.empty()) ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button(tr("wizard.close").c_str())) ctx.showProjectWizard = false;
        if (!s_result.empty()) {
            ImGui::Separator();
            ImGui::TextWrapped("%s", s_result.c_str());
        }
    }
    ImGui::End();
}

} // namespace ge::editor
