#include "blueprint/BlueprintGraph.h"

#include "blueprint/BlueprintNodeRegistry.h"

#include <algorithm>
#include <cstdio>

namespace ge {

BlueprintPin* BlueprintNode::FindInput(const std::string& pinName) {
    for (auto& p : inputs) {
        if (p.name == pinName) return &p;
    }
    return nullptr;
}

const BlueprintPin* BlueprintNode::FindInput(const std::string& pinName) const {
    for (const auto& p : inputs) {
        if (p.name == pinName) return &p;
    }
    return nullptr;
}

BlueprintPin* BlueprintNode::FindOutput(const std::string& pinName) {
    for (auto& p : outputs) {
        if (p.name == pinName) return &p;
    }
    return nullptr;
}

const BlueprintPin* BlueprintNode::FindOutput(const std::string& pinName) const {
    for (const auto& p : outputs) {
        if (p.name == pinName) return &p;
    }
    return nullptr;
}

// ---------------------------------------------------------------------------
// BlueprintGraph
// ---------------------------------------------------------------------------
BlueprintNode* BlueprintGraph::AddNode(BlueprintNode node) {
    if (node.id.empty()) {
        char buf[32];
        for (;;) {
            std::snprintf(buf, sizeof(buf), "n%llu", static_cast<unsigned long long>(m_nextNodeId++));
            if (FindNode(buf) == nullptr) break;
        }
        node.id = buf;
    }
    m_nodes.push_back(std::move(node));
    return &m_nodes.back();
}

BlueprintNode* BlueprintGraph::FindNode(const std::string& id) {
    for (auto& n : m_nodes) {
        if (n.id == id) return &n;
    }
    return nullptr;
}

const BlueprintNode* BlueprintGraph::FindNode(const std::string& id) const {
    for (const auto& n : m_nodes) {
        if (n.id == id) return &n;
    }
    return nullptr;
}

bool BlueprintGraph::RemoveNode(const std::string& id) {
    for (auto it = m_nodes.begin(); it != m_nodes.end(); ++it) {
        if (it->id == id) {
            m_nodes.erase(it);
            m_links.erase(std::remove_if(m_links.begin(), m_links.end(),
                                         [&](const BlueprintLink& l) {
                                             return l.fromNode == id || l.toNode == id;
                                         }),
                          m_links.end());
            return true;
        }
    }
    return false;
}

int BlueprintGraph::FindLinkIndex(const BlueprintLink& link) const {
    for (size_t i = 0; i < m_links.size(); ++i) {
        const auto& l = m_links[i];
        if (l.fromNode == link.fromNode && l.fromPin == link.fromPin && l.toNode == link.toNode &&
            l.toPin == link.toPin) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

bool BlueprintGraph::AddLink(const BlueprintLink& link, std::string* outError) {
    auto fail = [&](const std::string& msg) {
        if (outError) *outError = msg;
        return false;
    };
    const BlueprintNode* from = FindNode(link.fromNode);
    const BlueprintNode* to = FindNode(link.toNode);
    if (from == nullptr) return fail("from node not found: " + link.fromNode);
    if (to == nullptr) return fail("to node not found: " + link.toNode);
    const BlueprintPin* fromPin = from->FindOutput(link.fromPin);
    const BlueprintPin* toPin = to->FindInput(link.toPin);
    if (fromPin == nullptr) return fail("output pin not found: " + link.fromPin);
    if (toPin == nullptr) return fail("input pin not found: " + link.toPin);
    if (!ArePinTypesCompatible(fromPin->type, toPin->type)) {
        return fail(std::string("incompatible pin types: ") + PinTypeName(fromPin->type) + " -> " +
                    PinTypeName(toPin->type));
    }
    if (FindLinkIndex(link) >= 0) return fail("duplicate link");
    if (fromPin->type == PinType::Exec) {
        // Exec inputs accept a single incoming connection.
        for (const auto& l : m_links) {
            if (l.toNode == link.toNode && l.toPin == link.toPin) return fail("input pin already linked");
        }
    } else {
        // Data inputs accept a single incoming connection.
        for (const auto& l : m_links) {
            if (l.toNode == link.toNode && l.toPin == link.toPin) return fail("input pin already linked");
        }
    }
    m_links.push_back(link);
    if (outError) outError->clear();
    return true;
}

bool BlueprintGraph::RemoveLink(size_t index) {
    if (index >= m_links.size()) return false;
    m_links.erase(m_links.begin() + static_cast<std::ptrdiff_t>(index));
    return true;
}

std::vector<BlueprintLink> BlueprintGraph::LinksFrom(const std::string& nodeId,
                                                     const std::string& outputPin) const {
    std::vector<BlueprintLink> out;
    for (const auto& l : m_links) {
        if (l.fromNode == nodeId && l.fromPin == outputPin) out.push_back(l);
    }
    return out;
}

const BlueprintLink* BlueprintGraph::LinkInto(const std::string& nodeId,
                                              const std::string& inputPin) const {
    for (const auto& l : m_links) {
        if (l.toNode == nodeId && l.toPin == inputPin) return &l;
    }
    return nullptr;
}

BlueprintVariable* BlueprintGraph::AddVariable(BlueprintVariable var) {
    if (var.name.empty()) return nullptr;
    for (auto& existing : m_variables) {
        if (existing.name == var.name) {
            existing = std::move(var);
            return &existing;
        }
    }
    m_variables.push_back(std::move(var));
    return &m_variables.back();
}

BlueprintVariable* BlueprintGraph::FindVariable(const std::string& name) {
    for (auto& v : m_variables) {
        if (v.name == name) return &v;
    }
    return nullptr;
}

const BlueprintVariable* BlueprintGraph::FindVariable(const std::string& name) const {
    for (const auto& v : m_variables) {
        if (v.name == name) return &v;
    }
    return nullptr;
}

bool BlueprintGraph::RemoveVariable(const std::string& name) {
    for (auto it = m_variables.begin(); it != m_variables.end(); ++it) {
        if (it->name == name) {
            m_variables.erase(it);
            return true;
        }
    }
    return false;
}

bool BlueprintGraph::Validate(std::vector<std::string>* outIssues) const {
    std::vector<std::string> issues;
    for (const auto& l : m_links) {
        const BlueprintNode* from = FindNode(l.fromNode);
        const BlueprintNode* to = FindNode(l.toNode);
        if (from == nullptr || to == nullptr) {
            issues.push_back("link references missing node: " + l.fromNode + " -> " + l.toNode);
            continue;
        }
        const BlueprintPin* fp = from->FindOutput(l.fromPin);
        const BlueprintPin* tp = to->FindInput(l.toPin);
        if (fp == nullptr || tp == nullptr) {
            issues.push_back("link references missing pin: " + l.fromPin + " -> " + l.toPin);
            continue;
        }
        if (!ArePinTypesCompatible(fp->type, tp->type)) {
            issues.push_back(std::string("incompatible link types: ") + PinTypeName(fp->type) +
                             " -> " + PinTypeName(tp->type));
        }
    }
    if (outIssues) *outIssues = issues;
    return issues.empty();
}

} // namespace ge
