#pragma once

#include "ai/AiTypes.h"
#include "ai/EditorFacade.h"
#include "core/ErrorCode.h"
#include "nlohmann/json.hpp"

#include <functional>
#include <string>
#include <vector>

namespace ge {
class Scene;
class Node;
} // namespace ge

namespace ge::ai {

// Runtime services available to tool handlers. Must be used on the main thread (the editor
// schedules Bridge requests and agent tool executions on the main thread or serializes them).
struct ToolCallContext {
    Scene* scene = nullptr;
    EditorFacade* facade = nullptr;
    AiPermission permission = AiPermission::ConfirmEveryTime;
    std::string projectRoot;
    int proposalCounter = 0;
};

struct ToolExecutionResult {
    bool ok = false;
    bool blocked = false; // sensitive file / permission block
    ErrorCode error = ErrorCode::Ok;
    std::string errorMessage;
    nlohmann::json output = nlohmann::json::object();
    std::string text; // compact text handed back to the model as the tool result
    bool producedProposal = false;
    AiProposal proposal;
};

// Registry of tools exposed to the in-engine agent (OpenAI function calling) and to the
// external Agent Bridge (MCP-style tools/list + tools/call). Read tools execute directly;
// write tools only build an AiProposal (diff + payload) and never touch scene/files.
class ToolRegistry {
public:
    struct ToolEntry {
        std::string name;
        std::string description;
        nlohmann::json inputSchema = nlohmann::json::object(); // JSON Schema object
        AiToolRisk risk = AiToolRisk::ReadOnly;
        bool write = false;
        bool requiresConfirmation = false;
        std::function<ToolExecutionResult(const nlohmann::json& args, ToolCallContext& ctx)> handler;
    };

    ToolRegistry();

    void Register(ToolEntry entry);
    void RegisterBuiltins();
    const ToolEntry* Find(const std::string& name) const;
    std::vector<const ToolEntry*> All() const;

    // OpenAI function-calling tool list: [{ "type":"function", "function": {...} }].
    nlohmann::json ToOpenAiTools() const;
    // MCP-style tool list: [{ "name", "description", "inputSchema", "risk", "write" }].
    nlohmann::json ToMcpTools() const;

    // Validates arguments and executes (or builds a proposal for write tools).
    ToolExecutionResult Call(const std::string& name, const nlohmann::json& args,
                             ToolCallContext& ctx) const;

private:
    std::vector<ToolEntry> m_entries;
};

// ---- shared tool helpers (also useful for tests) ----
// Resolves `path` relative to `projectRoot` (or absolute inside it). Rejects paths escaping
// the project root and sensitive paths (.git/, *.key, logs/, ai_config.local.json, ...).
struct ResolvedToolPath {
    bool ok = false;
    bool blocked = false; // sensitive path
    ErrorCode error = ErrorCode::Ok;
    std::string message;
    std::string absolutePath;
    std::string relativePath;
};
ResolvedToolPath ResolveToolPath(const std::string& path, const std::string& projectRoot);

} // namespace ge::ai
