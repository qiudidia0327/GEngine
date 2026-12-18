#include "editor/ai_panel/AiPanel.h"

#if defined(GE_ENABLE_AI) && GE_ENABLE_AI

#include "ai/AiRuntime.h"
#include "editor/i18n/I18n.h"
#include "editor/shell/EditorContext.h"
#include "editor/theme/GodotTheme.h"

#include "imgui.h"

#include <cstdio>
#include <sstream>
#include <string>

namespace ge::editor {

namespace {

using ai::AiConfig;
using ai::AiPermission;
using ai::AiProposal;
using ai::AiProviderConfig;
using ai::AiRuntime;

std::string TrimCopy(const std::string& s) {
    size_t start = 0;
    while (start < s.size() && (s[start] == ' ' || s[start] == '\n' || s[start] == '\r' ||
                                s[start] == '\t')) {
        ++start;
    }
    size_t end = s.size();
    while (end > start && (s[end - 1] == ' ' || s[end - 1] == '\n' || s[end - 1] == '\r' ||
                           s[end - 1] == '\t')) {
        --end;
    }
    return s.substr(start, end - start);
}

std::string Shorten(const std::string& s, size_t maxChars) {
    if (s.size() <= maxChars) return s;
    return s.substr(0, maxChars) + "...";
}

void DrawDiffView(const std::string& diff) {
    ImGui::PushStyleColor(ImGuiCol_ChildBg, theme::GodotTheme::BaseColor());
    if (ImGui::BeginChild("##diff", ImVec2(0.0f, 160.0f), true,
                          ImGuiWindowFlags_HorizontalScrollbar)) {
        std::istringstream is(diff);
        std::string line;
        while (std::getline(is, line)) {
            ImVec4 color = theme::GodotTheme::TextColor();
            if (line.rfind("+++", 0) == 0 || line.rfind("---", 0) == 0 ||
                line.rfind("@@", 0) == 0) {
                color = theme::GodotTheme::AccentColor();
            } else if (!line.empty() && line[0] == '+') {
                color = theme::GodotTheme::SuccessColor();
            } else if (!line.empty() && line[0] == '-') {
                color = theme::GodotTheme::ErrorColor();
            }
            ImGui::PushStyleColor(ImGuiCol_Text, color);
            ImGui::TextUnformatted(line.empty() ? " " : line.c_str());
            ImGui::PopStyleColor();
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();
}

void DrawProposals(EditorContext& ctx, AiRuntime& rt) {
    const auto& proposals = rt.Core().Proposals();
    if (proposals.empty()) return;
    ImGui::Separator();
    ImGui::TextUnformatted(tr("ai.proposals.title").c_str());
    for (size_t i = 0; i < proposals.size(); ++i) {
        const AiProposal& proposal = proposals[i];
        ImGui::PushID(static_cast<int>(i));
        const bool pending = proposal.status == "pending";
        ImVec4 headerColor = theme::GodotTheme::TextColor();
        if (proposal.status == "applied") headerColor = theme::GodotTheme::SuccessColor();
        else if (proposal.status == "rejected") headerColor = theme::GodotTheme::TextDimColor();
        else if (proposal.highRisk) headerColor = theme::GodotTheme::WarnColor();
        ImGui::PushStyleColor(ImGuiCol_Text, headerColor);
        const std::string header = "[" + proposal.status + "] " + proposal.id + "  " + proposal.summary +
                                   (proposal.highRisk ? "  (high risk)" : "");
        const bool open = ImGui::CollapsingHeader(header.c_str());
        ImGui::PopStyleColor();
        if (open) {
            if (!proposal.diff.empty()) DrawDiffView(proposal.diff);
            if (pending) {
                ImGui::PushStyleColor(ImGuiCol_Button, theme::GodotTheme::SuccessColor());
                if (ImGui::Button(tr("ai.proposal.apply").c_str())) {
                    std::string message;
                    const bool ok = rt.Core().ApplyProposal(i, &message);
                    ctx.statusMessage = (ok ? "AI applied: " : "AI apply failed: ") + message;
                }
                ImGui::PopStyleColor();
                ImGui::SameLine();
                if (ImGui::Button(tr("ai.proposal.reject").c_str())) {
                    std::string message;
                    rt.Core().RejectProposal(i, &message);
                    ctx.statusMessage = "AI proposal rejected";
                }
                if (proposal.highRisk) {
                    ImGui::SameLine();
                    ImGui::TextColored(theme::GodotTheme::WarnColor(), "%s",
                                       tr("ai.proposal.high_risk").c_str());
                }
            } else if (!proposal.resultMessage.empty()) {
                ImGui::TextDisabled("%s", proposal.resultMessage.c_str());
            }
        }
        ImGui::PopID();
    }
}

void DrawSettingsPopup(EditorContext& ctx, AiRuntime& rt) {
    if (!ImGui::BeginPopup("ai_settings")) return;
    AiConfig& cfg = rt.Config();
    ImGui::TextUnformatted(tr("ai.settings.title").c_str());
    ImGui::Separator();

    static int s_editIndex = 0;
    if (cfg.providers.empty()) {
        ImGui::TextDisabled("%s", tr("ai.settings.no_providers").c_str());
    } else {
        if (s_editIndex < 0 || s_editIndex >= static_cast<int>(cfg.providers.size())) s_editIndex = 0;
        AiProviderConfig& provider = cfg.providers[static_cast<size_t>(s_editIndex)];
        if (ImGui::BeginCombo(tr("ai.settings.provider").c_str(), provider.id.c_str())) {
            for (int i = 0; i < static_cast<int>(cfg.providers.size()); ++i) {
                const bool selected = i == s_editIndex;
                const std::string label =
                    cfg.providers[static_cast<size_t>(i)].id + " (" +
                    cfg.providers[static_cast<size_t>(i)].type + ")";
                if (ImGui::Selectable(label.c_str(), selected)) s_editIndex = i;
                if (selected) ImGui::SetItemDefaultFocus();
            }
            ImGui::EndCombo();
        }
        ImGui::TextDisabled("type: %s", provider.type.c_str());

        char urlBuf[256];
        std::snprintf(urlBuf, sizeof(urlBuf), "%s", provider.baseUrl.c_str());
        if (ImGui::InputText(tr("ai.settings.base_url").c_str(), urlBuf, sizeof(urlBuf))) {
            provider.baseUrl = urlBuf;
        }
        char modelBuf[128];
        std::snprintf(modelBuf, sizeof(modelBuf), "%s", provider.model.c_str());
        if (ImGui::InputText(tr("ai.settings.model").c_str(), modelBuf, sizeof(modelBuf))) {
            provider.model = modelBuf;
        }
        char envBuf[128];
        std::snprintf(envBuf, sizeof(envBuf), "%s", provider.apiKeyEnv.c_str());
        if (ImGui::InputText(tr("ai.settings.api_key_env").c_str(), envBuf, sizeof(envBuf))) {
            provider.apiKeyEnv = envBuf;
        }
        // API key is edited as a masked password field; the masked preview never shows the key.
        static char s_keyBuf[512];
        static int s_keyIndex = -1;
        if (s_keyIndex != s_editIndex) {
            std::snprintf(s_keyBuf, sizeof(s_keyBuf), "%s", provider.apiKey.c_str());
            s_keyIndex = s_editIndex;
        }
        if (ImGui::InputText(tr("ai.settings.api_key").c_str(), s_keyBuf, sizeof(s_keyBuf),
                             ImGuiInputTextFlags_Password)) {
            provider.apiKey = s_keyBuf;
        }
        ImGui::TextDisabled("%s: %s", tr("ai.settings.key_masked").c_str(),
                            ai::MaskSecret(provider.apiKey).c_str());
        const std::string effective = ai::ResolveApiKey(provider);
        if (!provider.apiKeyEnv.empty() && !effective.empty()) {
            ImGui::TextDisabled("%s: %s", tr("ai.settings.key_env_active").c_str(),
                                ai::MaskSecret(effective).c_str());
        }
    }

    ImGui::Separator();
    ImGui::TextDisabled("%s: %s", tr("ai.settings.config_path").c_str(), rt.ConfigPath().c_str());
    if (ImGui::Button(tr("ai.settings.save").c_str())) {
        if (rt.SaveConfig()) {
            rt.RebuildProvider();
            ctx.statusMessage = "AI config saved";
        } else {
            ctx.statusMessage = "AI config save failed";
        }
    }
    ImGui::SameLine();
    if (ImGui::Button(tr("ai.settings.close").c_str())) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

void DrawChatUi(EditorContext& ctx, const char* instanceId, bool fillHeight) {
    ImGui::PushID(instanceId);
    ai::AiRuntime* runtime = ctx.aiRuntime;
    if (runtime == nullptr || !runtime->IsInitialized()) {
        ImGui::TextDisabled("%s", tr("ai.unavailable").c_str());
        ImGui::PopID();
        return;
    }
    AiRuntime& rt = *runtime;
    AiConfig& cfg = rt.Config();

    // ---- top bar: provider / permission / bridge / settings ----
    const AiProviderConfig* active = cfg.ActiveProvider();
    const std::string activeId = active != nullptr ? active->id : std::string("none");
    ImGui::SetNextItemWidth(170.0f);
    if (ImGui::BeginCombo(tr("ai.provider").c_str(), activeId.c_str())) {
        for (const auto& provider : cfg.providers) {
            const bool selected = provider.id == cfg.activeProvider;
            const std::string label = provider.name.empty() ? provider.id : provider.name + " (" + provider.id + ")";
            if (ImGui::Selectable(label.c_str(), selected)) {
                rt.SetActiveProvider(provider.id);
                rt.SaveConfig();
            }
            if (selected) ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    }
    if (active != nullptr) {
        ImGui::SameLine();
        char modelBuf[128];
        std::snprintf(modelBuf, sizeof(modelBuf), "%s", active->model.c_str());
        ImGui::SetNextItemWidth(150.0f);
        if (ImGui::InputText(tr("ai.model").c_str(), modelBuf, sizeof(modelBuf))) {
            for (auto& provider : cfg.providers) {
                if (provider.id == cfg.activeProvider) provider.model = modelBuf;
            }
        }
    }

    // permission tier
    ImGui::SetNextItemWidth(150.0f);
    const ai::AiPermission currentPermission = cfg.permission;
    if (ImGui::BeginCombo(tr("ai.permission").c_str(), tr(ai::PermissionDisplayKey(currentPermission)).c_str())) {
        const AiPermission tiers[3] = {AiPermission::ReadOnly, AiPermission::ConfirmEveryTime,
                                       AiPermission::AutoApproveLowRisk};
        for (AiPermission tier : tiers) {
            if (ImGui::Selectable(tr(ai::PermissionDisplayKey(tier)).c_str(), tier == currentPermission)) {
                rt.SetPermission(tier);
                rt.SaveConfig();
            }
        }
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    if (ImGui::Button(tr("ai.settings.button").c_str())) ImGui::OpenPopup("ai_settings");
    DrawSettingsPopup(ctx, rt);

    // bridge toggle (default off; loopback random port + Bearer token)
    bool bridgeOn = rt.IsBridgeEnabled();
    if (ImGui::Checkbox(tr("ai.bridge.enable").c_str(), &bridgeOn)) {
        std::string message;
        if (rt.SetBridgeEnabled(bridgeOn, &message)) {
            rt.SaveConfig();
            ctx.statusMessage = message;
        } else {
            ctx.statusMessage = message;
        }
    }
    if (rt.IsBridgeEnabled()) {
        ImGui::SameLine();
        ImGui::TextDisabled("127.0.0.1:%d", rt.BridgePort());
        ImGui::TextWrapped("%s: %s", tr("ai.bridge.token").c_str(), rt.BridgeToken().c_str());
        ImGui::SameLine();
        if (ImGui::SmallButton(tr("ai.bridge.copy").c_str())) {
            ImGui::SetClipboardText(rt.BridgeToken().c_str());
        }
    }

    // ---- context chips ----
    bool sendContext = cfg.sendContext;
    if (ImGui::Checkbox(tr("ai.context.enable").c_str(), &sendContext)) {
        rt.SetSendContext(sendContext);
        rt.SaveConfig();
    }
    bool ctxChanged = false;
    ImGui::SameLine();
    ctxChanged |= ImGui::Checkbox(tr("ai.ctx.scene").c_str(), &cfg.contextScene);
    ImGui::SameLine();
    ctxChanged |= ImGui::Checkbox(tr("ai.ctx.selection").c_str(), &cfg.contextSelection);
    ImGui::SameLine();
    ctxChanged |= ImGui::Checkbox(tr("ai.ctx.script").c_str(), &cfg.contextScript);
    ImGui::SameLine();
    ctxChanged |= ImGui::Checkbox(tr("ai.ctx.errors").c_str(), &cfg.contextErrors);
    ImGui::SameLine();
    ctxChanged |= ImGui::Checkbox(tr("ai.ctx.lua_api").c_str(), &cfg.contextLuaApi);
    if (ctxChanged) rt.SaveConfig();

    // ---- token budget / degraded status ----
    ImGui::TextDisabled("%s: %d / %d  |  %s: %d", tr("ai.budget").c_str(), rt.Budget().UsedToday(),
                        rt.Budget().MaxPerDay(), tr("ai.budget.per_request").c_str(),
                        rt.Budget().MaxPerRequest());
    const ai::AgentTurnResult& last = rt.Core().LastResult();
    if (last.degraded) {
        ImGui::SameLine();
        ImGui::TextColored(theme::GodotTheme::WarnColor(), "| %s", tr("ai.degraded").c_str());
    }
    if (rt.IsTurnRunning()) {
        ImGui::SameLine();
        ImGui::TextColored(theme::GodotTheme::AccentColor(), "| %s", tr("ai.thinking").c_str());
    }
    if (!rt.LastError().empty()) {
        ImGui::TextColored(theme::GodotTheme::ErrorColor(), "%s", rt.LastError().c_str());
    }

    // ---- chat history ----
    const float footerHeight = 150.0f;
    const float historyHeight = fillHeight ? ImGui::GetContentRegionAvail().y - footerHeight
                                           : 220.0f;
    ImGui::PushStyleColor(ImGuiCol_ChildBg, theme::GodotTheme::BaseColor());
    if (ImGui::BeginChild("##chat_history", ImVec2(0.0f, historyHeight > 80.0f ? historyHeight : 80.0f),
                          true)) {
        const auto& history = rt.Core().History();
        if (history.empty()) {
            ImGui::TextDisabled("%s", tr("ai.empty").c_str());
        }
        for (const auto& message : history) {
            switch (message.role) {
                case ai::AiRole::User:
                    ImGui::TextColored(theme::GodotTheme::AccentColor(), "%s", tr("ai.role.user").c_str());
                    ImGui::TextWrapped("%s", message.content.c_str());
                    break;
                case ai::AiRole::Assistant:
                    ImGui::TextColored(theme::GodotTheme::SuccessColor(), "%s",
                                       tr("ai.role.assistant").c_str());
                    if (!message.content.empty()) {
                        ImGui::TextWrapped("%s", message.content.c_str());
                    }
                    for (const auto& call : message.toolCalls) {
                        ImGui::TextDisabled("  -> %s %.120s", call.name.c_str(), call.arguments.c_str());
                    }
                    break;
                case ai::AiRole::Tool:
                    ImGui::PushStyleColor(ImGuiCol_Text, message.isError ? theme::GodotTheme::ErrorColor()
                                                                        : theme::GodotTheme::TextDimColor());
                    ImGui::TextWrapped("  [%s] %s", message.toolName.c_str(),
                                       Shorten(message.content, 240).c_str());
                    ImGui::PopStyleColor();
                    break;
                default:
                    break;
            }
            ImGui::Spacing();
        }
        if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 24.0f) {
            ImGui::SetScrollHereY(1.0f);
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();

    DrawProposals(ctx, rt);

    // ---- input box ----
    static char input[2048] = "";
    ImGui::InputTextMultiline("##ai_input", input, sizeof(input), ImVec2(-1.0f, 58.0f));
    const bool running = rt.IsTurnRunning();
    if (running) ImGui::BeginDisabled(true);
    if (ImGui::Button(tr("ai.send").c_str())) {
        const std::string text = TrimCopy(input);
        if (!text.empty() && rt.SendUserMessage(text)) {
            input[0] = '\0';
            ctx.SetWorkspace(Workspace::AI);
        }
    }
    if (running) ImGui::EndDisabled();
    ImGui::SameLine();
    if (!running) ImGui::BeginDisabled(true);
    if (ImGui::Button(tr("ai.stop").c_str())) {
        rt.CancelTurn();
        ctx.statusMessage = "AI stop requested";
    }
    if (!running) ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::TextDisabled("%s", tr("ai.input_hint").c_str());

    ImGui::PopID();
}

} // namespace

void DrawAiPanel(EditorContext& ctx) {
    if (ctx.aiRuntime == nullptr) return;
    if (!ImGui::Begin(tr("panel.ai").c_str())) {
        ImGui::End();
        return;
    }
    DrawChatUi(ctx, "ai_panel_dock", true);
    ImGui::End();
}

void DrawAiWorkspace(EditorContext& ctx) {
    if (ctx.aiRuntime == nullptr) {
        ImGui::TextUnformatted(tr("placeholder.ai").c_str());
        return;
    }
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.0f, 10.0f));
    DrawChatUi(ctx, "ai_panel_workspace", true);
    ImGui::PopStyleVar();
}

bool SendLogToAi(EditorContext& ctx, const std::string& logLine) {
    if (ctx.aiRuntime == nullptr) return false;
    ctx.aiRuntime->SendErrorToChat(logLine);
    ctx.SetWorkspace(Workspace::AI);
    return true;
}

} // namespace ge::editor

#else

#include "editor/shell/EditorContext.h"

namespace ge::editor {
void DrawAiPanel(EditorContext& ctx) { (void)ctx; }
void DrawAiWorkspace(EditorContext& ctx) {
    (void)ctx;
}
bool SendLogToAi(EditorContext& ctx, const std::string& logLine) {
    (void)ctx;
    (void)logLine;
    return false;
}
} // namespace ge::editor

#endif
