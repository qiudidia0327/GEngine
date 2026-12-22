#include "editor/panels/Panels.h"
#include "editor/panels/ComponentInspectorRegistry.h"

#include "core/Version.h"
#include "components/AudioSourceComponent.h"
#include "components/BehaviorComponent.h"
#include "components/CameraComponent.h"
#include "components/Collider2D.h"
#include "components/EventSheetComponent.h"
#include "components/LightComponent.h"
#include "components/ComponentRegistry.h"
#include "components/MaterialComponent.h"
#include "components/MeshComponent.h"
#include "components/RigidBody2DComponent.h"
#include "components/SpriteComponent.h"
#include "components/TileMapComponent.h"
#include "editor/i18n/I18n.h"
#include "editor/ai_panel/AiPanel.h"
#include "editor/code_editor/CodeEditorBuffer.h"
#include "editor/scene_editor/SceneEditor.h"
#include "editor/theme/GodotTheme.h"
#include "editor/ui/Widgets.h"
#include "editor/welcome/WelcomeScreen.h"
#include "platform/Desktop.h"
#include "platform/FileSystem.h"
#include "platform/Paths.h"
#include "resource/ResourceManager.h"
#include "scene/Node.h"
#include "scene/ProjectTemplate.h"
#include "scene/Scene.h"
#include "scene/SceneModule.h"

#include "imgui.h"
#include "imgui_internal.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unordered_map>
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

std::string g_sceneTreeFilterLower;

bool NodeMatchesFilter(const Node* node, const std::string& filterLower) {
    if (filterLower.empty()) return true;
    std::string name = node->Name();
    for (char& c : name) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (name.find(filterLower) != std::string::npos) return true;
    for (const auto& child : node->Children()) {
        if (child && NodeMatchesFilter(child.get(), filterLower)) return true;
    }
    return false;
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
            if (!isRoot && ImGui::MenuItem(tr("menu.edit.duplicate").c_str(), "Ctrl+D")) {
                editor->SelectSingle(node);
                editor->DuplicateSelected();
            }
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
            if (child && NodeMatchesFilter(child.get(), g_sceneTreeFilterLower)) {
                DrawNodeTreeRecursive(ctx, child.get(), false);
            }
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
    // GEngine 4.1 modules may provide their own inspector for their component classes
    // (registered from RegisterXxxWorkspace via RegisterComponentInspector).
    if (component != nullptr && DrawRegisteredComponentInspector(ctx, node, *component)) return;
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
    auto dragVec3 = [&](const char* label, Vec3& value, float speed, const char* desc) {
        float v[3] = {value.x, value.y, value.z};
        beginDrag();
        if (ImGui::DragFloat3(label, v, speed, 0.0f, 0.0f, "%.2f")) {
            value = Vec3{v[0], v[1], v[2]};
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
    } else if (auto* tm = dynamic_cast<TileMapComponent*>(component)) {
        beginDrag();
        int cols = tm->columns;
        if (ImGui::InputInt("Columns", &cols)) {
            tm->Resize(cols, tm->rows);
            s_editing = true;
        }
        endDrag("Edit TileMap");
        beginDrag();
        int rows = tm->rows;
        if (ImGui::InputInt("Rows", &rows)) {
            tm->Resize(tm->columns, rows);
            s_editing = true;
        }
        endDrag("Edit TileMap");
        dragVec2("Cell Size", tm->cellSize, 0.05f, "Edit TileMap");
        color4("Color", tm->color, "Edit TileMap");
        checkbox("Visible", tm->visible, "Edit TileMap");
        // Cells textarea: one row per line, ';' separates cell texture paths.
        static char cellsBuf[2048] = "";
        static TileMapComponent* cellsFor = nullptr;
        if (cellsFor != tm || !ImGui::IsItemActive()) {
            if (cellsFor != tm || !ImGui::IsAnyItemActive()) {
                std::string text;
                for (int r = 0; r < tm->rows; ++r) {
                    if (r > 0) text += "\n";
                    for (int c = 0; c < tm->columns; ++c) {
                        if (c > 0) text += ";";
                        const std::string& cell = tm->TileAt(c, r);
                        if (!cell.empty()) text += cell;
                    }
                }
                std::snprintf(cellsBuf, sizeof(cellsBuf), "%s", text.c_str());
                cellsFor = tm;
            }
        }
        beginDrag();
        if (ImGui::InputTextMultiline("Cells", cellsBuf, sizeof(cellsBuf), ImVec2(-1.0f, 84.0f))) {
            std::vector<std::string> parsed;
            const size_t total = static_cast<size_t>(std::max(1, tm->columns)) *
                                 static_cast<size_t>(std::max(1, tm->rows));
            parsed.reserve(total);
            std::string line;
            int row = 0;
            const std::string all(cellsBuf);
            size_t start = 0;
            while (start <= all.size() && row < tm->rows) {
                const size_t nl = all.find('\n', start);
                line = all.substr(start, nl == std::string::npos ? std::string::npos : nl - start);
                if (!line.empty() && line.back() == '\r') line.pop_back();
                size_t cellStart = 0;
                for (int c = 0; c < tm->columns; ++c) {
                    std::string cell;
                    if (c + 1 < tm->columns) {
                        const size_t sep = line.find(';', cellStart);
                        if (sep != std::string::npos) {
                            cell = line.substr(cellStart, sep - cellStart);
                            cellStart = sep + 1;
                        } else if (cellStart <= line.size()) {
                            cell = line.substr(cellStart);
                            cellStart = line.size() + 1;
                        }
                    } else {
                        cell = cellStart <= line.size() ? line.substr(cellStart) : std::string();
                    }
                    while (!cell.empty() && (cell.front() == ' ')) cell.erase(cell.begin());
                    while (!cell.empty() && (cell.back() == ' ' || cell.back() == '\r')) cell.pop_back();
                    parsed.push_back(cell);
                }
                ++row;
                if (nl == std::string::npos) break;
                start = nl + 1;
            }
            parsed.resize(total);
            tm->tiles = std::move(parsed);
            s_editing = true;
        }
        endDrag("Edit TileMap");
        ImGui::TextDisabled("%s", tr("inspector.tilemap_hint").c_str());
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
        dragFloat("Emissive", material->emissive, 0.02f, "Edit Material");
    } else if (auto* light = dynamic_cast<LightComponent*>(component)) {
        const nlohmann::json before = registry.ToJson(*component);
        int type = static_cast<int>(light->type);
        const char* types[] = {"Directional", "Point"};
        if (ImGui::Combo("Light Type", &type, types, 2)) {
            light->type = static_cast<LightType>(type);
            const nlohmann::json after = registry.ToJson(*component);
            if (editor != nullptr) {
                editor->ApplyComponentJson(node, component, before, after, "Edit Light");
            }
        }
        float color[3] = {light->color.x, light->color.y, light->color.z};
        beginDrag();
        if (ImGui::ColorEdit3("Color", color)) {
            light->color = Vec3{color[0], color[1], color[2]};
            s_editing = true;
        }
        endDrag("Edit Light");
        dragFloat("Intensity", light->intensity, 0.05f, "Edit Light");
        dragFloat("Radius", light->radius, 0.2f, "Edit Light");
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
    } else if (auto* behavior = dynamic_cast<BehaviorComponent*>(component)) {
        // GEBehavior: pick a ready-made behavior and tweak its few parameters.
        static const char* kIds[] = {"spin",    "bob",    "patrol", "chase",
                                     "keyboard_move", "pulse", "lifetime"};
        const char* labels[] = {tr("behavior.spin").c_str(),
                                tr("behavior.bob").c_str(),
                                tr("behavior.patrol").c_str(),
                                tr("behavior.chase").c_str(),
                                tr("behavior.keyboard_move").c_str(),
                                tr("behavior.pulse").c_str(),
                                tr("behavior.lifetime").c_str()};
        int idx = 0;
        for (int i = 0; i < 7; ++i) {
            if (behavior->behavior == kIds[i]) idx = i;
        }
        const nlohmann::json before = registry.ToJson(*component);
        if (ImGui::Combo(tr("behavior.kind").c_str(), &idx, labels, 7)) {
            behavior->behavior = kIds[idx];
            const nlohmann::json after = registry.ToJson(*component);
            if (editor != nullptr) {
                editor->ApplyComponentJson(node, component, before, after, "Edit Behavior");
            }
        }
        const std::string& kind = behavior->behavior;
        if (kind == "spin") {
            dragFloat(tr("behavior.speed_deg").c_str(), behavior->speed, 1.0f, "Edit Behavior");
            dragVec3(tr("behavior.axis").c_str(), behavior->axis, 0.05f, "Edit Behavior");
        } else if (kind == "bob") {
            dragFloat(tr("behavior.amplitude").c_str(), behavior->amplitude, 0.02f, "Edit Behavior");
            dragFloat(tr("behavior.frequency").c_str(), behavior->frequency, 0.02f, "Edit Behavior");
        } else if (kind == "patrol") {
            dragFloat(tr("behavior.distance").c_str(), behavior->distance, 0.05f, "Edit Behavior");
            dragFloat(tr("behavior.speed").c_str(), behavior->speed, 0.05f, "Edit Behavior");
        } else if (kind == "chase") {
            inputText(tr("behavior.target").c_str(), behavior->targetName, "Edit Behavior");
            dragFloat(tr("behavior.speed").c_str(), behavior->speed, 0.05f, "Edit Behavior");
            dragFloat(tr("behavior.stop_distance").c_str(), behavior->stopDistance, 0.02f,
                      "Edit Behavior");
        } else if (kind == "keyboard_move") {
            dragFloat(tr("behavior.speed").c_str(), behavior->speed, 0.05f, "Edit Behavior");
            ImGui::TextDisabled("%s", tr("behavior.keyboard_hint").c_str());
        } else if (kind == "pulse") {
            dragFloat(tr("behavior.amplitude").c_str(), behavior->amplitude, 0.02f, "Edit Behavior");
            dragFloat(tr("behavior.frequency").c_str(), behavior->frequency, 0.02f, "Edit Behavior");
        } else if (kind == "lifetime") {
            dragFloat(tr("behavior.lifetime_label").c_str(), behavior->lifetime, 0.05f, "Edit Behavior");
        }
    } else if (auto* sheet = dynamic_cast<EventSheetComponent*>(component)) {
        // GESheet rules are edited in the dedicated "事件表" workspace; the inspector links there.
        ImGui::TextDisabled("%s", trf("sheet.summary", static_cast<int>(sheet->rules.size())).c_str());
        if (ImGui::Button(tr("sheet.open_editor").c_str(), ImVec2(-1.0f, 0.0f))) {
            ctx.SetWorkspace(Workspace::Sheet);
        }
    } else {
        ImGui::TextDisabled("(no custom editor)");
    }
}
} // namespace

