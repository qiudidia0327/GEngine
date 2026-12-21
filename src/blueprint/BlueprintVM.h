#pragma once

#include "blueprint/BlueprintGraph.h"

#include <cstdint>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

namespace ge {

class BlueprintVM;

// Execution context handed to node handlers: resolves inputs (lazily evaluating upstream
// pure nodes), continues execution flow and schedules delayed continuation.
class BlueprintExecContext {
public:
    BlueprintExecContext(BlueprintVM& vm, BlueprintGraph& graph) : m_vm(vm), m_graph(graph) {}

    // Resolves an input pin: follows the incoming link if connected, otherwise uses the
    // pin's literal value. Result is coerced to the pin's declared type.
    BlueprintValue GetInput(const BlueprintNode& node, const std::string& pinName);

    // Continues the execution flow through the given output exec pin.
    void Continue(const BlueprintNode& node, const std::string& outputPinName);

    // Schedules continuation through an output exec pin after `seconds`.
    void ScheduleDelay(const BlueprintNode& node, double seconds, const std::string& outputPinName);

    void SetVariable(const std::string& name, const BlueprintValue& value);
    BlueprintValue GetVariable(const std::string& name) const;
    void Log(const std::string& message);

    BlueprintVM& VM() { return m_vm; }
    BlueprintGraph& Graph() { return m_graph; }

private:
    BlueprintVM& m_vm;
    BlueprintGraph& m_graph;
};

// Interpreter for blueprint graphs: executes exec flows, evaluates pure data nodes lazily,
// handles variables and delayed continuations. Deterministic time via Update(dt).
class BlueprintVM {
public:
    BlueprintVM();

    // Starts the graph: resets variables to their defaults and fires every "flow.start" node.
    void Start(BlueprintGraph& graph);
    // Like Start(), but overrides variables (coerced to the declared variable types) after
    // defaults are reset and before any flow.start node runs (Lua -> blueprint interop).
    void StartWithVariables(BlueprintGraph& graph,
                            const std::map<std::string, BlueprintValue>& overrides);
    // Stops execution and drops pending delayed continuations.
    void Stop();
    // Advances VM time and fires due delayed continuations.
    void Update(float dt);
    bool IsRunning() const { return m_running; }
    double Time() const { return m_time; }

    // Low-level entry points (also used by tests and events).
    void ExecuteFromPin(BlueprintGraph& graph, const std::string& nodeId, const std::string& outputPinName);
    void ExecuteNode(BlueprintGraph& graph, const std::string& nodeId);

    // ---- value evaluation ----
    BlueprintValue EvaluateInput(BlueprintGraph& graph, const BlueprintNode& node,
                                 const std::string& pinName);
    BlueprintValue EvaluateOutput(BlueprintGraph& graph, const std::string& nodeId,
                                  const std::string& pinName, int depth = 0);

    // ---- variables ----
    void ResetVariables(const BlueprintGraph& graph);
    void SetVariable(const std::string& name, const BlueprintValue& value);
    BlueprintValue GetVariable(const std::string& name) const;
    bool HasVariable(const std::string& name) const;

    // ---- diagnostics (used by tests / output panel) ----
    const std::vector<std::string>& PrintLog() const { return m_printLog; }
    void ClearPrintLog() { m_printLog.clear(); }
    const std::string& LastError() const { return m_lastError; }
    uint64_t ExecutionSteps() const { return m_steps; }
    int PendingDelayCount() const { return static_cast<int>(m_pending.size()); }
    int UpdateNodeCount() const { return static_cast<int>(m_updateNodes.size()); }

private:
    friend class BlueprintExecContext;

    struct PendingDelay {
        uint64_t seq = 0;
        BlueprintGraph* graph = nullptr;
        std::string nodeId;
        std::string outputPin;
        double dueTime = 0.0;
    };

    void ContinueImpl(BlueprintGraph& graph, const std::string& nodeId, const std::string& outputPin,
                      int depth);
    void ExecuteNodeImpl(BlueprintGraph& graph, BlueprintNode& node, int depth);

    std::vector<PendingDelay> m_pending;
    // Event nodes fired every tick (flow.update) and the graph they belong to.
    BlueprintGraph* m_tickGraph = nullptr;
    std::vector<std::string> m_updateNodes;
    std::unordered_map<std::string, BlueprintValue> m_variables;
    std::vector<std::string> m_printLog;
    std::string m_lastError;
    double m_time = 0.0;
    uint64_t m_steps = 0;
    uint64_t m_nextSeq = 1;
    bool m_running = false;

    static constexpr int kMaxDepth = 128;
    static constexpr uint64_t kMaxStepsPerUpdate = 10000;
};

} // namespace ge
