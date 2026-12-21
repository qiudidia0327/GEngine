#include "editor/ai_facade/AiEditorFacade.h"

#if defined(GE_ENABLE_AI) && GE_ENABLE_AI

#include "ai/AiSafety.h"
#include "components/ComponentRegistry.h"
#include "editor/scene_editor/SceneEditor.h"
#include "editor/shell/EditorContext.h"
#include "editor/undo/UndoStack.h"
#include "log/Logger.h"
#include "platform/FileSystem.h"
#include "platform/Paths.h"
#include "scene/Node.h"
#include "scene/Scene.h"

#include <algorithm>
#include <cctype>
#include <sstream>

namespace ge::editor {

namespace {

std::string ToLowerAscii(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

bool IsAbsPath(const std::string& p) {
    return (p.size() >= 2 && p[1] == ':') || (!p.empty() && (p[0] == '/' || p[0] == '\\'));
}

bool ReadVec3(const nlohmann::json& value, Vec3& out) {
    if (!value.is_array() || value.size() != 3 || !value[0].is_number() || !value[1].is_number() ||
        !value[2].is_number()) {
        return false;
    }
    out = Vec3{value[0].get<float>(), value[1].get<float>(), value[2].get<float>()};
    return true;
}

// Undoable file write used for AI script.write proposals. Execute writes newText, Undo
// restores oldText (or removes the file when it did not exist before).
class AiFileWriteCommand : public ICommand {
public:
    AiFileWriteCommand(std::string absolutePath, std::string oldText, std::string newText,
                       bool existedBefore, std::function<void(const std::string&)> onChanged,
                       std::string name = "AI Write Script")
        : m_absPath(std::move(absolutePath)),
          m_oldText(std::move(oldText)),
          m_newText(std::move(newText)),
          m_existedBefore(existedBefore),
          m_onChanged(std::move(onChanged)),
          m_name(std::move(name)) {}

    void Execute() override {
        fs::CreateParentDirectories(m_absPath);
        fs::WriteTextFile(m_absPath, m_newText);
        Notify();
    }

    void Undo() override {
        if (m_existedBefore) {
            fs::CreateParentDirectories(m_absPath);
            fs::WriteTextFile(m_absPath, m_oldText);
        } else {
            fs::RemoveFile(m_absPath);
        }
        Notify();
    }

    std::string Name() const override { return m_name; }

private:
    void Notify() {
        if (m_onChanged) m_onChanged(m_absPath);
    }

    std::string m_absPath;
    std::string m_oldText;
    std::string m_newText;
    bool m_existedBefore = false;
    std::function<void(const std::string&)> m_onChanged;
    std::string m_name;
};

} // namespace

AiEditorFacade::AiEditorFacade(EditorContext* ctx, SceneEditor* sceneEditor,
                               std::function<std::string()> activeScriptProvider,
                               std::function<void(const std::string&)> onScriptApplied)
    : m_ctx(ctx),
      m_sceneEditor(sceneEditor),
      m_activeScriptProvider(std::move(activeScriptProvider)),
      m_onScriptApplied(std::move(onScriptApplied)) {}

std::string AiEditorFacade::DescribeSelection() const {
    if (m_sceneEditor == nullptr) return std::string();
    const std::vector<Node*> selected = m_sceneEditor->SelectedNodes();
    if (selected.empty()) return std::string();
    std::ostringstream os;
    for (Node* node : selected) {
        if (node == nullptr) continue;
        os << "- " << node->Name() << " [" << node->Id().ToString() << "]";
        if (!node->IsActiveSelf()) os << " (inactive)";
        if (!node->Kind().empty() && node->Kind() != "Node") os << " kind=" << node->Kind();
        const Vec3 p = node->Position();
        os << " pos=(" << p.x << "," << p.y << "," << p.z << ")";
        if (!node->ScriptPath().empty()) os << " script=" << node->ScriptPath();
        if (!node->PrefabPath().empty()) os << " prefab=" << node->PrefabPath();
        if (!node->Components().empty()) {
            os << " components=[";
            bool first = true;
            for (const auto& comp : node->Components()) {
                if (!comp) continue;
                if (!first) os << ",";
                os << comp->ClassName();
                first = false;
            }
            os << "]";
        }
        os << "\n";
    }
    return os.str();
}

std::vector<std::string> AiEditorFacade::SelectedNodeUids() const {
    std::vector<std::string> uids;
    if (m_sceneEditor == nullptr) return uids;
    for (Node* node : m_sceneEditor->SelectedNodes()) {
        if (node != nullptr) uids.push_back(node->Id().ToString());
    }
    return uids;
}

std::string AiEditorFacade::ActiveScriptPath() const {
    if (m_activeScriptProvider) {
        const std::string path = m_activeScriptProvider();
        if (!path.empty()) return path;
    }
    if (m_ctx != nullptr && !m_ctx->selectedAssetPath.empty() &&
        fs::Extension(m_ctx->selectedAssetPath) == ".gelua") {
        return m_ctx->selectedAssetPath;
    }
    return std::string();
}

void AiEditorFacade::OpenScript(const std::string& path) {
    if (m_ctx != nullptr && m_ctx->openScriptFile) (void)m_ctx->openScriptFile(path);
}

bool AiEditorFacade::ExecuteEditorAction(const std::string& action, std::string* outMessage) {
    if (m_ctx == nullptr) {
        if (outMessage != nullptr) *outMessage = "editor context is not available";
        return false;
    }
    if (action == "play") {
        m_ctx->Play();
        if (outMessage != nullptr) *outMessage = "Play mode started";
        return true;
    }
    if (action == "stop") {
        m_ctx->Stop();
        if (outMessage != nullptr) *outMessage = "Play mode stopped";
        return true;
    }
    if (outMessage != nullptr) *outMessage = "unknown editor action: " + action;
    return false;
}

bool AiEditorFacade::RunHeadlessTests(std::string* outOutput) {
    // Running the isolated test runner requires spawning a subprocess; the editor does not
    // expose that in-process. The tool reports a clear failure instead of blocking the UI.
    if (outOutput != nullptr) {
        *outOutput = "tests.run_headless requires the external scripts/run_tests_isolated.ps1 runner";
    }
    return false;
}

bool AiEditorFacade::ApplyProposal(const ge::ai::AiProposal& proposal, std::string* outMessage) {
    if (proposal.tool == "script.write") return ApplyScriptWrite(proposal, outMessage);
    if (proposal.tool == "scene.create_node") return ApplyCreateNode(proposal, outMessage);
    if (proposal.tool == "scene.set_property") return ApplySetProperty(proposal, outMessage);
    if (proposal.tool == "scene.add_component") return ApplyAddComponent(proposal, outMessage);
    if (proposal.tool == "scene.delete_node") return ApplyDeleteNode(proposal, outMessage);
    if (proposal.tool == "scene.remove_component") return ApplyRemoveComponent(proposal, outMessage);
    if (outMessage != nullptr) *outMessage = "unsupported proposal tool: " + proposal.tool;
    return false;
}

bool AiEditorFacade::RejectProposal(const ge::ai::AiProposal& proposal, std::string* outMessage) {
    if (outMessage != nullptr) *outMessage = "rejected proposal " + proposal.id;
    return true;
}

bool AiEditorFacade::ApplyScriptWrite(const ge::ai::AiProposal& proposal, std::string* outMessage) {
    const auto& payload = proposal.payload;
    if (m_ctx == nullptr || !payload.is_object() || !payload.contains("path") ||
        !payload["path"].is_string() || !payload.contains("content") ||
        !payload["content"].is_string()) {
        if (outMessage != nullptr) *outMessage = "invalid script.write proposal payload";
        return false;
    }
    const std::string rel = payload["path"].get<std::string>();
    if (ge::ai::IsSensitivePath(rel)) {
        if (outMessage != nullptr) *outMessage = "refusing to write a sensitive path: " + rel;
        return false;
    }
    const std::string root = fs::Normalize(fs::Absolute(paths::ProjectRoot()));
    const std::string abs = fs::Normalize(
        fs::Absolute(IsAbsPath(rel) ? rel : fs::JoinPath(root, rel)));
    const std::string absLower = ToLowerAscii(abs);
    const std::string rootLower = ToLowerAscii(root);
    if (absLower.size() <= rootLower.size() + 1 ||
        absLower.compare(0, rootLower.size(), rootLower) != 0 || absLower[rootLower.size()] != '/') {
        if (outMessage != nullptr) *outMessage = "refusing to write outside the project root: " + rel;
        return false;
    }

    std::string oldText;
    const bool existed = fs::IsRegularFile(abs);
    if (existed) fs::ReadTextFile(abs, oldText);
    const std::string newText = payload["content"].get<std::string>();
    fs::CreateParentDirectories(abs);
    if (!fs::WriteTextFile(abs, newText)) {
        if (outMessage != nullptr) *outMessage = "failed to write " + rel;
        return false;
    }
    m_ctx->undo.PushExecuted(std::make_unique<AiFileWriteCommand>(
        abs, oldText, newText, existed, m_onScriptApplied, "AI: write " + rel));
    if (m_onScriptApplied) m_onScriptApplied(abs);
    if (outMessage != nullptr) {
        *outMessage = std::string(existed ? "Overwrote " : "Created ") + rel + " (" +
                      std::to_string(newText.size()) + " bytes)";
    }
    return true;
}

bool AiEditorFacade::ApplyCreateNode(const ge::ai::AiProposal& proposal, std::string* outMessage) {
    if (m_sceneEditor == nullptr || m_sceneEditor->GetScene() == nullptr) {
        if (outMessage != nullptr) *outMessage = "scene editor is not available";
        return false;
    }
    if (!m_sceneEditor->IsEditable()) {
        if (outMessage != nullptr) *outMessage = "Play mode: scene editing is locked";
        return false;
    }
    const auto& payload = proposal.payload;
    if (!payload.is_object() || !payload.contains("name") || !payload["name"].is_string()) {
        if (outMessage != nullptr) *outMessage = "invalid scene.create_node payload";
        return false;
    }
    Scene* scene = m_sceneEditor->GetScene();
    Node* parent = scene->Root();
    if (payload.contains("parent_uid") && payload["parent_uid"].is_string() &&
        !payload["parent_uid"].get<std::string>().empty()) {
        parent = scene->FindNodeByUid(Uid(payload["parent_uid"].get<std::string>()));
        if (parent == nullptr) {
            if (outMessage != nullptr) *outMessage = "parent node no longer exists";
            return false;
        }
    }
    const std::string name = payload["name"].get<std::string>();
    Node* node = m_sceneEditor->AddNode(name, parent);
    if (node == nullptr) {
        if (outMessage != nullptr) *outMessage = "failed to create node '" + name + "'";
        return false;
    }
    if (payload.contains("position")) {
        Vec3 position;
        if (ReadVec3(payload["position"], position)) {
            Transform transform = node->LocalTransform();
            transform.position = position;
            m_sceneEditor->SetNodeTransform(node, transform, "AI: set position");
        }
    }
    if (payload.contains("script_path") && payload["script_path"].is_string()) {
        const std::string script = payload["script_path"].get<std::string>();
        if (!script.empty() && !ge::ai::IsSensitivePath(script)) {
            m_sceneEditor->SetNodeScriptPath(node, script);
        }
    }
    if (outMessage != nullptr) {
        *outMessage = "Created node '" + node->Name() + "' [" + node->Id().ToString() + "] under '" +
                      (parent != nullptr ? parent->Name() : std::string("?")) + "'";
    }
    return true;
}

bool AiEditorFacade::ApplySetProperty(const ge::ai::AiProposal& proposal, std::string* outMessage) {
    if (m_sceneEditor == nullptr || m_sceneEditor->GetScene() == nullptr) {
        if (outMessage != nullptr) *outMessage = "scene editor is not available";
        return false;
    }
    if (!m_sceneEditor->IsEditable()) {
        if (outMessage != nullptr) *outMessage = "Play mode: scene editing is locked";
        return false;
    }
    const auto& payload = proposal.payload;
    if (!payload.is_object() || !payload.contains("uid") || !payload["uid"].is_string() ||
        !payload.contains("property") || !payload["property"].is_string() ||
        !payload.contains("value")) {
        if (outMessage != nullptr) *outMessage = "invalid scene.set_property payload";
        return false;
    }
    Scene* scene = m_sceneEditor->GetScene();
    Node* node = scene->FindNodeByUid(Uid(payload["uid"].get<std::string>()));
    if (node == nullptr) {
        if (outMessage != nullptr) *outMessage = "node no longer exists";
        return false;
    }
    const std::string property = payload["property"].get<std::string>();
    const nlohmann::json& value = payload["value"];
    bool ok = false;
    if (property == "name" && value.is_string()) {
        ok = m_sceneEditor->RenameNode(node, value.get<std::string>());
    } else if ((property == "position" || property == "rotation" || property == "scale") &&
               value.is_array()) {
        Vec3 vec;
        if (ReadVec3(value, vec)) {
            Transform transform = node->LocalTransform();
            if (property == "position") transform.position = vec;
            else if (property == "rotation") transform.rotationEuler = vec;
            else transform.scale = vec;
            ok = m_sceneEditor->SetNodeTransform(node, transform, "AI: set " + property);
        }
    } else if (property == "active" && value.is_boolean()) {
        ok = m_sceneEditor->SetNodeActive(node, value.get<bool>());
    } else if (property == "script_path" && value.is_string()) {
        const std::string script = value.get<std::string>();
        if (!ge::ai::IsSensitivePath(script)) {
            ok = m_sceneEditor->SetNodeScriptPath(node, script);
        }
    }
    if (outMessage != nullptr) {
        *outMessage = ok ? ("Updated " + node->Name() + "." + property) : ("Failed to update node property " + property);
    }
    return ok;
}

bool AiEditorFacade::ApplyAddComponent(const ge::ai::AiProposal& proposal, std::string* outMessage) {
    if (m_sceneEditor == nullptr || m_sceneEditor->GetScene() == nullptr) {
        if (outMessage != nullptr) *outMessage = "scene editor is not available";
        return false;
    }
    if (!m_sceneEditor->IsEditable()) {
        if (outMessage != nullptr) *outMessage = "Play mode: scene editing is locked";
        return false;
    }
    const auto& payload = proposal.payload;
    if (!payload.is_object() || !payload.contains("uid") || !payload["uid"].is_string() ||
        !payload.contains("component") || !payload["component"].is_string()) {
        if (outMessage != nullptr) *outMessage = "invalid scene.add_component payload";
        return false;
    }
    Scene* scene = m_sceneEditor->GetScene();
    Node* node = scene->FindNodeByUid(Uid(payload["uid"].get<std::string>()));
    if (node == nullptr) {
        if (outMessage != nullptr) *outMessage = "node no longer exists";
        return false;
    }
    const std::string componentName = payload["component"].get<std::string>();
    if (!ComponentRegistry::Get().Has(componentName)) {
        if (outMessage != nullptr) *outMessage = "unknown component type: " + componentName;
        return false;
    }
    if (!m_sceneEditor->AddComponent(node, componentName)) {
        if (outMessage != nullptr) *outMessage = "failed to add component " + componentName;
        return false;
    }
    if (payload.contains("properties") && payload["properties"].is_object() &&
        !payload["properties"].empty()) {
        Component* added = nullptr;
        for (auto it = node->Components().rbegin(); it != node->Components().rend(); ++it) {
            if (it->get() != nullptr && (*it)->ClassName() == componentName) {
                added = it->get();
                break;
            }
        }
        if (added != nullptr) {
            const nlohmann::json before = ComponentRegistry::Get().ToJson(*added);
            nlohmann::json after = before;
            for (auto it = payload["properties"].begin(); it != payload["properties"].end(); ++it) {
                if (it.key() != "type") after[it.key()] = it.value();
            }
            if (ComponentRegistry::Get().ApplyJson(*added, after)) {
                SceneEditor::AfterComponentJsonApplied(*added);
                m_sceneEditor->ApplyComponentJson(node, added, before, after,
                                                  "AI: configure " + componentName);
            }
        }
    }
    if (outMessage != nullptr) {
        *outMessage = "Added " + componentName + " to '" + node->Name() + "'";
    }
    return true;
}

bool AiEditorFacade::ApplyDeleteNode(const ge::ai::AiProposal& proposal, std::string* outMessage) {
    if (m_sceneEditor == nullptr || m_sceneEditor->GetScene() == nullptr) {
        if (outMessage != nullptr) *outMessage = "scene editor is not available";
        return false;
    }
    if (!m_sceneEditor->IsEditable()) {
        if (outMessage != nullptr) *outMessage = "Play mode: scene editing is locked";
        return false;
    }
    const auto& payload = proposal.payload;
    if (!payload.is_object() || !payload.contains("uid") || !payload["uid"].is_string()) {
        if (outMessage != nullptr) *outMessage = "invalid scene.delete_node payload";
        return false;
    }
    Scene* scene = m_sceneEditor->GetScene();
    Node* node = scene->FindNodeByUid(Uid(payload["uid"].get<std::string>()));
    if (node == nullptr) {
        if (outMessage != nullptr) *outMessage = "node no longer exists";
        return false;
    }
    if (node == scene->Root() || node->Parent() == nullptr) {
        if (outMessage != nullptr) *outMessage = "the scene root node cannot be deleted";
        return false;
    }
    const std::string name = node->Name();
    if (!m_sceneEditor->RemoveNode(node)) {
        if (outMessage != nullptr) *outMessage = "failed to delete node '" + name + "'";
        return false;
    }
    if (outMessage != nullptr) *outMessage = "Deleted node '" + name + "' (undo with Ctrl+Z)";
    return true;
}

bool AiEditorFacade::ApplyRemoveComponent(const ge::ai::AiProposal& proposal,
                                          std::string* outMessage) {
    if (m_sceneEditor == nullptr || m_sceneEditor->GetScene() == nullptr) {
        if (outMessage != nullptr) *outMessage = "scene editor is not available";
        return false;
    }
    if (!m_sceneEditor->IsEditable()) {
        if (outMessage != nullptr) *outMessage = "Play mode: scene editing is locked";
        return false;
    }
    const auto& payload = proposal.payload;
    if (!payload.is_object() || !payload.contains("uid") || !payload["uid"].is_string() ||
        !payload.contains("component") || !payload["component"].is_string()) {
        if (outMessage != nullptr) *outMessage = "invalid scene.remove_component payload";
        return false;
    }
    Scene* scene = m_sceneEditor->GetScene();
    Node* node = scene->FindNodeByUid(Uid(payload["uid"].get<std::string>()));
    if (node == nullptr) {
        if (outMessage != nullptr) *outMessage = "node no longer exists";
        return false;
    }
    const std::string componentName = payload["component"].get<std::string>();
    Component* target = nullptr;
    for (auto it = node->Components().rbegin(); it != node->Components().rend(); ++it) {
        if (it->get() != nullptr && (*it)->ClassName() == componentName) {
            target = it->get();
            break;
        }
    }
    if (target == nullptr) {
        if (outMessage != nullptr) *outMessage = "node '" + node->Name() + "' has no " + componentName;
        return false;
    }
    const std::string nodeName = node->Name();
    if (!m_sceneEditor->RemoveComponent(node, target)) {
        if (outMessage != nullptr) *outMessage = "failed to remove component " + componentName;
        return false;
    }
    if (outMessage != nullptr) {
        *outMessage = "Removed " + componentName + " from '" + nodeName + "' (undo with Ctrl+Z)";
    }
    return true;
}

} // namespace ge::editor

#endif