void BeginSceneTreeRename(EditorContext& ctx) {
    SceneEditor* editor = ctx.sceneEditor;
    if (editor == nullptr || editor->GetScene() == nullptr) return;
    Node* node = editor->SelectedNode();
    if (node == nullptr || node == editor->GetScene()->Root()) return;
    TreeUi().renameUid = node->Id();
    std::snprintf(TreeUi().renameBuf, sizeof(TreeUi().renameBuf), "%s", node->Name().c_str());
    TreeUi().requestRenamePopup = true;
}

Node* InstantiateDroppedAsset(EditorContext& ctx, const std::string& rel, Node* parent,
                              bool placeAtWorld, const Vec2& worldPos) {
    SceneEditor* editor = ctx.sceneEditor;
    if (editor == nullptr || !editor->IsEditable() || rel.empty()) return nullptr;
    Scene* scene = editor->GetScene();
    if (scene == nullptr || scene->Root() == nullptr) return nullptr;
    if (parent != nullptr && parent == scene->Root()) parent = nullptr;
    const std::string ext = fs::Extension(rel);
    Node* created = nullptr;
    if (ext == ".geprefab") {
        created = editor->InstantiatePrefab(rel, parent);
    } else if (ext == ".gescene") {
        created = editor->InstantiateSceneFile(rel, parent);
    }
    if (created == nullptr) return nullptr;
    if (placeAtWorld) {
        Transform t = created->LocalTransform();
        t.position.x = worldPos.x;
        t.position.y = worldPos.y;
        t.position.z = 0.0f;
        editor->SetNodeTransform(created, t, "Place Dropped Node");
    }
    ctx.statusMessage = tr("scene.dropped_asset") + ": " + rel;
    return created;
}

