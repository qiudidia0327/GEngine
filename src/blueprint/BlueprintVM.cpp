#include "blueprint/BlueprintVM.h"

#include "blueprint/BlueprintNodeRegistry.h"
#include "core/ErrorCode.h"
#include "log/Logger.h"

#include <algorithm>

namespace ge {

// ---------------------------------------------------------------------------
// BlueprintExecContext
// ---------------------------------------------------------------------------
BlueprintValue BlueprintExecContext::GetInput(const BlueprintNode& node, const std::string& pinName) {
    return m_vm.EvaluateInput(m_graph, node, pinName);
}

void BlueprintExecContext::Continue(const BlueprintNode& node, const std::string& outputPinName) {
    m_vm.ContinueImpl(m_graph, node.id, outputPinName, 0);
}

void BlueprintExecContext::ScheduleDelay(const BlueprintNode& node, double seconds,
                                         const std::string& outputPinName) {
    BlueprintVM::PendingDelay pd;
    pd.seq = m_vm.m_nextSeq++;
    pd.graph = &m_graph;
    pd.nodeId = node.id;
    pd.outputPin = outputPinName;
    pd.dueTime = m_vm.m_time + (seconds > 0.0 ? seconds : 0.0);
    m_vm.m_pending.push_back(std::move(pd));
}

void BlueprintExecContext::SetVariable(const std::string& name, const BlueprintValue& value) {
    m_vm.SetVariable(name, value);
}

BlueprintValue BlueprintExecContext::GetVariable(const std::string& name) const {
    return m_vm.GetVariable(name);
}

void BlueprintExecContext::Log(const std::string& message) {
    m_vm.m_printLog.push_back(message);
    GE_INFOF("blueprint", ErrorCode::Ok, "%s", message.c_str());
}

// ---------------------------------------------------------------------------
// BlueprintVM
// ---------------------------------------------------------------------------
BlueprintVM::BlueprintVM() = default;

void BlueprintVM::Start(BlueprintGraph& graph) { StartWithVariables(graph, {}); }

void BlueprintVM::StartWithVariables(BlueprintGraph& graph,
                                     const std::map<std::string, BlueprintValue>& overrides) {
    m_pending.clear();
    m_time = 0.0;
    m_steps = 0;
    m_running = true;
    m_lastError.clear();
    ResetVariables(graph);
    for (const auto& kv : overrides) {
        const BlueprintVariable* var = graph.FindVariable(kv.first);
        const BlueprintValue value =
            var != nullptr ? CoerceValue(kv.second, var->type) : kv.second;
        m_variables[kv.first] = value;
    }
    // Fire every flow.start node in graph order; collect per-frame flow.update events.
    std::vector<std::string> starts;
    m_tickGraph = &graph;
    m_updateNodes.clear();
    for (const auto& node : graph.Nodes()) {
        if (node.type == "flow.start") starts.push_back(node.id);
        if (node.type == "flow.update") m_updateNodes.push_back(node.id);
    }
    for (const auto& id : starts) {
        ContinueImpl(graph, id, "then", 0);
        if (!m_running) break; // Stop() may have been called by a node handler
    }
}

void BlueprintVM::Stop() {
    m_running = false;
    m_pending.clear();
    m_updateNodes.clear();
}

void BlueprintVM::Update(float dt) {
    if (!m_running) return;
    // The step budget is a per-update guard against runaway exec loops; reset it every frame
    // so long-lived graphs with flow.update/delay nodes keep running.
    m_steps = 0;
    m_time += static_cast<double>(dt > 0.0f ? dt : 0.0f);

    // Collect due continuations (handlers may schedule new delays while we run them).
    std::vector<PendingDelay> due;
    for (auto it = m_pending.begin(); it != m_pending.end();) {
        if (it->dueTime <= m_time) {
            due.push_back(*it);
            it = m_pending.erase(it);
        } else {
            ++it;
        }
    }
    std::sort(due.begin(), due.end(),
              [](const PendingDelay& a, const PendingDelay& b) { return a.seq < b.seq; });
    for (const auto& pd : due) {
        if (!m_running) break;
        if (pd.graph != nullptr) ContinueImpl(*pd.graph, pd.nodeId, pd.outputPin, 0);
    }
    // Per-frame event nodes (flow.update): each tick continues from their "then" pin.
    if (m_running && m_tickGraph != nullptr && !m_updateNodes.empty()) {
        for (const std::string& id : m_updateNodes) {
            if (!m_running) break;
            ContinueImpl(*m_tickGraph, id, "then", 0);
        }
    }
}

void BlueprintVM::ExecuteFromPin(BlueprintGraph& graph, const std::string& nodeId,
                                 const std::string& outputPinName) {
    m_running = true;
    m_steps = 0;
    ContinueImpl(graph, nodeId, outputPinName, 0);
}

void BlueprintVM::ExecuteNode(BlueprintGraph& graph, const std::string& nodeId) {
    m_steps = 0;
    BlueprintNode* node = graph.FindNode(nodeId);
    if (node == nullptr) {
        m_lastError = "ExecuteNode: node not found: " + nodeId;
        GE_WARNF("blueprint", ErrorCode::BlueprintExecFailed, "%s", m_lastError.c_str());
        return;
    }
    ExecuteNodeImpl(graph, *node, 0);
}

void BlueprintVM::ContinueImpl(BlueprintGraph& graph, const std::string& nodeId,
                               const std::string& outputPin, int depth) {
    if (!m_running) return;
    if (depth > kMaxDepth) {
        m_lastError = "execution depth limit exceeded (possible exec loop)";
        GE_ERRORF("blueprint", ErrorCode::BlueprintExecFailed, "%s", m_lastError.c_str());
        m_running = false;
        return;
    }
    const std::vector<BlueprintLink> links = graph.LinksFrom(nodeId, outputPin);
    for (const auto& link : links) {
        if (!m_running) return;
        BlueprintNode* target = graph.FindNode(link.toNode);
        if (target == nullptr) continue;
        ExecuteNodeImpl(graph, *target, depth + 1);
    }
}

void BlueprintVM::ExecuteNodeImpl(BlueprintGraph& graph, BlueprintNode& node, int depth) {
    if (++m_steps > kMaxStepsPerUpdate) {
        m_lastError = "execution step budget exceeded";
        GE_ERRORF("blueprint", ErrorCode::BlueprintExecFailed, "%s", m_lastError.c_str());
        m_running = false;
        return;
    }
    const BlueprintNodeDef* def = BlueprintNodeRegistry::Get().Find(node.type);
    if (def == nullptr) {
        m_lastError = "unknown blueprint node type: " + node.type;
        GE_WARNF("blueprint", ErrorCode::BlueprintNodeUnknown, "%s", m_lastError.c_str());
        return;
    }
    if (!def->exec) {
        GE_WARNF("blueprint", ErrorCode::BlueprintExecFailed,
                 "node '%s' (%s) is a pure data node and cannot be executed", node.id.c_str(),
                 node.type.c_str());
        return;
    }
    BlueprintExecContext ctx(*this, graph);
    def->exec(ctx, node);
}

BlueprintValue BlueprintVM::EvaluateInput(BlueprintGraph& graph, const BlueprintNode& node,
                                          const std::string& pinName) {
    const BlueprintPin* pin = node.FindInput(pinName);
    if (pin == nullptr) {
        m_lastError = "input pin not found: " + pinName + " on node " + node.id;
        GE_WARNF("blueprint", ErrorCode::BlueprintExecFailed, "%s", m_lastError.c_str());
        return BlueprintValue::Float(0.0);
    }
    if (pin->isExec()) return BlueprintValue();
    const BlueprintLink* link = graph.LinkInto(node.id, pinName);
    if (link != nullptr) {
        const BlueprintValue upstream = EvaluateOutput(graph, link->fromNode, link->fromPin, 0);
        return CoerceValue(upstream, pin->type);
    }
    return CoerceValue(pin->value, pin->type);
}

BlueprintValue BlueprintVM::EvaluateOutput(BlueprintGraph& graph, const std::string& nodeId,
                                           const std::string& pinName, int depth) {
    if (depth > kMaxDepth) {
        m_lastError = "data evaluation depth limit exceeded (possible data cycle)";
        GE_ERRORF("blueprint", ErrorCode::BlueprintExecFailed, "%s", m_lastError.c_str());
        return BlueprintValue::Float(0.0);
    }
    BlueprintNode* node = graph.FindNode(nodeId);
    if (node == nullptr) {
        m_lastError = "EvaluateOutput: node not found: " + nodeId;
        GE_WARNF("blueprint", ErrorCode::BlueprintExecFailed, "%s", m_lastError.c_str());
        return BlueprintValue::Float(0.0);
    }
    const BlueprintPin* outPin = node->FindOutput(pinName);
    if (outPin == nullptr) {
        m_lastError = "output pin not found: " + pinName + " on node " + nodeId;
        GE_WARNF("blueprint", ErrorCode::BlueprintExecFailed, "%s", m_lastError.c_str());
        return BlueprintValue::Float(0.0);
    }
    const BlueprintNodeDef* def = BlueprintNodeRegistry::Get().Find(node->type);
    if (def == nullptr) {
        m_lastError = "unknown blueprint node type: " + node->type;
        GE_WARNF("blueprint", ErrorCode::BlueprintNodeUnknown, "%s", m_lastError.c_str());
        return CoerceValue(outPin->value, outPin->type);
    }
    if (!def->eval) {
        // Impure node used as a data source: fall back to its output default value.
        return CoerceValue(outPin->value, outPin->type);
    }
    BlueprintExecContext ctx(*this, graph);
    BlueprintValue value = def->eval(ctx, *node, pinName);
    return CoerceValue(value, outPin->type);
}

// ---------------------------------------------------------------------------
// Variables
// ---------------------------------------------------------------------------
void BlueprintVM::ResetVariables(const BlueprintGraph& graph) {
    m_variables.clear();
    for (const auto& var : graph.Variables()) {
        m_variables[var.name] = CoerceValue(var.defaultValue, var.type);
    }
}

void BlueprintVM::SetVariable(const std::string& name, const BlueprintValue& value) {
    if (name.empty()) {
        GE_WARN("blueprint", ErrorCode::InvalidArgument, "SetVariable called with empty name");
        return;
    }
    m_variables[name] = value;
}

BlueprintValue BlueprintVM::GetVariable(const std::string& name) const {
    auto it = m_variables.find(name);
    if (it != m_variables.end()) return it->second;
    return BlueprintValue::Float(0.0);
}

bool BlueprintVM::HasVariable(const std::string& name) const {
    return m_variables.find(name) != m_variables.end();
}

} // namespace ge
