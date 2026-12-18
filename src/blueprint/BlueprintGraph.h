#pragma once

#include "blueprint/BlueprintTypes.h"

#include <deque>
#include <string>
#include <vector>

namespace ge {

// A pin on a blueprint node. Input data pins carry an editable literal value used when the
// pin is not connected to a link.
struct BlueprintPin {
    std::string name;
    PinType type = PinType::Float;
    BlueprintValue value; // literal / default value
    bool isExec() const { return type == PinType::Exec; }
};

struct BlueprintNode {
    std::string id;   // unique within the graph
    std::string type; // registered node type, e.g. "flow.branch"
    float x = 0.0f;   // editor canvas position
    float y = 0.0f;
    std::vector<BlueprintPin> inputs;
    std::vector<BlueprintPin> outputs;

    BlueprintPin* FindInput(const std::string& pinName);
    const BlueprintPin* FindInput(const std::string& pinName) const;
    BlueprintPin* FindOutput(const std::string& pinName);
    const BlueprintPin* FindOutput(const std::string& pinName) const;
};

struct BlueprintLink {
    std::string fromNode;
    std::string fromPin;
    std::string toNode;
    std::string toPin;
};

struct BlueprintVariable {
    std::string name;
    PinType type = PinType::Float;
    BlueprintValue defaultValue;
};

// Visual scripting graph: nodes, links and variables. Pure data layer (no editor dependency).
class BlueprintGraph {
public:
    BlueprintGraph() = default;
    explicit BlueprintGraph(std::string name) : m_name(std::move(name)) {}

    const std::string& Name() const { return m_name; }
    void SetName(const std::string& name) { m_name = name; }

    // ---- nodes ----
    BlueprintNode* AddNode(BlueprintNode node); // assigns an id when empty
    BlueprintNode* FindNode(const std::string& id);
    const BlueprintNode* FindNode(const std::string& id) const;
    bool RemoveNode(const std::string& id); // also removes attached links
    // NOTE: std::deque keeps pointers returned by AddNode/FindNode valid across other
    // node insertions/removals.
    const std::deque<BlueprintNode>& Nodes() const { return m_nodes; }
    std::deque<BlueprintNode>& NodesMutable() { return m_nodes; }

    // ---- links ----
    // Validates pin existence, type compatibility and duplicate links.
    bool AddLink(const BlueprintLink& link, std::string* outError = nullptr);
    bool RemoveLink(size_t index);
    const std::vector<BlueprintLink>& Links() const { return m_links; }
    std::vector<BlueprintLink>& LinksMutable() { return m_links; }
    int FindLinkIndex(const BlueprintLink& link) const;
    // All links leaving the given output pin.
    std::vector<BlueprintLink> LinksFrom(const std::string& nodeId, const std::string& outputPin) const;
    // First link entering the given input pin (nullptr if unconnected).
    const BlueprintLink* LinkInto(const std::string& nodeId, const std::string& inputPin) const;

    // ---- variables ----
    BlueprintVariable* AddVariable(BlueprintVariable var);
    BlueprintVariable* FindVariable(const std::string& name);
    const BlueprintVariable* FindVariable(const std::string& name) const;
    bool RemoveVariable(const std::string& name);
    const std::vector<BlueprintVariable>& Variables() const { return m_variables; }
    std::vector<BlueprintVariable>& VariablesMutable() { return m_variables; }

    // Checks that all links reference existing nodes/pins with compatible types.
    bool Validate(std::vector<std::string>* outIssues = nullptr) const;

private:
    std::string m_name = "Blueprint";
    std::deque<BlueprintNode> m_nodes;
    std::vector<BlueprintLink> m_links;
    std::vector<BlueprintVariable> m_variables;
    uint64_t m_nextNodeId = 1;
};

} // namespace ge