void DrawSceneTreePanel(EditorContext& ctx) {
    if (!ImGui::Begin(ui::StableWindowTitle(tr("panel.scene_tree"), "panel_scene_tree").c_str())) {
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
    const float s = ctx.uiScale > 0.0f ? ctx.uiScale : 1.0f;
    const float treeBtnH = 28.0f * s;
    auto btnW = [&](const std::string& label) {
        return ImGui::CalcTextSize(label.c_str()).x + ImGui::GetFontSize() * 0.95f + 26.0f * s;
    };
    const std::string addLabel = tr("scene.add_node");
    const std::string delLabel = tr("scene.delete_node");
    const std::string prefabLabel = tr("scene.prefab_menu");
    // Narrow dock columns (high-DPI 150% displays) cannot fit three labelled buttons: collapse
    // the delete / prefab buttons to icon-only with tooltips so nothing clips or wraps.
    const float spacing = ImGui::GetStyle().ItemSpacing.x;
    const float availW = ImGui::GetContentRegionAvail().x;
    const float fullW = btnW(addLabel) + btnW(delLabel) + btnW(prefabLabel) + spacing * 2.0f;
    const bool compact = fullW > availW + 0.5f;
    const float iconOnlyW = 34.0f * s;
    const bool canDelete = editor != nullptr && editor->SelectedNode() != nullptr &&
                           editor->GetScene() != nullptr &&
                           editor->SelectedNode() != editor->GetScene()->Root();
    if (compact) {
        if (ui::IconOnlyButton("scene_add_node", ui::Icon::Plus, ImVec2(iconOnlyW, treeBtnH), false,
                               addLabel.c_str()) &&
            editor != nullptr) {
            Node* parent = editor->SelectedNode();
            if (parent == nullptr || editor->GetScene() == nullptr ||
                parent == editor->GetScene()->Root()) {
                parent = nullptr;
            }
            editor->AddNode("", parent);
        }
        ImGui::SameLine();
        if (canDelete) {
            if (ui::IconOnlyButton("scene_delete_node", ui::Icon::Trash, ImVec2(iconOnlyW, treeBtnH),
                                   false, delLabel.c_str())) {
                editor->DeleteSelected();
            }
        } else {
            ImGui::BeginDisabled(true);
            ui::IconOnlyButton("scene_delete_node", ui::Icon::Trash, ImVec2(iconOnlyW, treeBtnH),
                               false, delLabel.c_str());
            ImGui::EndDisabled();
        }
        ImGui::SameLine();
        if (ui::IconOnlyButton("scene_prefab_menu", ui::Icon::Folder, ImVec2(iconOnlyW, treeBtnH),
                               false, prefabLabel.c_str())) {
            ImGui::OpenPopup("##prefab_menu");
        }
    } else {
        if (ui::IconTextButton("scene_add_node", ui::Icon::Plus, addLabel.c_str(),
                               ImVec2(btnW(addLabel), treeBtnH)) && editor != nullptr) {
            Node* parent = editor->SelectedNode();
            if (parent == nullptr || editor->GetScene() == nullptr ||
                parent == editor->GetScene()->Root()) {
                parent = nullptr;
            }
            editor->AddNode("", parent);
        }
        ImGui::SameLine();
        if (canDelete) {
            if (ui::IconTextButton("scene_delete_node", ui::Icon::Trash, delLabel.c_str(),
                                   ImVec2(btnW(delLabel), treeBtnH), false, false, true)) {
                editor->DeleteSelected();
            }
        } else {
            ImGui::BeginDisabled(true);
            ui::IconTextButton("scene_delete_node", ui::Icon::Trash, delLabel.c_str(),
                               ImVec2(btnW(delLabel), treeBtnH));
            ImGui::EndDisabled();
        }
        ImGui::SameLine();
        if (ui::IconTextButton("scene_prefab_menu", ui::Icon::Folder, prefabLabel.c_str(),
                               ImVec2(btnW(prefabLabel), treeBtnH))) {
            ImGui::OpenPopup("##prefab_menu");
        }
    }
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
    static char treeFilter[96] = "";
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputTextWithHint("##scene_tree_filter", tr("scene.search_hint").c_str(), treeFilter,
                             sizeof(treeFilter));
    std::string filterLower = treeFilter;
    for (char& c : filterLower) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    g_sceneTreeFilterLower = filterLower;
    ImGui::Separator();
    if (ctx.sceneModule != nullptr) {
        Scene& scene = ctx.sceneModule->GetScene();
        if (scene.Root() != nullptr) DrawNodeTreeRecursive(ctx, scene.Root(), true);
    }
    if (locked) ImGui::EndDisabled();

    // Dropping a .geprefab / .gescene from the File System / File Manager panels onto the scene
    // tree instantiates it under the selected node (or the scene root).
    {
        const ImVec2 wp = ImGui::GetWindowPos();
        const ImVec2 ws = ImGui::GetWindowSize();
        if (ImGui::BeginDragDropTargetCustom(ImRect(wp, ImVec2(wp.x + ws.x, wp.y + ws.y)),
                                             ImGui::GetID("##scene_tree_drop"))) {
            if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("GE_ASSET_PATH")) {
                std::string rel(static_cast<const char*>(payload->Data), payload->DataSize);
                while (!rel.empty() && rel.back() == '\0') rel.pop_back();
                Node* parent = editor != nullptr ? editor->SelectedNode() : nullptr;
                if (editor != nullptr && editor->GetScene() != nullptr &&
                    parent == editor->GetScene()->Root()) {
                    parent = nullptr;
                }
                InstantiateDroppedAsset(ctx, rel, parent, false, Vec2{});
            }
            ImGui::EndDragDropTarget();
        }
    }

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
    if (!ImGui::Begin(ui::StableWindowTitle(tr("panel.file_system"), "panel_file_system").c_str())) {
        ImGui::End();
        return;
    }
    const float s = ctx.uiScale > 0.0f ? ctx.uiScale : 1.0f;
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
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float rowH = 27.0f * s;
    for (const auto& rel : files) {
        ImGui::PushID(rel.c_str());
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float rowW = std::max(40.0f * s, ImGui::GetContentRegionAvail().x);
        const bool selected = (ctx.selectedAssetPath == rel);
        const bool activated = ImGui::InvisibleButton("##fs_row", ImVec2(rowW, rowH));
        const bool hovered = ImGui::IsItemHovered();
        if (ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceNoDisableHover)) {
            ImGui::SetDragDropPayload("GE_ASSET_PATH", rel.c_str(), rel.size() + 1);
            ImGui::TextUnformatted(rel.c_str());
            ImGui::EndDragDropSource();
        }
        if (hovered) ImGui::SetTooltip("%s", rel.c_str());
        if (selected) {
            dl->AddRectFilled(p, ImVec2(p.x + rowW, p.y + rowH),
                              ui::ColorU32(ImVec4(GodotTheme::AccentColor().x, GodotTheme::AccentColor().y,
                                                  GodotTheme::AccentColor().z, 0.26f)),
                              4.0f * s);
        } else if (hovered) {
            dl->AddRectFilled(p, ImVec2(p.x + rowW, p.y + rowH),
                              ui::ColorU32(GodotTheme::PanelHeaderColor()), 4.0f * s);
        }
        const std::string ext = fs::Extension(rel);
        const ui::Icon icon = ext == ".gelua" ? ui::Icon::Script
                              : (ext == ".gescene" || ext == ".geprefab") ? ui::Icon::Scene
                              : ext == ".gebp" ? ui::Icon::Blueprint
                              : ext == ".geshader" ? ui::Icon::Shader
                              : (ext == ".png" || ext == ".jpg") ? ui::Icon::Image
                              : ext == ".ogg" || ext == ".wav" ? ui::Icon::Audio
                              : ui::Icon::File;
        const ImVec4 iconCol = ext == ".gelua" ? ImVec4(0.82f, 0.68f, 0.98f, 1.0f)
                               : (ext == ".gescene" || ext == ".geprefab") ? GodotTheme::AccentHover()
                               : ext == ".gebp" ? ImVec4(0.68f, 0.58f, 0.95f, 1.0f)
                               : GodotTheme::TextDimColor();
        ui::DrawIcon(dl, icon, ImVec2(p.x + 14.0f * s, p.y + rowH * 0.5f), 15.0f * s,
                     ui::ColorU32(iconCol));
        const std::string label = fs::FileName(rel);
        dl->AddText(ImVec2(p.x + 26.0f * s, p.y + (rowH - ImGui::GetFontSize()) * 0.5f),
                    ui::ColorU32(GodotTheme::TextColor()), label.c_str());
        if (activated) {
            ctx.selectedAssetPath = rel;
            if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && ext == ".gelua" &&
                ctx.openScriptFile) {
                ctx.openScriptFile(rel);
            }
            if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && ext == ".gebp" &&
                ctx.openBlueprintFile) {
                ctx.openBlueprintFile(rel);
            }
        }
        if (ImGui::BeginPopupContextItem("##fs_ctx")) {
            if (ext == ".gelua" && ctx.openScriptFile &&
                ImGui::MenuItem(tr("fm.open_script").c_str())) {
                ctx.openScriptFile(rel);
            }
            if (ext == ".gebp" && ctx.openBlueprintFile &&
                ImGui::MenuItem(tr("fm.open_blueprint").c_str())) {
                ctx.openBlueprintFile(rel);
            }
            if (ImGui::MenuItem(tr("fm.copy_path").c_str())) {
                ImGui::SetClipboardText(rel.c_str());
            }
            ImGui::EndPopup();
        }
        ImGui::PopID();
    }
    if (files.empty()) ImGui::TextDisabled("(%s)", tr("panel.file_system").c_str());
    ImGui::End();
}

