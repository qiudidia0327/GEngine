#include "editor/blueprint_editor/BlueprintEditor.h"

#include "blueprint/BlueprintNodeRegistry.h"
#include "blueprint/BlueprintSerializer.h"
#include "blueprint/BlueprintVM.h"
#include "core/ErrorCode.h"
#include "editor/i18n/I18n.h"
#include "log/Logger.h"
#include "platform/FileSystem.h"
#include "platform/Paths.h"

#include <algorithm>
#include <cmath>

namespace ge {

namespace {

class AddNodeCommand : public ICommand {
public:
    AddNodeCommand(BlueprintGraph* graph, BlueprintNode node)
        : m_graph(graph), m_node(std::move(node)) {}
    void Execute() override {
        const std::string wantedId = m_node.id;
        BlueprintNode* added = m_graph->AddNode(m_node);
        if (added != nullptr) m_node.id = added->id; // remember generated id for undo/redo
        (void)wantedId;
    }
    void Undo() override {
        if (!m_node.id.empty()) m_graph->RemoveNode(m_node.id);
    }
    std::string Name() const override { return "Add Blueprint Node"; }

private:
    BlueprintGraph* m_graph;
    BlueprintNode m_node;
};

class RemoveNodeCommand : public ICommand {
public:
    RemoveNodeCommand(BlueprintGraph* graph, std::string id)
        : m_graph(graph), m_id(std::move(id)) {}
    void Execute() override {
        m_removedNode.reset();
        m_removedLinks.clear();
        const BlueprintNode* node = m_graph->FindNode(m_id);
        if (node == nullptr) return;
        m_removedNode = *node;
        for (const auto& l : m_graph->Links()) {
            if (l.fromNode == m_id || l.toNode == m_id) m_removedLinks.push_back(l);
        }
        m_graph->RemoveNode(m_id);
    }
    void Undo() override {
        if (!m_removedNode.has_value()) return;
        m_graph->AddNode(*m_removedNode);
        for (const auto& l : m_removedLinks) m_graph->AddLink(l);
    }
    std::string Name() const override { return "Remove Blueprint Node"; }

private:
    BlueprintGraph* m_graph;
    std::string m_id;
    std::optional<BlueprintNode> m_removedNode;
    std::vector<BlueprintLink> m_removedLinks;
};

class AddLinkCommand : public ICommand {
public:
    AddLinkCommand(BlueprintGraph* graph, BlueprintLink link)
        : m_graph(graph), m_link(std::move(link)) {}
    void Execute() override { m_graph->AddLink(m_link); }
    void Undo() override {
        const int idx = m_graph->FindLinkIndex(m_link);
        if (idx >= 0) m_graph->RemoveLink(static_cast<size_t>(idx));
    }
    std::string Name() const override { return "Connect Blueprint Pins"; }

private:
    BlueprintGraph* m_graph;
    BlueprintLink m_link;
};

class RemoveLinkCommand : public ICommand {
public:
    RemoveLinkCommand(BlueprintGraph* graph, BlueprintLink link)
        : m_graph(graph), m_link(std::move(link)) {}
    void Execute() override {
        const int idx = m_graph->FindLinkIndex(m_link);
        if (idx >= 0) m_graph->RemoveLink(static_cast<size_t>(idx));
    }
    void Undo() override { m_graph->AddLink(m_link); }
    std::string Name() const override { return "Disconnect Blueprint Pins"; }

private:
    BlueprintGraph* m_graph;
    BlueprintLink m_link;
};

class SetPinValueCommand : public ICommand {
public:
    SetPinValueCommand(BlueprintGraph* graph, std::string nodeId, std::string pinName,
                       BlueprintValue value)
        : m_graph(graph), m_nodeId(std::move(nodeId)), m_pinName(std::move(pinName)),
          m_newValue(std::move(value)) {}
    void Execute() override { Apply(m_newValue, true); }
    void Undo() override { Apply(m_oldValue, false); }
    std::string Name() const override { return "Edit Blueprint Pin"; }

private:
    void Apply(const BlueprintValue& value, bool captureOld) {
        BlueprintNode* node = m_graph->FindNode(m_nodeId);
        if (node == nullptr) return;
        BlueprintPin* pin = node->FindInput(m_pinName);
        if (pin == nullptr) return;
        if (captureOld) m_oldValue = pin->value;
        pin->value = pin->type == PinType::Any ? value : CoerceValue(value, pin->type);
    }
    BlueprintGraph* m_graph;
    std::string m_nodeId;
    std::string m_pinName;
    BlueprintValue m_newValue;
    BlueprintValue m_oldValue;
};

class MoveNodeCommand : public ICommand {
public:
    MoveNodeCommand(BlueprintGraph* graph, std::string nodeId, float oldX, float oldY, float newX,
                    float newY)
        : m_graph(graph), m_nodeId(std::move(nodeId)), m_oldX(oldX), m_oldY(oldY), m_newX(newX),
          m_newY(newY) {}
    void Execute() override { Set(m_newX, m_newY); }
    void Undo() override { Set(m_oldX, m_oldY); }
    std::string Name() const override { return "Move Blueprint Node"; }

private:
    void Set(float x, float y) {
        BlueprintNode* node = m_graph->FindNode(m_nodeId);
        if (node != nullptr) {
            node->x = x;
            node->y = y;
        }
    }
    BlueprintGraph* m_graph;
    std::string m_nodeId;
    float m_oldX, m_oldY, m_newX, m_newY;
};

class AddVariableCommand : public ICommand {
public:
    AddVariableCommand(BlueprintGraph* graph, BlueprintVariable var)
        : m_graph(graph), m_var(std::move(var)) {}
    void Execute() override { m_graph->AddVariable(m_var); }
    void Undo() override { m_graph->RemoveVariable(m_var.name); }
    std::string Name() const override { return "Add Blueprint Variable"; }

private:
    BlueprintGraph* m_graph;
    BlueprintVariable m_var;
};

class RemoveVariableCommand : public ICommand {
public:
    RemoveVariableCommand(BlueprintGraph* graph, std::string name)
        : m_graph(graph), m_name(std::move(name)) {}
    void Execute() override {
        if (const BlueprintVariable* var = m_graph->FindVariable(m_name)) {
            m_removed = *var;
            m_graph->RemoveVariable(m_name);
        }
    }
    void Undo() override {
        if (m_removed.has_value()) m_graph->AddVariable(*m_removed);
    }
    std::string Name() const override { return "Remove Blueprint Variable"; }

private:
    BlueprintGraph* m_graph;
    std::string m_name;
    std::optional<BlueprintVariable> m_removed;
};

class ReplaceGraphCommand : public ICommand {
public:
    ReplaceGraphCommand(BlueprintGraph* graph, BlueprintGraph before, BlueprintGraph after)
        : m_graph(graph), m_before(std::move(before)), m_after(std::move(after)) {}
    void Execute() override { *m_graph = m_after; }
    void Undo() override { *m_graph = m_before; }
    std::string Name() const override { return "Insert Blueprint Template"; }

private:
    BlueprintGraph* m_graph;
    BlueprintGraph m_before;
    BlueprintGraph m_after;
};

} // namespace

BlueprintEditor::BlueprintEditor() = default;

void BlueprintEditor::SetGraph(BlueprintGraph graph) {
    m_graph = std::move(graph);
    ClearSelection();
    m_selectedComment = -1;
    m_dirty = false;
    Undo().Clear();
}

void BlueprintEditor::NewGraph(const std::string& name) {
    m_graph = BlueprintGraph(name);
    m_filePath.clear();
    m_dirty = false;
    ClearSelection();
    m_comments.clear();
    m_selectedComment = -1;
    m_panX = 0.0f;
    m_panY = 0.0f;
    m_zoom = 1.0f;
    m_spawnCounter = 0;
    m_linkDragging = false;
    m_previewLog.clear();
    Undo().Clear();
}

const std::vector<BlueprintEditor::PresetInfo>& BlueprintEditor::Presets() {
    static const std::vector<PresetInfo> kPresets = {
        {"hello", "bp.tpl.hello", "bp.tpl.hello_desc"},
        {"wasd", "bp.tpl.wasd", "bp.tpl.wasd_desc"},
        {"spawn", "bp.tpl.spawn", "bp.tpl.spawn_desc"},
        {"toggle", "bp.tpl.toggle", "bp.tpl.toggle_desc"},
    };
    return kPresets;
}

bool BlueprintEditor::InsertPreset(const std::string& presetId, float originX, float originY) {
    const BlueprintNodeRegistry& reg = BlueprintNodeRegistry::Get();
    if (!reg.Has("flow.update") || !reg.Has("scene.translate_node")) return false;
    BlueprintGraph before = m_graph;
    const float ox = originX;
    const float oy = originY;
    auto add = [&](const char* type, float dx, float dy) -> BlueprintNode* {
        if (!reg.Has(type)) return nullptr;
        BlueprintNode node = reg.MakeNode(type, ox + dx, oy + dy);
        return m_graph.AddNode(std::move(node));
    };
    auto setPin = [](BlueprintNode* n, const char* pin, const BlueprintValue& v) {
        if (n == nullptr) return;
        BlueprintPin* p = n->FindInput(pin);
        if (p == nullptr) return;
        p->value = p->type == PinType::Any ? v : CoerceValue(v, p->type);
    };
    auto link = [&](BlueprintNode* a, const char* ap, BlueprintNode* b, const char* bp) {
        if (a == nullptr || b == nullptr) return;
        BlueprintLink l;
        l.fromNode = a->id;
        l.fromPin = ap;
        l.toNode = b->id;
        l.toPin = bp;
        m_graph.AddLink(l);
    };

    std::string selectedId;
    if (presetId == "hello") {
        BlueprintNode* start = add("flow.start", 0.0f, 0.0f);
        BlueprintNode* print = add("debug.print", 300.0f, 20.0f);
        setPin(print, "message", BlueprintValue::String("Hello GEngine!"));
        link(start, "then", print, "exec");
        selectedId = print != nullptr ? print->id : std::string();
    } else if (presetId == "wasd") {
        BlueprintNode* upd = add("flow.update", 40.0f, 60.0f);
        struct MoveKey { const char* key; float dx; float dy; };
        const MoveKey keys[] = {{"D", 0.14f, 0.0f}, {"A", -0.14f, 0.0f},
                                {"W", 0.0f, 0.14f}, {"S", 0.0f, -0.14f}};
        BlueprintNode* prevExecNode = upd;
        const char* prevExecPin = "then";
        std::vector<BlueprintNode*> branches;
        for (int i = 0; i < 4; ++i) {
            const float row = 60.0f + static_cast<float>(i) * 190.0f;
            BlueprintNode* kd = add("input.key_down", 260.0f, row + 80.0f);
            setPin(kd, "key", BlueprintValue::String(keys[i].key));
            BlueprintNode* br = add("flow.branch", 520.0f, row);
            BlueprintNode* mv = add("scene.translate_node", 800.0f, row);
            setPin(mv, "node", BlueprintValue::String("Player"));
            setPin(mv, "dx", BlueprintValue::Float(keys[i].dx));
            setPin(mv, "dy", BlueprintValue::Float(keys[i].dy));
            link(kd, "result", br, "condition");
            link(br, "true", mv, "exec");
            link(prevExecNode, prevExecPin, br, "exec");
            branches.push_back(br);
            prevExecNode = mv;
            prevExecPin = "then";
            selectedId = mv != nullptr ? mv->id : selectedId;
        }
        // Fall-through chain: when a key is not held, check the next key next.
        for (size_t i = 0; i + 1 < branches.size(); ++i) {
            link(branches[i], "false", branches[i + 1], "exec");
        }
    } else if (presetId == "spawn") {
        BlueprintNode* upd = add("flow.update", 40.0f, 60.0f);
        BlueprintNode* kp = add("input.key_pressed", 40.0f, 250.0f);
        setPin(kp, "key", BlueprintValue::String("Space"));
        BlueprintNode* br = add("flow.branch", 280.0f, 60.0f);
        BlueprintNode* inst = add("scene.instantiate", 560.0f, 60.0f);
        setPin(inst, "prefab", BlueprintValue::String("assets/prefabs/coin.geprefab"));
        BlueprintNode* pos = add("const.vec2", 560.0f, 230.0f);
        setPin(pos, "value", BlueprintValue::Vec2Value(Vec2{0.0f, 1.0f}));
        BlueprintNode* print = add("debug.print", 860.0f, 60.0f);
        link(upd, "then", br, "exec");
        link(kp, "result", br, "condition");
        link(br, "true", inst, "exec");
        link(pos, "value", inst, "position");
        link(inst, "then", print, "exec");
        link(inst, "spawned", print, "message");
        selectedId = inst != nullptr ? inst->id : std::string();
    } else if (presetId == "toggle") {
        BlueprintNode* upd = add("flow.update", 40.0f, 60.0f);
        BlueprintNode* kp = add("input.key_pressed", 40.0f, 250.0f);
        setPin(kp, "key", BlueprintValue::String("H"));
        BlueprintNode* br = add("flow.branch", 280.0f, 60.0f);
        BlueprintNode* isActive = add("scene.is_active", 280.0f, 230.0f);
        setPin(isActive, "node", BlueprintValue::String("Door"));
        BlueprintNode* notNode = add("logic.not", 520.0f, 250.0f);
        BlueprintNode* setActive = add("scene.set_active", 780.0f, 60.0f);
        setPin(setActive, "node", BlueprintValue::String("Door"));
        link(upd, "then", br, "exec");
        link(kp, "result", br, "condition");
        link(br, "true", setActive, "exec");
        link(isActive, "result", notNode, "a");
        link(notNode, "result", setActive, "active");
        selectedId = setActive != nullptr ? setActive->id : std::string();
    } else {
        return false;
    }

    if (selectedId.empty()) {
        m_graph = std::move(before);
        return false;
    }
    BlueprintGraph after = m_graph;
    Undo().Push(std::make_unique<ReplaceGraphCommand>(&m_graph, std::move(before), std::move(after)));
    m_dirty = true;
    SelectNode(selectedId);
    return true;
}

bool BlueprintEditor::LoadFromFile(const std::string& path) {
    BlueprintGraph loaded;
    ErrorCode err = ErrorCode::Ok;
    if (!BlueprintSerializer::LoadFromFile(loaded, path, &err)) return false;
    m_graph = std::move(loaded);
    m_filePath = path;
    m_dirty = false;
    ClearSelection();
    m_selectedComment = -1;
    m_panX = 0.0f;
    m_panY = 0.0f;
    m_zoom = 1.0f;
    m_spawnCounter = 0;
    m_linkDragging = false;
    m_previewLog.clear();
    Undo().Clear();
    return true;
}

bool BlueprintEditor::SaveToFile(const std::string& path) {
    std::string target = path;
    if (target.empty()) target = m_filePath;
    if (target.empty()) {
        target = fs::JoinPath(paths::ProjectRoot(), "assets/blueprints/" + m_graph.Name() + ".gebp");
        fs::CreateParentDirectories(target);
    }
    ErrorCode err = ErrorCode::Ok;
    if (!BlueprintSerializer::SaveToFile(m_graph, target, &err)) return false;
    m_filePath = target;
    m_dirty = false;
    return true;
}

void BlueprintEditor::SnapPosition(float& x, float& y) {
    x = std::round(x / kGridSize) * kGridSize;
    y = std::round(y / kGridSize) * kGridSize;
}

void BlueprintEditor::ToggleNodeSelection(const std::string& id) {
    if (id.empty()) return;
    auto it = std::find(m_selectedIds.begin(), m_selectedIds.end(), id);
    if (it == m_selectedIds.end()) {
        m_selectedIds.push_back(id);
    } else {
        m_selectedIds.erase(it);
    }
    // Primary selection = last selected id (kept valid).
    m_selectedId = m_selectedIds.empty() ? std::string() : m_selectedIds.back();
}

bool BlueprintEditor::IsNodeSelected(const std::string& id) const {
    return std::find(m_selectedIds.begin(), m_selectedIds.end(), id) != m_selectedIds.end();
}

bool BlueprintEditor::DuplicateSelected() {
    if (m_selectedIds.empty() && !m_selectedId.empty()) m_selectedIds.push_back(m_selectedId);
    std::vector<std::string> newIds;
    for (const std::string& id : m_selectedIds) {
        const BlueprintNode* node = m_graph.FindNode(id);
        if (node == nullptr) continue;
        BlueprintNode copy = *node;
        copy.id.clear(); // new unique id assigned by the graph
        copy.x += 32.0f;
        copy.y += 32.0f;
        SnapPosition(copy.x, copy.y);
        Undo().Push(std::make_unique<AddNodeCommand>(&m_graph, copy));
        newIds.push_back(m_graph.Nodes().back().id);
    }
    if (newIds.empty()) return false;
    m_dirty = true;
    m_selectedIds = newIds;
    m_selectedId = newIds.back();
    return true;
}

void BlueprintEditor::AddComment(float x, float y) {
    Comment c;
    c.text = editor::tr("bp.comment_default");
    c.x = x;
    c.y = y;
    m_comments.push_back(c);
    m_selectedComment = static_cast<int>(m_comments.size()) - 1;
    m_selectedId.clear();
    m_selectedIds.clear();
}

BlueprintNode* BlueprintEditor::AddNode(const std::string& type, float x, float y) {
    const BlueprintNodeRegistry& registry = BlueprintNodeRegistry::Get();
    if (!registry.Has(type)) {
        GE_WARNF("blueprint", ErrorCode::BlueprintNodeUnknown,
                 "Cannot add unknown blueprint node type '%s'", type.c_str());
        return nullptr;
    }
    SnapPosition(x, y);
    BlueprintNode node = registry.MakeNode(type, x, y);
    auto cmd = std::make_unique<AddNodeCommand>(&m_graph, node);
    cmd->Execute();
    const std::string newId = m_graph.Nodes().back().id;
    Undo().PushExecuted(std::move(cmd));
    m_dirty = true;
    m_selectedId = newId;
    return m_graph.FindNode(newId);
}

bool BlueprintEditor::RemoveNode(const std::string& id) {
    if (m_graph.FindNode(id) == nullptr) return false;
    Undo().Push(std::make_unique<RemoveNodeCommand>(&m_graph, id));
    m_selectedIds.erase(std::remove(m_selectedIds.begin(), m_selectedIds.end(), id),
                        m_selectedIds.end());
    if (m_selectedId == id) {
        m_selectedId = m_selectedIds.empty() ? std::string() : m_selectedIds.back();
    }
    m_dirty = true;
    return true;
}

bool BlueprintEditor::AddLink(const BlueprintLink& link) {
    // Validate before creating a command so invalid links never pollute the undo stack.
    std::string why;
    if (!m_graph.AddLink(link, &why)) {
        GE_WARNF("blueprint", ErrorCode::BlueprintLinkInvalid, "Cannot connect pins: %s",
                 why.c_str());
        return false;
    }
    // Preview add succeeded: undo it and replay through the command for proper undo support.
    const int idx = m_graph.FindLinkIndex(link);
    if (idx >= 0) m_graph.RemoveLink(static_cast<size_t>(idx));
    Undo().Push(std::make_unique<AddLinkCommand>(&m_graph, link));
    m_dirty = true;
    return true;
}

bool BlueprintEditor::SetNodePosition(const std::string& id, float x, float y) {
    BlueprintNode* node = m_graph.FindNode(id);
    if (node == nullptr) return false;
    if (node->x == x && node->y == y) return true;
    Undo().Push(std::make_unique<MoveNodeCommand>(&m_graph, id, node->x, node->y, x, y));
    m_dirty = true;
    return true;
}

bool BlueprintEditor::RemoveLink(const BlueprintLink& link) {
    if (m_graph.FindLinkIndex(link) < 0) return false;
    Undo().Push(std::make_unique<RemoveLinkCommand>(&m_graph, link));
    m_dirty = true;
    return true;
}

bool BlueprintEditor::SetPinValue(const std::string& nodeId, const std::string& pinName,
                                  const BlueprintValue& value) {
    BlueprintNode* node = m_graph.FindNode(nodeId);
    if (node == nullptr) return false;
    const BlueprintPin* pin = node->FindInput(pinName);
    if (pin == nullptr || pin->isExec()) return false;
    if (pin->value == value) return true;
    Undo().Push(std::make_unique<SetPinValueCommand>(&m_graph, nodeId, pinName, value));
    m_dirty = true;
    return true;
}

bool BlueprintEditor::AddVariable(const std::string& name, PinType type,
                                  const BlueprintValue& defaultValue) {
    if (name.empty()) return false;
    BlueprintVariable var;
    var.name = name;
    var.type = type;
    var.defaultValue = CoerceValue(defaultValue, type);
    Undo().Push(std::make_unique<AddVariableCommand>(&m_graph, var));
    m_dirty = true;
    return true;
}

bool BlueprintEditor::RemoveVariable(const std::string& name) {
    if (m_graph.FindVariable(name) == nullptr) return false;
    Undo().Push(std::make_unique<RemoveVariableCommand>(&m_graph, name));
    m_dirty = true;
    return true;
}

bool BlueprintEditor::CopySelected() {
    const BlueprintNode* node = m_graph.FindNode(m_selectedId);
    if (node == nullptr) return false;
    m_clipboard = *node;
    return true;
}

bool BlueprintEditor::Paste(float offsetX, float offsetY) {
    if (!m_clipboard.has_value()) return false;
    BlueprintNode copy = *m_clipboard;
    copy.id.clear(); // new unique id assigned by the graph
    copy.x += offsetX;
    copy.y += offsetY;
    SnapPosition(copy.x, copy.y);
    Undo().Push(std::make_unique<AddNodeCommand>(&m_graph, copy));
    const std::string newId = m_graph.Nodes().back().id;
    SelectNode(newId);
    // Keep pasting cascaded for repeated Ctrl+V.
    m_clipboard->x += offsetX;
    m_clipboard->y += offsetY;
    m_dirty = true;
    return true;
}

void BlueprintEditor::RunPreview() {
    BlueprintVM vm;
    BlueprintVM* vmPtr = &vm;
    vm.Start(m_graph);
    // Flush delays deterministically so preview shows the full flow result.
    for (int i = 0; i < 60 && vm.PendingDelayCount() > 0; ++i) vmPtr->Update(0.1f);
    m_previewLog = vm.PrintLog();
}

} // namespace ge
