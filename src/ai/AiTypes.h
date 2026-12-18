#pragma once

#include "core/ErrorCode.h"
#include "nlohmann/json.hpp"

#include <string>
#include <vector>

namespace ge::ai {

enum class AiRole : int {
    System = 0,
    User = 1,
    Assistant = 2,
    Tool = 3,
};

const char* RoleName(AiRole role); // "system" / "user" / "assistant" / "tool"
AiRole RoleFromName(const std::string& name);

struct AiToolCall {
    std::string id;
    std::string name;
    std::string arguments; // JSON string as returned by the model
};

struct AiChatMessage {
    AiRole role = AiRole::User;
    std::string content;
    std::string toolCallId; // set for role == Tool
    std::string toolName;   // display helper for Tool messages
    std::vector<AiToolCall> toolCalls; // set for Assistant messages requesting tools
    bool isError = false;   // UI highlighting for failed tool results
};

struct AiChatRequest {
    std::string model;
    std::vector<AiChatMessage> messages;
    nlohmann::json tools = nlohmann::json::array(); // OpenAI-style function tool schemas
};

struct AiChatResponse {
    bool ok = false;
    bool cancelled = false;
    bool mock = false; // produced by the local mock provider (or degraded fallback)
    ErrorCode error = ErrorCode::Ok;
    std::string errorMessage;
    std::string content;
    std::vector<AiToolCall> toolCalls;
    int promptTokens = 0;
    int completionTokens = 0;
};

// Risk class of a tool call (drives permission tiers).
enum class AiToolRisk : int {
    ReadOnly = 0, // never modifies anything
    LowRisk = 1,  // creates/edits scene objects, new files (auto-approvable tier)
    HighRisk = 2, // overwrites existing files, deletes, project settings: always confirmed
};

const char* ToolRiskName(AiToolRisk risk); // "read_only" | "low_risk" | "high_risk"

// A proposed write operation. Write tools never modify anything directly; they return an
// AiProposal (diff + machine-readable payload). The user (or the auto-approve tier for
// low-risk proposals) applies it on the main thread through EditorFacade + UndoStack.
struct AiProposal {
    std::string id;
    std::string tool;
    std::string summary;
    std::string target;       // file path or node uid/name
    std::string diff;         // unified diff (file edits) or JSON preview (scene ops)
    nlohmann::json payload = nlohmann::json::object();
    bool highRisk = false;
    std::string status = "pending"; // "pending" | "applied" | "rejected"
    std::string resultMessage;
};

enum class AiPermission : int {
    ReadOnly = 0,
    ConfirmEveryTime = 1,
    AutoApproveLowRisk = 2,
};

const char* PermissionName(AiPermission permission); // "read_only" | "confirm_every_time" | "auto_approve_low_risk"
AiPermission PermissionFromName(const std::string& name, bool* outOk = nullptr);
const char* PermissionDisplayKey(AiPermission permission); // i18n key "ai.perm.*"

nlohmann::json ProposalToJson(const AiProposal& proposal);

} // namespace ge::ai
