#include "ai/AiTypes.h"

namespace ge::ai {

const char* RoleName(AiRole role) {
    switch (role) {
        case AiRole::System: return "system";
        case AiRole::User: return "user";
        case AiRole::Assistant: return "assistant";
        case AiRole::Tool: return "tool";
        default: return "user";
    }
}

AiRole RoleFromName(const std::string& name) {
    if (name == "system") return AiRole::System;
    if (name == "assistant") return AiRole::Assistant;
    if (name == "tool") return AiRole::Tool;
    return AiRole::User;
}

const char* ToolRiskName(AiToolRisk risk) {
    switch (risk) {
        case AiToolRisk::ReadOnly: return "read_only";
        case AiToolRisk::LowRisk: return "low_risk";
        case AiToolRisk::HighRisk: return "high_risk";
        default: return "read_only";
    }
}

const char* PermissionName(AiPermission permission) {
    switch (permission) {
        case AiPermission::ReadOnly: return "read_only";
        case AiPermission::AutoApproveLowRisk: return "auto_approve_low_risk";
        default: return "confirm_every_time";
    }
}

AiPermission PermissionFromName(const std::string& name, bool* outOk) {
    if (outOk != nullptr) *outOk = true;
    if (name == "read_only") return AiPermission::ReadOnly;
    if (name == "auto_approve_low_risk") return AiPermission::AutoApproveLowRisk;
    if (name == "confirm_every_time" || name.empty()) return AiPermission::ConfirmEveryTime;
    if (outOk != nullptr) *outOk = false;
    return AiPermission::ConfirmEveryTime;
}

const char* PermissionDisplayKey(AiPermission permission) {
    switch (permission) {
        case AiPermission::ReadOnly: return "ai.perm.read_only";
        case AiPermission::AutoApproveLowRisk: return "ai.perm.auto_low";
        default: return "ai.perm.confirm";
    }
}

nlohmann::json ProposalToJson(const AiProposal& proposal) {
    nlohmann::json j = nlohmann::json::object();
    j["id"] = proposal.id;
    j["tool"] = proposal.tool;
    j["summary"] = proposal.summary;
    j["target"] = proposal.target;
    j["diff"] = proposal.diff;
    j["payload"] = proposal.payload;
    j["high_risk"] = proposal.highRisk;
    j["status"] = proposal.status;
    if (!proposal.resultMessage.empty()) j["result_message"] = proposal.resultMessage;
    return j;
}

} // namespace ge::ai