void DrawInspectorPanel(EditorContext& ctx) {
    if (!ImGui::Begin(ui::StableWindowTitle(tr("panel.inspector"), "panel_inspector").c_str())) {
        ImGui::End();
        return;
    }
    SceneEditor* editor = ctx.sceneEditor;
    if (editor != nullptr) editor->ValidateSelection();
    Node* node = editor != nullptr ? editor->SelectedNode() : ctx.selectedNode;
    if (node == nullptr) {
        // Friendly empty state instead of a bare grey line floating at the top-left.
        const float s = ctx.uiScale > 0.0f ? ctx.uiScale : 1.0f;
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float w = std::max(80.0f * s, ImGui::GetContentRegionAvail().x);
        const float pad = 14.0f * s;
        const std::string title = tr("inspector.empty");
        const std::string hint = tr("inspector.empty_hint");
        const float iconSize = 22.0f * s;
        const float textX = pad + iconSize + 10.0f * s;
        const float textW = std::max(40.0f * s, w - textX - pad);
        const ImVec2 titleSize = ImGui::CalcTextSize(title.c_str());
        const ImVec2 hintSize = ImGui::CalcTextSize(hint.c_str(), nullptr, false, textW);
        const float cardH = pad + titleSize.y + 8.0f * s + hintSize.y + pad;
        dl->AddRectFilled(p, ImVec2(p.x + w, p.y + cardH),
                          ui::ColorU32(GodotTheme::PanelAltColor(), 0.75f), 10.0f * s);
        dl->AddRect(p, ImVec2(p.x + w, p.y + cardH),
                    ui::ColorU32(GodotTheme::BorderColor(), 0.9f), 10.0f * s, 0, 1.0f);
        ui::DrawIcon(dl, ui::Icon::Info,
                     ImVec2(p.x + pad + iconSize * 0.5f, p.y + pad + titleSize.y * 0.5f), iconSize,
                     ui::ColorU32(GodotTheme::AccentColor(), 0.9f));
        dl->AddText(ImVec2(p.x + textX, p.y + pad), ui::ColorU32(GodotTheme::TextColor()),
                    title.c_str());
        dl->AddText(ImGui::GetFont(), ImGui::GetFontSize(),
                    ImVec2(p.x + textX, p.y + pad + titleSize.y + 8.0f * s),
                    ui::ColorU32(GodotTheme::TextDimColor()), hint.c_str(), nullptr, textW);
        ImGui::Dummy(ImVec2(w, cardH));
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
        ImGui::TextColored(GodotTheme::AccentColor(), "%s", tr("inspector.transform").c_str());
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
    ImGui::TextColored(GodotTheme::AccentColor(), "%s (%d)", tr("inspector.components").c_str(),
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

// Header part of a raw log line: "[time][L][module][code]" (returns 0 when the line has no
// such prefix). Used to dim metadata and emphasize the actual message.
size_t LogHeaderEnd(const std::string& raw) {
    size_t pos = 0;
    int groups = 0;
    while (pos < raw.size() && raw[pos] == '[' && groups < 4) {
        const size_t close = raw.find(']', pos);
        if (close == std::string::npos) return 0;
        pos = close + 1;
        ++groups;
    }
    return groups == 4 ? pos : 0;
}

void DrawOutputPanel(EditorContext& ctx) {
    if (!ImGui::Begin(ui::StableWindowTitle(tr("panel.output"), "panel_output").c_str())) {
        ImGui::End();
        return;
    }
    static char filter[128] = "";
    const float s = ctx.uiScale > 0.0f ? ctx.uiScale : 1.0f;
    const std::string clearLabel = tr("output.clear");
    const float clearW =
        ImGui::CalcTextSize(clearLabel.c_str()).x + ImGui::GetFontSize() * 0.95f + 26.0f * s;
    if (ui::IconTextButton("out_clear", ui::Icon::Trash, clearLabel.c_str(),
                           ImVec2(clearW, 28.0f * s))) {
        ctx.ClearLogs();
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(std::min(180.0f * s, std::max(70.0f * s, ImGui::GetContentRegionAvail().x)));
    ImGui::InputTextWithHint("##filter", tr("output.filter").c_str(), filter, sizeof(filter));

    // Level filter chips: all / info / warn / error, plus an auto-scroll switch.
    static int s_levelFilter = 0; // 0 = all, 1 = info, 2 = warning, 3 = error
    static bool s_autoScroll = true;
    auto levelMatch = [](log::Level lv, int filterLevel) {
        switch (filterLevel) {
            case 1:
                return lv == log::Level::Info || lv == log::Level::Debug || lv == log::Level::Trace;
            case 2:
                return lv == log::Level::Warn;
            case 3:
                return lv >= log::Level::Error;
            default:
                return true;
        }
    };
    auto chip = [&](const char* id, const char* label, int value) {
        const bool active = (s_levelFilter == value);
        ImGui::PushStyleColor(ImGuiCol_Button,
                              active ? ImVec4(GodotTheme::AccentColor().x, GodotTheme::AccentColor().y,
                                              GodotTheme::AccentColor().z, 0.92f)
                                     : GodotTheme::PanelHeaderColor());
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, active ? GodotTheme::AccentHover()
                                                              : GodotTheme::HoverColor());
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, GodotTheme::AccentActive());
        ImGui::PushStyleColor(ImGuiCol_Text, active ? ImVec4(1, 1, 1, 1) : GodotTheme::TextColor());
        const float w = ImGui::CalcTextSize(label).x + 14.0f * s;
        const std::string fullLabel = std::string(label) + "##" + id;
        const bool clicked = ImGui::Button(fullLabel.c_str(), ImVec2(w, 26.0f * s));
        ImGui::PopStyleColor(4);
        return clicked;
    };
    ImGui::SameLine();
    if (chip("out_lv_all", tr("output.level_all").c_str(), 0)) s_levelFilter = 0;
    ImGui::SameLine();
    if (chip("out_lv_info", tr("output.level_info").c_str(), 1)) s_levelFilter = 1;
    ImGui::SameLine();
    if (chip("out_lv_warn", tr("output.level_warn").c_str(), 2)) s_levelFilter = 2;
    ImGui::SameLine();
    if (chip("out_lv_error", tr("output.level_error").c_str(), 3)) s_levelFilter = 3;
    ImGui::SameLine();
    ui::ToggleSwitch("out_autoscroll", tr("output.autoscroll").c_str(), &s_autoScroll);

    std::vector<LogRecord> snapshot;
    {
        std::lock_guard<std::mutex> lock(ctx.logMutex);
        snapshot = ctx.logs;
    }
    const std::string filterStr(filter);
    auto recordVisible = [&](const LogRecord& rec) {
        if (!levelMatch(rec.level, s_levelFilter)) return false;
        return filterStr.empty() || rec.raw.find(filterStr) != std::string::npos;
    };
    int shownCount = 0;
    for (const auto& rec : snapshot) {
        if (recordVisible(rec)) ++shownCount;
    }
    // Record count on the right of the toolbar makes "is the log empty?" obvious at a glance.
    {
        char countBuf[64];
        std::snprintf(countBuf, sizeof(countBuf), "%d / %d", shownCount,
                      static_cast<int>(snapshot.size()));
        const float tw = ImGui::CalcTextSize(countBuf).x;
        const float x = ImGui::GetWindowWidth() - tw - 12.0f * s;
        if (x > ImGui::GetCursorPosX() + 8.0f * s) {
            ImGui::SameLine();
            ImGui::SetCursorPosX(x);
            ImGui::TextDisabled("%s", countBuf);
        }
    }
    ImGui::Separator();

    ImGui::BeginChild("##output_scroll", ImVec2(0, 0), false, ImGuiWindowFlags_HorizontalScrollbar);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float rowH = ImGui::GetTextLineHeight() + 4.0f * s;
    for (size_t lineIndex = 0; lineIndex < snapshot.size(); ++lineIndex) {
        const auto& rec = snapshot[lineIndex];
        if (!recordVisible(rec)) continue;
        ImGui::PushID(static_cast<int>(lineIndex));
        ImVec4 color = GodotTheme::TextColor();
        if (rec.level >= log::Level::Error) color = GodotTheme::ErrorColor();
        else if (rec.level == log::Level::Warn) color = GodotTheme::WarnColor();
        else if (rec.level == log::Level::Debug || rec.level == log::Level::Trace) {
            color = GodotTheme::TextDimColor();
        }
        const size_t headerEnd = LogHeaderEnd(rec.raw);
        const std::string prefix = rec.raw.substr(0, headerEnd);
        const std::string message = rec.raw.substr(headerEnd);
        const float prefixW = headerEnd > 0 ? ImGui::CalcTextSize(prefix.c_str()).x : 0.0f;
        const float messageW = ImGui::CalcTextSize(message.c_str()).x;
        const float availW = ImGui::GetContentRegionAvail().x;
        const ImVec2 rowPos = ImGui::GetCursorScreenPos();
        const bool clicked = ImGui::Selectable("##output_row", false,
                                               ImGuiSelectableFlags_AllowDoubleClick,
                                               ImVec2(std::max(availW, prefixW + messageW + 8.0f * s),
                                                      rowH));
        const float textY = rowPos.y + 2.0f * s;
        if (headerEnd > 0) {
            dl->AddText(ImVec2(rowPos.x, textY), ui::ColorU32(GodotTheme::TextDimColor(), 0.80f),
                        prefix.c_str());
        }
        dl->AddText(ImVec2(rowPos.x + prefixW, textY), ui::ColorU32(color), message.c_str());

        ScriptErrorLocation loc;
        const bool jumpable = ctx.jumpToScriptLocation && ParseScriptErrorLocation(rec.raw, loc);
        if (jumpable && ImGui::IsItemHovered()) {
            ImGui::SetTooltip("%s (%s:%d)", tr("output.jump_hint").c_str(), loc.path.c_str(), loc.line);
        }
        if (jumpable && clicked && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
            ctx.jumpToScriptLocation(loc.path, loc.line, loc.message);
        }
        if (ImGui::BeginPopupContextItem("##output_ctx")) {
            if (ImGui::MenuItem(tr("output.send_to_ai").c_str(), nullptr, false,
                                ctx.aiRuntime != nullptr)) {
                SendLogToAi(ctx, rec.raw);
            }
            ImGui::EndPopup();
        }
        ImGui::PopID();
    }
    if (s_autoScroll && ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 20.0f) {
        ImGui::SetScrollHereY(1.0f);
    }
    ImGui::EndChild();
    ImGui::End();
}

void DrawDebuggerPanel(EditorContext& ctx) {
    if (!ImGui::Begin(ui::StableWindowTitle(tr("panel.debugger"), "panel_debugger").c_str())) {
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
    if (!ImGui::Begin(ui::StableWindowTitle(tr("panel.resources"), "panel_resources").c_str())) {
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

namespace {

std::string SearchLower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string SearchTrim(const std::string& line) {
    const size_t b = line.find_first_not_of(" \t\r\n");
    if (b == std::string::npos) return std::string();
    const size_t e = line.find_last_not_of(" \t\r\n");
    return line.substr(b, e - b + 1);
}

struct SearchHit {
    int kind = 0; // 0 node, 1 script line, 2 blueprint line, 3 asset path
    std::string title;
    std::string subtitle;
    std::string path;
    int line = 0;
    Uid uid;
    bool hasUid = false;
};

std::vector<SearchHit> BuildSearchIndex(const EditorContext& ctx, const std::string& queryLower) {
    std::vector<SearchHit> hits;
    if (queryLower.empty()) return hits;
    const size_t kMaxHits = 300;
    if (ctx.sceneEditor != nullptr) {
        Scene* scene = ctx.sceneEditor->GetScene();
        if (scene != nullptr && scene->Root() != nullptr) {
            std::function<void(Node*)> walk = [&](Node* node) {
                if (node == nullptr || hits.size() >= kMaxHits) return;
                if (node != scene->Root()) {
                    if (SearchLower(node->Name()).find(queryLower) != std::string::npos) {
                        SearchHit hit;
                        hit.kind = 0;
                        hit.title = node->Name();
                        hit.subtitle = tr("search.kind_node");
                        hit.uid = node->Id();
                        hit.hasUid = true;
                        hits.push_back(std::move(hit));
                    }
                }
                for (const auto& child : node->Children()) {
                    if (child) walk(child.get());
                }
            };
            walk(scene->Root());
        }
    }
    static const std::vector<std::string> kSearchExts = {
        ".gelua", ".gebp", ".gescene", ".geprefab", ".geshader", ".gemat", ".png", ".jpg", ".ogg", ".wav"};
    const std::string root = paths::ProjectRoot();
    const std::vector<std::string> assets = ListProjectAssetFiles(root, kSearchExts);
    for (const auto& rel : assets) {
        if (hits.size() >= kMaxHits) break;
        if (SearchLower(rel).find(queryLower) != std::string::npos) {
            SearchHit hit;
            hit.kind = 3;
            hit.title = fs::FileName(rel);
            hit.subtitle = rel;
            hit.path = rel;
            hits.push_back(std::move(hit));
        }
        const std::string ext = fs::Extension(rel);
        if (ext != ".gelua" && ext != ".gebp") continue;
        std::string text;
        if (!fs::ReadTextFile(fs::JoinPath(root, rel), text)) continue;
        int perFile = 0;
        int lineNo = 0;
        size_t pos = 0;
        while (pos <= text.size() && perFile < 20 && hits.size() < kMaxHits) {
            const size_t nl = text.find('\n', pos);
            std::string line =
                text.substr(pos, nl == std::string::npos ? std::string::npos : nl - pos);
            ++lineNo;
            if (SearchLower(line).find(queryLower) != std::string::npos) {
                std::string trimmed = SearchTrim(line);
                if (trimmed.size() > 96) trimmed = trimmed.substr(0, 92) + "...";
                SearchHit hit;
                hit.kind = (ext == ".gelua") ? 1 : 2;
                hit.title = trimmed;
                hit.subtitle = rel + ":" + std::to_string(lineNo);
                hit.path = rel;
                hit.line = lineNo;
                hits.push_back(std::move(hit));
                ++perFile;
            }
            if (nl == std::string::npos) break;
            pos = nl + 1;
        }
    }
    return hits;
}

} // namespace

void DrawSearchPanel(EditorContext& ctx) {
    const float s = ctx.uiScale > 0.0f ? ctx.uiScale : 1.0f;
    const bool wantFocus = ctx.focusSearchPanel;
    if (wantFocus) ImGui::SetNextWindowFocus();
    if (!ImGui::Begin(ui::StableWindowTitle(tr("panel.search"), "panel_search").c_str())) {
        ImGui::End();
        return;
    }
    static char query[128] = "";
    if (wantFocus) ImGui::SetKeyboardFocusHere();
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputTextWithHint("##search", tr("search.hint").c_str(), query, sizeof(query));
    if (ctx.focusSearchPanel) ctx.focusSearchPanel = false;

    std::string qLower = SearchLower(SearchTrim(query));
    static std::vector<SearchHit> s_hits;
    static std::string s_lastQuery;
    static double s_lastScan = -1000.0;
    const double now = ImGui::GetTime();
    if (qLower.empty()) {
        s_hits.clear();
        s_lastQuery.clear();
        ImGui::Spacing();
        ImGui::TextDisabled("%s", tr("search.empty_hint").c_str());
        ImGui::End();
        return;
    }
    if (qLower != s_lastQuery || now - s_lastScan > 2.5) {
        s_hits = BuildSearchIndex(ctx, qLower);
        s_lastQuery = qLower;
        s_lastScan = now;
    }
    ImGui::TextDisabled("%s: %d", tr("search.results").c_str(), static_cast<int>(s_hits.size()));
    ImGui::Separator();
    ImGui::BeginChild("##search_results", ImVec2(0, 0), false);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float rowH = 42.0f * s;
    const char* kindKeys[4] = {"search.kind_node", "search.kind_script", "search.kind_blueprint",
                               "search.kind_asset"};
    const ImVec4 kindColors[4] = {GodotTheme::AccentHover(),
                                  ImVec4(0.82f, 0.68f, 0.98f, 1.0f),
                                  ImVec4(0.68f, 0.58f, 0.95f, 1.0f),
                                  GodotTheme::SuccessColor()};
    for (size_t i = 0; i < s_hits.size(); ++i) {
        const SearchHit& hit = s_hits[i];
        ImGui::PushID(static_cast<int>(i));
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float availW = std::max(120.0f * s, ImGui::GetContentRegionAvail().x);
        const bool clicked = ImGui::InvisibleButton("##hit", ImVec2(availW, rowH));
        const bool hovered = ImGui::IsItemHovered();
        const bool activate = clicked && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
        if (hovered) {
            dl->AddRectFilled(p, ImVec2(p.x + availW, p.y + rowH), ui::ColorU32(GodotTheme::HoverColor()),
                              5.0f * s);
        }
        const int kind = std::clamp(hit.kind, 0, 3);
        const std::string badge = tr(kindKeys[kind]);
        const float badgeW = ImGui::CalcTextSize(badge.c_str()).x + 12.0f * s;
        const float badgeH = 17.0f * s;
        const float badgeY = p.y + (rowH - badgeH) * 0.5f;
        ImVec4 badgeBg = kindColors[kind];
        badgeBg.w = 0.20f;
        dl->AddRectFilled(ImVec2(p.x + 4.0f * s, badgeY),
                          ImVec2(p.x + 4.0f * s + badgeW, badgeY + badgeH), ui::ColorU32(badgeBg),
                          badgeH * 0.5f);
        dl->AddText(ImVec2(p.x + 10.0f * s, badgeY + (badgeH - ImGui::GetFontSize()) * 0.5f),
                    ui::ColorU32(kindColors[kind]), badge.c_str());
        const float textX = p.x + badgeW + 14.0f * s;
        const float textW = std::max(40.0f * s, p.x + availW - textX - 8.0f * s);
        const std::string title = ui::EllipsizeText(hit.title, textW);
        const std::string subtitle = ui::EllipsizeText(hit.subtitle, textW);
        dl->AddText(ImVec2(textX, p.y + 3.0f * s), ui::ColorU32(GodotTheme::TextColor()), title.c_str());
        dl->AddText(ImVec2(textX, p.y + 3.0f * s + ImGui::GetFontSize() + 2.0f * s),
                    ui::ColorU32(GodotTheme::TextDimColor()), subtitle.c_str());
        if (hovered) {
            if (hit.line > 0) {
                ImGui::SetTooltip("%s:%d\n%s", hit.path.c_str(), hit.line, tr("search.dblclick").c_str());
            } else {
                ImGui::SetTooltip("%s\n%s", hit.subtitle.c_str(), tr("search.dblclick").c_str());
            }
        }
        if (activate) {
            if (hit.kind == 0 && hit.hasUid && ctx.sceneEditor != nullptr) {
                Scene* scene = ctx.sceneEditor->GetScene();
                Node* node = scene != nullptr ? scene->FindNodeByUid(hit.uid) : nullptr;
                if (node != nullptr) {
                    ctx.sceneEditor->SelectSingle(node);
                    ctx.SetWorkspace(Workspace::Scene);
                    ctx.statusMessage = tr("search.jumped") + ": " + hit.title;
                }
            } else if (hit.kind == 1) {
                if (ctx.jumpToScriptLocation &&
                    ctx.jumpToScriptLocation(hit.path, hit.line, std::string())) {
                    ctx.statusMessage = tr("search.jumped") + ": " + hit.subtitle;
                } else if (ctx.openScriptFile) {
                    ctx.openScriptFile(hit.path);
                }
            } else if (hit.kind == 2) {
                if (ctx.openBlueprintFile) ctx.openBlueprintFile(hit.path);
                ctx.statusMessage = tr("search.jumped") + ": " + hit.subtitle;
            } else if (hit.kind == 3) {
                ctx.selectedAssetPath = hit.path;
                const std::string ext = fs::Extension(hit.path);
                if (ext == ".gelua" && ctx.openScriptFile) ctx.openScriptFile(hit.path);
                else if (ext == ".gebp" && ctx.openBlueprintFile) ctx.openBlueprintFile(hit.path);
                ctx.statusMessage = tr("search.jumped") + ": " + hit.path;
            }
        }
        ImGui::PopID();
    }
    if (s_hits.empty()) {
        ImGui::Spacing();
        ImGui::TextDisabled("%s", tr("search.no_results").c_str());
    }
    ImGui::EndChild();
    ImGui::End();
}

void DrawShortcutsWindow(EditorContext& ctx) {
    if (!ctx.showShortcutsWindow) return;
    ImGui::SetNextWindowSize(ImVec2(560, 520), ImGuiCond_FirstUseEver);
    if (ImGui::Begin(ui::StableWindowTitle(tr("shortcuts.title"), "window_shortcuts").c_str(), &ctx.showShortcutsWindow)) {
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
                const std::string contextKey = "shortcut.context." + sc.def.panel;
                const std::string& contextLabel =
                    I18n::Get().HasKey(contextKey) ? tr(contextKey) : sc.def.panel;
                ImGui::TextUnformatted(contextLabel.c_str());
                ImGui::TableSetColumnIndex(2);
                ImGui::TextUnformatted(sc.binding.ToString().c_str());
            }
            ImGui::EndTable();
        }
    }
    ImGui::End();
}

void DrawRecoveryDialog(EditorContext& ctx) {
    if (!ctx.showRecoveryDialog) return;
    static bool s_opened = false;
    const char* popupId = "##crash_recovery_modal";
    if (!s_opened) {
        ImGui::OpenPopup(popupId);
        s_opened = true;
    }
    const float s = ctx.uiScale > 0.0f ? ctx.uiScale : 1.0f;
    if (ImGui::BeginPopupModal(popupId, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextColored(GodotTheme::WarnColor(), "%s", tr("recovery.title").c_str());
        ImGui::Separator();
        ImGui::PushTextWrapPos(480.0f * s);
        ImGui::TextUnformatted(tr("recovery.message").c_str());
        ImGui::PopTextWrapPos();
        ImGui::Spacing();
        ImGui::TextDisabled("%s", ctx.recoveryAutosaveDir.c_str());
        ImGui::Spacing();
        if (ui::IconTextButton("recovery_restore", ui::Icon::Refresh, tr("recovery.restore").c_str(),
                               ImVec2(150.0f * s, 32.0f * s), false, true)) {
            const bool ok = ctx.recoverAutosave ? ctx.recoverAutosave(ctx.recoveryAutosaveDir) : false;
            ctx.statusMessage = ok ? tr("recovery.restored") : tr("recovery.failed");
            ctx.showRecoveryDialog = false;
            s_opened = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ui::IconTextButton("recovery_discard", ui::Icon::Trash, tr("recovery.discard").c_str(),
                               ImVec2(150.0f * s, 32.0f * s))) {
            ctx.showRecoveryDialog = false;
            s_opened = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    if (!ctx.showRecoveryDialog && !ImGui::IsPopupOpen(popupId)) s_opened = false;
}

void DrawEditorSettingsWindow(EditorContext& ctx) {
    if (!ctx.showEditorSettings) {
        if (ctx.shortcuts.IsCaptureMode()) ctx.shortcuts.SetCaptureMode(false);
        return;
    }
    const float s = ctx.uiScale > 0.0f ? ctx.uiScale : 1.0f;
    // Clamp the default size to the viewport so small screens (e.g. 1280x720) never clip the window.
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const float winW = std::min(720.0f * s, std::max(420.0f, vp->Size.x - 80.0f));
    const float winH = std::min(800.0f * s, std::max(360.0f, vp->Size.y - 100.0f));
    ImGui::SetNextWindowSize(ImVec2(winW, winH), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + (vp->Size.x - winW) * 0.5f, vp->Pos.y + (vp->Size.y - winH) * 0.5f),
                            ImGuiCond_FirstUseEver);
    if (!ImGui::Begin(ui::StableWindowTitle(tr("settings.title"), "window_settings").c_str(), &ctx.showEditorSettings)) {
        ImGui::End();
        return;
    }

    // ---- Appearance ----
    ImGui::TextColored(GodotTheme::AccentColor(), "%s", tr("settings.appearance").c_str());
    ImGui::Separator();
    static float s_scale = 1.0f;
    static bool s_scaleDragging = false;
    if (!s_scaleDragging) s_scale = ctx.uiScale > 0.0f ? ctx.uiScale : 1.0f;
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(tr("settings.ui_scale").c_str());
    ImGui::SameLine(170.0f * s);
    ImGui::SetNextItemWidth(260.0f * s);
    if (ImGui::SliderFloat("##ui_scale", &s_scale, 0.75f, 3.0f, "%.2fx")) s_scaleDragging = true;
    const bool scaleReleased = ImGui::IsItemDeactivatedAfterEdit();
    if (scaleReleased) {
        s_scaleDragging = false;
        if (ctx.applyUiScale) ctx.applyUiScale(s_scale);
    }
    ImGui::SameLine();
    ImGui::TextDisabled("%d%%", static_cast<int>(std::lround(s_scale * 100.0f)));

    bool light = GodotTheme::IsLightTheme();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(tr("settings.theme").c_str());
    ImGui::SameLine(170.0f * s);
    if (ui::ToggleSwitch("settings_light_theme", tr("settings.light_theme").c_str(), &light)) {
        GodotTheme::SetLightTheme(light);
        if (ctx.applyTheme) ctx.applyTheme();
    }
    ImGui::Spacing();

    // ---- Personalization: accent color + welcome tagline typewriter ----
    ImGui::TextColored(GodotTheme::AccentColor(), "%s", tr("settings.personalization").c_str());
    ImGui::Separator();
    {
        auto hexToRgb = [](const std::string& hex) -> ImVec4 {
            if (hex.size() != 6) return ImVec4(1.0f, 1.0f, 1.0f, 1.0f);
            const int r = static_cast<int>(std::strtol(hex.substr(0, 2).c_str(), nullptr, 16));
            const int g = static_cast<int>(std::strtol(hex.substr(2, 2).c_str(), nullptr, 16));
            const int b = static_cast<int>(std::strtol(hex.substr(4, 2).c_str(), nullptr, 16));
            return ImVec4(r / 255.0f, g / 255.0f, b / 255.0f, 1.0f);
        };
        struct AccentPreset {
            const char* hex;
            const char* nameKey;
        };
        static const AccentPreset kPresets[] = {
            {"4e88c7", "settings.accent.godot"},  {"36c9a8", "settings.accent.mint"},
            {"e06c9f", "settings.accent.sakura"}, {"e6a23c", "settings.accent.amber"},
            {"9a7ce6", "settings.accent.violet"}, {"e05a6a", "settings.accent.crimson"},
        };
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(tr("settings.accent_color").c_str());
        ImGui::SameLine(170.0f * s);
        const std::string currentHex = GodotTheme::AccentColorHex();
        const float swatch = 26.0f * s;
        for (size_t i = 0; i < sizeof(kPresets) / sizeof(kPresets[0]); ++i) {
            if (i > 0) ImGui::SameLine(0.0f, 8.0f * s);
            ImGui::PushID(static_cast<int>(i) + 100);
            const std::string hex = kPresets[i].hex;
            const ImVec4 rgb = hexToRgb(hex);
            const ImVec2 p = ImGui::GetCursorScreenPos();
            const ImVec2 sz(swatch, swatch);
            const bool clicked = ImGui::InvisibleButton("##swatch", sz);
            const bool hovered = ImGui::IsItemHovered();
            const bool selected = currentHex == hex;
            ImDrawList* dl = ImGui::GetWindowDrawList();
            const float rounding = swatch * 0.34f;
            dl->AddRectFilled(ImVec2(p.x + 1.0f * s, p.y + 2.0f * s),
                              ImVec2(p.x + sz.x + 1.0f * s, p.y + sz.y + 2.0f * s),
                              IM_COL32(0, 0, 0, 80), rounding);
            dl->AddRectFilled(p, ImVec2(p.x + sz.x, p.y + sz.y),
                              ImGui::ColorConvertFloat4ToU32(rgb), rounding);
            if (selected || hovered) {
                dl->AddRect(ImVec2(p.x - 1.5f * s, p.y - 1.5f * s),
                            ImVec2(p.x + sz.x + 1.5f * s, p.y + sz.y + 1.5f * s),
                            selected ? IM_COL32(255, 255, 255, 240) : IM_COL32(255, 255, 255, 120),
                            rounding + 2.0f, 0, 2.0f * s);
            }
            if (selected) {
                const ImVec2 c(p.x + sz.x * 0.5f, p.y + sz.y * 0.52f);
                dl->AddLine(ImVec2(c.x - 5.0f * s, c.y), ImVec2(c.x - 1.5f * s, c.y + 3.5f * s),
                            IM_COL32(255, 255, 255, 235), 2.0f * s);
                dl->AddLine(ImVec2(c.x - 1.5f * s, c.y + 3.5f * s),
                            ImVec2(c.x + 5.0f * s, c.y - 3.5f * s), IM_COL32(255, 255, 255, 235),
                            2.0f * s);
            }
            if (hovered) ImGui::SetTooltip("%s", tr(kPresets[i].nameKey).c_str());
            if (clicked) {
                GodotTheme::SetAccentColor(rgb);
                if (ctx.applyTheme) ctx.applyTheme();
            }
            ImGui::PopID();
        }
        ImGui::SameLine(0.0f, 14.0f * s);
        const ImVec4 cur = GodotTheme::AccentColor();
        float rgb[3] = {cur.x, cur.y, cur.z};
        if (ImGui::ColorEdit3("##accent_custom", rgb,
                              ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoLabel)) {
            GodotTheme::SetAccentColor(ImVec4(rgb[0], rgb[1], rgb[2], 1.0f));
            if (ctx.applyTheme) ctx.applyTheme();
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("settings.accent_custom").c_str());
        if (GodotTheme::HasAccentOverride()) {
            ImGui::SameLine();
            if (ImGui::SmallButton(tr("settings.accent_reset").c_str())) {
                GodotTheme::ClearAccentColor();
                if (ctx.applyTheme) ctx.applyTheme();
            }
        }
    }
    {
        const WelcomeTypewriterSettings tw = GetWelcomeTypewriterSettings();
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(tr("settings.typewriter").c_str());
        ImGui::SameLine(170.0f * s);
        bool enabled = tw.enabled;
        if (ui::ToggleSwitch("settings_welcome_typewriter",
                             tr("settings.typewriter_switch").c_str(), &enabled)) {
            SetWelcomeTypewriterSettings(enabled, tw.speed);
        }
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(tr("settings.typewriter_speed").c_str());
        ImGui::SameLine(170.0f * s);
        ImGui::BeginDisabled(!tw.enabled);
        static float s_typeSpeed = 1.0f;
        static bool s_typeSpeedDrag = false;
        if (!s_typeSpeedDrag) s_typeSpeed = tw.speed;
        ImGui::SetNextItemWidth(260.0f * s);
        if (ImGui::SliderFloat("##typewriter_speed", &s_typeSpeed, 0.5f, 2.5f, "%.2fx")) {
            s_typeSpeedDrag = true;
        }
        if (ImGui::IsItemDeactivatedAfterEdit()) {
            s_typeSpeedDrag = false;
            SetWelcomeTypewriterSettings(tw.enabled, s_typeSpeed);
        }
        ImGui::SameLine();
        ImGui::TextDisabled("%s", tr("settings.typewriter_speed_hint").c_str());
        ImGui::EndDisabled();
    }
    ImGui::Spacing();

    // ---- Shortcuts ----
    ImGui::TextColored(GodotTheme::AccentColor(), "%s", tr("settings.shortcuts").c_str());
    ImGui::Separator();
    static std::string s_captureId;
    const std::string settingsPath = fs::JoinPath(paths::ProjectRoot(), "user_settings.json");
    if (ImGui::Button(tr("settings.reset_shortcuts").c_str())) {
        ctx.shortcuts.ResetToDefaults();
        ctx.shortcuts.SaveToFile(settingsPath);
        s_captureId.clear();
    }
    if (!s_captureId.empty()) {
        ImGui::SameLine();
        ImGui::TextColored(GodotTheme::WarnColor(), "%s", tr("settings.capture_hint").c_str());
        ShortcutBinding pressed;
        bool cancel = false;
        if (ShortcutManager::PollPressedKey(pressed, cancel)) {
            ctx.shortcuts.Rebind(s_captureId, pressed);
            ctx.shortcuts.SaveToFile(settingsPath);
            ctx.statusMessage = tr("settings.rebound") + ": " + pressed.ToString();
            s_captureId.clear();
        } else if (cancel) {
            s_captureId.clear();
        }
    }
    ctx.shortcuts.SetCaptureMode(!s_captureId.empty());
    ImGui::Spacing();
    const std::vector<std::string> conflicts = ctx.shortcuts.FindConflicts();
    if (ImGui::BeginTable("##settings_shortcuts", 4,
                          ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY,
                          ImVec2(0.0f, std::max(120.0f * s, ImGui::GetContentRegionAvail().y)))) {
        ImGui::TableSetupColumn(tr("settings.shortcut_name").c_str(), ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn(tr("settings.shortcut_context").c_str(), ImGuiTableColumnFlags_WidthFixed, 82.0f * s);
        ImGui::TableSetupColumn(tr("settings.shortcut_key").c_str(), ImGuiTableColumnFlags_WidthFixed, 120.0f * s);
        ImGui::TableSetupColumn(tr("settings.shortcut_action").c_str(), ImGuiTableColumnFlags_WidthFixed, 100.0f * s);
        ImGui::TableHeadersRow();
        for (const auto& sc : ctx.shortcuts.All()) {
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            const bool conflict =
                std::find(conflicts.begin(), conflicts.end(), sc.def.id) != conflicts.end();
            if (sc.def.id == s_captureId) ImGui::PushStyleColor(ImGuiCol_Text, GodotTheme::WarnColor());
            else if (conflict) ImGui::PushStyleColor(ImGuiCol_Text, GodotTheme::ErrorColor());
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(sc.def.name.c_str());
            if (sc.def.id == s_captureId || conflict) ImGui::PopStyleColor();
            ImGui::TableSetColumnIndex(1);
            ImGui::AlignTextToFramePadding();
            ImGui::TextDisabled("%s", sc.def.panel.c_str());
            ImGui::TableSetColumnIndex(2);
            ImGui::AlignTextToFramePadding();
            if (sc.def.id == s_captureId) ImGui::TextColored(GodotTheme::WarnColor(), "...");
            else ImGui::TextUnformatted(sc.binding.ToString().c_str());
            ImGui::TableSetColumnIndex(3);
            ImGui::PushID(sc.def.id.c_str());
            if (ImGui::SmallButton(tr("settings.rebind").c_str())) {
                s_captureId = sc.def.id;
                ctx.shortcuts.SetCaptureMode(true);
            }
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    ImGui::End();
}

void DrawAboutWindow(EditorContext& ctx) {
    if (!ctx.showAboutWindow) return;
    ImGui::SetNextWindowSize(ImVec2(380, 150), ImGuiCond_FirstUseEver);
    if (ImGui::Begin(ui::StableWindowTitle(tr("about.title"), "window_about").c_str(), &ctx.showAboutWindow)) {
        ImGui::TextUnformatted(tr("about.version").c_str());
        ImGui::TextUnformatted(kEngineTagline);
    }
    ImGui::End();
}

void DrawProjectWizard(EditorContext& ctx) {
    if (!ctx.showProjectWizard) return;
    ImGui::SetNextWindowSize(ImVec2(580, 440), ImGuiCond_FirstUseEver);
    if (ImGui::Begin(ui::StableWindowTitle(tr("wizard.title"), "window_project_wizard").c_str(), &ctx.showProjectWizard)) {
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
