#include "editor/ai_panel/AiPanel.h"

#if defined(GE_ENABLE_AI) && GE_ENABLE_AI

#include "ai/AiRuntime.h"
#include "editor/i18n/I18n.h"
#include "editor/shell/EditorContext.h"
#include "editor/theme/GodotTheme.h"
#include "editor/ui/Widgets.h"
#include "platform/Desktop.h"

#include "imgui.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <sstream>
#include <string>
#include <vector>

namespace ge::editor {

namespace {

using ai::AiConfig;
using ai::AiConnectionTestState;
using ai::AiPermission;
using ai::AiProposal;
using ai::AiProviderConfig;
using ai::AiProviderPreset;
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

const AiProviderPreset* FindPreset(const std::string& id) {
    for (const auto& preset : ai::BuiltinAiPresets()) {
        if (preset.id == id) return &preset;
    }
    return nullptr;
}

std::string PresetName(const AiProviderPreset& preset) { return tr(preset.nameKey); }

std::string ProviderDisplayName(const AiProviderConfig& provider) {
    if (provider.id == "mock" || provider.type == "mock") return tr("ai.preset.mock.name");
    if (!provider.name.empty() && provider.name != provider.id) return provider.name;
    if (const AiProviderPreset* preset = FindPreset(provider.id)) return PresetName(*preset);
    return provider.id;
}

ImU32 ToU32(const ImVec4& c, float alphaOverride = -1.0f) {
    auto ch = [](float v) -> unsigned {
        if (v < 0.0f) v = 0.0f;
        if (v > 1.0f) v = 1.0f;
        return static_cast<unsigned>(v * 255.0f + 0.5f);
    };
    const float a = alphaOverride >= 0.0f ? alphaOverride : c.w;
    return IM_COL32(ch(c.x), ch(c.y), ch(c.z), ch(a));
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

// Draws one preset card in a 2-column grid. Returns true when clicked.
bool PresetCard(const char* id, const std::string& title, const std::string& subtitle,
                const std::string& tooltip, bool selected, const ImVec2& size, float s) {
    ImGui::PushID(id);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool clicked = ImGui::InvisibleButton("##preset", size);
    const bool hovered = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p2(p.x + size.x, p.y + size.y);
    ImVec4 fill = theme::GodotTheme::PanelColor();
    if (selected) {
        fill = ImVec4(theme::GodotTheme::AccentColor().x, theme::GodotTheme::AccentColor().y,
                      theme::GodotTheme::AccentColor().z, 0.24f);
    } else if (hovered) {
        fill = theme::GodotTheme::PanelHeaderColor();
    }
    dl->AddRectFilled(p, p2, ToU32(fill), 9.0f * s);
    const ImVec4 border = (selected || hovered) ? theme::GodotTheme::AccentColor()
                                                : theme::GodotTheme::BorderColor();
    dl->AddRect(p, p2, ToU32(ImVec4(border.x, border.y, border.z, selected ? 1.0f : 0.8f)),
                9.0f * s, 0, selected ? 2.0f * s : 1.0f * s);
    ImFont* font = ImGui::GetFont();
    const float fs = font->FontSize;
    dl->AddText(font, fs, ImVec2(p.x + 12.0f * s, p.y + 9.0f * s),
                ToU32(theme::GodotTheme::TextColor()), title.c_str(), nullptr, size.x - 24.0f * s);
    dl->AddText(font, fs * 0.86f, ImVec2(p.x + 12.0f * s, p.y + 9.0f * s + fs + 2.0f * s),
                ToU32(theme::GodotTheme::TextDimColor()), subtitle.c_str(), nullptr,
                size.x - 24.0f * s);
    if (hovered && !tooltip.empty()) ImGui::SetTooltip("%s", tooltip.c_str());
    ImGui::PopID();
    return clicked;
}

struct ConnectEditState {
    bool openLastFrame = false;
    std::string presetId = "deepseek";
    char baseUrl[512] = "";
    char model[128] = "";
    char apiKey[512] = "";
    char apiKeyEnv[128] = "";
    bool showKey = false;
    std::string localError;
};

void SeedConnectEdit(ConnectEditState& st, const AiConfig& cfg, const std::string& presetId) {
    st.presetId = presetId;
    st.localError.clear();
    if (presetId == "mock") {
        st.baseUrl[0] = '\0';
        st.model[0] = '\0';
        st.apiKey[0] = '\0';
        st.apiKeyEnv[0] = '\0';
        return;
    }
    const AiProviderPreset* preset = FindPreset(presetId);
    const AiProviderConfig* existing = cfg.FindProvider(presetId);
    if (existing != nullptr) {
        std::snprintf(st.baseUrl, sizeof(st.baseUrl), "%s", existing->baseUrl.c_str());
        std::snprintf(st.model, sizeof(st.model), "%s", existing->model.c_str());
        std::snprintf(st.apiKey, sizeof(st.apiKey), "%s", existing->apiKey.c_str());
        std::snprintf(st.apiKeyEnv, sizeof(st.apiKeyEnv), "%s", existing->apiKeyEnv.c_str());
        return;
    }
    std::snprintf(st.baseUrl, sizeof(st.baseUrl), "%s", preset != nullptr ? preset->baseUrl.c_str() : "");
    std::snprintf(st.model, sizeof(st.model), "%s", preset != nullptr ? preset->model.c_str() : "");
    st.apiKey[0] = '\0';
    st.apiKeyEnv[0] = '\0';
}

// ---- AI connection wizard (stage 18) ---------------------------------------------------
void DrawAiConnectWindowInternal(EditorContext& ctx) {
    static ConnectEditState st;
    if (!ctx.showAiConnect) {
        st.openLastFrame = false;
        return;
    }
    AiRuntime* runtime = ctx.aiRuntime;
    if (runtime == nullptr || !runtime->IsInitialized()) return;
    AiRuntime& rt = *runtime;
    AiConfig& cfg = rt.Config();
    const float s = ctx.uiScale > 0.0f ? ctx.uiScale : 1.0f;

    if (!st.openLastFrame) {
        st.openLastFrame = true;
        const AiProviderConfig* active = cfg.ActiveProvider();
        // Default to the first real provider preset so new users can paste a key immediately;
        // the offline Mock card is still selectable in the grid.
        std::string presetId = "deepseek";
        if (active != nullptr) {
            if (active->type == "mock" || active->id == "mock") presetId = "deepseek";
            else if (FindPreset(active->id) != nullptr) presetId = active->id;
            else presetId = "custom";
        }
        SeedConnectEdit(st, cfg, presetId);
        if (active != nullptr && presetId == "custom") {
            std::snprintf(st.baseUrl, sizeof(st.baseUrl), "%s", active->baseUrl.c_str());
            std::snprintf(st.model, sizeof(st.model), "%s", active->model.c_str());
            std::snprintf(st.apiKey, sizeof(st.apiKey), "%s", active->apiKey.c_str());
            std::snprintf(st.apiKeyEnv, sizeof(st.apiKeyEnv), "%s", active->apiKeyEnv.c_str());
        }
        rt.ResetConnectionTest();
    }

    auto buildEditedProvider = [&](AiProviderConfig& out, std::string& error) -> bool {
        error.clear();
        if (st.presetId == "mock") {
            out = AiProviderConfig{};
            out.id = "mock";
            out.type = "mock";
            out.name = tr("ai.preset.mock.name");
            out.model = "mock-agent";
            return true;
        }
        const AiProviderPreset* preset = FindPreset(st.presetId);
        if (preset == nullptr) preset = FindPreset("custom");
        std::string baseUrl = TrimCopy(st.baseUrl);
        std::string model = TrimCopy(st.model);
        if (baseUrl.rfind("http://", 0) != 0 && baseUrl.rfind("https://", 0) != 0) {
            error = tr("ai.connect.error_base_url");
            return false;
        }
        if (model.empty()) {
            error = tr("ai.connect.error_model");
            return false;
        }
        while (baseUrl.size() > 1 && baseUrl.back() == '/') baseUrl.pop_back();
        out = AiProviderConfig{};
        out.id = st.presetId;
        out.type = "openai_compat";
        out.name = preset != nullptr ? PresetName(*preset) : st.presetId;
        out.baseUrl = baseUrl;
        out.model = model;
        out.apiKey = TrimCopy(st.apiKey);
        out.apiKeyEnv = TrimCopy(st.apiKeyEnv);
        const bool needsKey = preset != nullptr && preset->requiresKey;
        if (needsKey && ai::ResolveApiKey(out).empty()) {
            error = tr("ai.connect.error_key");
            return false;
        }
        return true;
    };

    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const ImVec2 disp = vp != nullptr ? vp->Size : ImVec2(1280.0f, 720.0f);
    ImGui::SetNextWindowPos(ImVec2(vp != nullptr ? vp->Pos.x + disp.x * 0.5f : 640.0f,
                                   vp != nullptr ? vp->Pos.y + disp.y * 0.5f : 360.0f),
                            ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(std::min(820.0f * s, disp.x - 60.0f),
                                    std::min(680.0f * s, disp.y - 60.0f)),
                             ImGuiCond_Appearing);
    ImGui::SetNextWindowSizeConstraints(ImVec2(560.0f * s, 460.0f * s),
                                        ImVec2(disp.x, disp.y));
    if (ImGui::Begin(ui::StableWindowTitle(tr("ai.connect.window_title"), "window_ai_connect").c_str(), &ctx.showAiConnect,
                     ImGuiWindowFlags_NoCollapse)) {
        ImGui::TextColored(theme::GodotTheme::AccentColor(), "%s", tr("ai.connect.heading").c_str());
        ImGui::TextWrapped("%s", tr("ai.connect.intro").c_str());
        ImGui::Spacing();

        // ---- step 1: preset cards ----
        ImGui::TextUnformatted(tr("ai.connect.step1").c_str());
        const float gridH = std::min(210.0f * s, ImGui::GetContentRegionAvail().y * 0.34f);
        if (ImGui::BeginChild("##ai_presets", ImVec2(0.0f, gridH), true)) {
            if (ImGui::BeginTable("##preset_table", 2,
                                  ImGuiTableFlags_SizingStretchSame | ImGuiTableFlags_PadOuterX)) {
                const float cellW = ImGui::GetContentRegionAvail().x * 0.5f - 4.0f * s;
                const ImVec2 cardSize(cellW, 54.0f * s);
                auto drawMockCard = [&]() {
                    const bool selected = st.presetId == "mock";
                    if (PresetCard("mock", tr("ai.preset.mock.name"), tr("ai.preset.mock.desc"),
                                   tr("ai.preset.mock.desc"), selected, cardSize, s)) {
                        SeedConnectEdit(st, cfg, "mock");
                        rt.ResetConnectionTest();
                    }
                };
                ImGui::TableNextColumn();
                drawMockCard();
                int column = 1;
                for (const auto& preset : ai::BuiltinAiPresets()) {
                    ImGui::TableNextColumn();
                    const bool selected = st.presetId == preset.id;
                    const std::string subtitle =
                        preset.model.empty()
                            ? tr(preset.descKey)
                            : (preset.model + (preset.requiresKey ? " · " + tr("ai.connect.key_needed")
                                                                  : " · " + tr("ai.connect.no_key")));
                    if (PresetCard(preset.id.c_str(), PresetName(preset), subtitle,
                                   tr(preset.descKey) + "\n" + preset.baseUrl, selected, cardSize, s)) {
                        SeedConnectEdit(st, cfg, preset.id);
                        rt.ResetConnectionTest();
                    }
                    ++column;
                }
                (void)column;
                ImGui::EndTable();
            }
        }
        ImGui::EndChild();
        ImGui::Spacing();

        // ---- step 2: connection fields ----
        ImGui::TextUnformatted(tr("ai.connect.step2").c_str());
        const AiProviderPreset* preset = FindPreset(st.presetId);
        if (st.presetId == "mock") {
            ImGui::TextWrapped("%s", tr("ai.connect.mock_note").c_str());
        } else {
            const float labelW = 118.0f * s;
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8.0f * s, 5.0f * s));
            ImGui::BeginDisabled(true);
            ImGui::SetNextItemWidth(labelW);
            ImGui::Button(tr("ai.settings.base_url").c_str());
            ImGui::EndDisabled();
            ImGui::SameLine();
            ImGui::SetNextItemWidth(-1.0f);
            if (ImGui::InputText("##ai_connect_url", st.baseUrl, sizeof(st.baseUrl))) {
                st.localError.clear();
                rt.ResetConnectionTest();
            }
            ImGui::BeginDisabled(true);
            ImGui::SetNextItemWidth(labelW);
            ImGui::Button(tr("ai.settings.model").c_str());
            ImGui::EndDisabled();
            ImGui::SameLine();
            ImGui::SetNextItemWidth(-1.0f);
            if (ImGui::InputText("##ai_connect_model", st.model, sizeof(st.model))) {
                st.localError.clear();
                rt.ResetConnectionTest();
            }
            const bool keyOptional = preset != nullptr && !preset->requiresKey;
            ImGui::BeginDisabled(true);
            ImGui::SetNextItemWidth(labelW);
            ImGui::Button(keyOptional ? tr("ai.settings.api_key_optional").c_str()
                                      : tr("ai.settings.api_key").c_str());
            ImGui::EndDisabled();
            ImGui::SameLine();
            ImGui::SetNextItemWidth(-(96.0f * s));
            if (ImGui::InputText("##ai_connect_key", st.apiKey, sizeof(st.apiKey),
                                 st.showKey ? 0 : ImGuiInputTextFlags_Password)) {
                st.localError.clear();
                rt.ResetConnectionTest();
            }
            ImGui::SameLine();
            ImGui::Checkbox(tr("ai.connect.show_key").c_str(), &st.showKey);
            if (preset != nullptr && !preset->apiKeyUrl.empty()) {
                ImGui::TextDisabled("%s", tr("ai.connect.key_page").c_str());
                ImGui::SameLine();
                if (ImGui::SmallButton(tr("ai.connect.open_key_page").c_str())) {
                    if (!platform::OpenExternalUrl(preset->apiKeyUrl)) {
                        ImGui::SetClipboardText(preset->apiKeyUrl.c_str());
                        st.localError = tr("ai.connect.open_url_failed");
                    }
                }
                ImGui::SameLine();
                if (ImGui::SmallButton(tr("ai.connect.copy_url").c_str())) {
                    ImGui::SetClipboardText(preset->apiKeyUrl.c_str());
                }
                ImGui::SameLine();
                ImGui::TextDisabled("%.96s", preset->apiKeyUrl.c_str());
            }
            ImGui::TextDisabled("%s", tr("ai.connect.key_storage_hint").c_str());
            if (ImGui::CollapsingHeader(tr("ai.connect.advanced_provider").c_str())) {
                ImGui::SetNextItemWidth(220.0f * s);
                if (ImGui::InputTextWithHint("##ai_connect_env", tr("ai.settings.api_key_env").c_str(),
                                             st.apiKeyEnv, sizeof(st.apiKeyEnv))) {
                    st.localError.clear();
                    rt.ResetConnectionTest();
                }
                ImGui::SameLine();
                ImGui::TextDisabled("%s", tr("ai.connect.env_hint").c_str());
            }
            ImGui::PopStyleVar();
        }
        ImGui::Spacing();

        // ---- step 3: test + save ----
        ImGui::TextUnformatted(tr("ai.connect.step3").c_str());
        if (!st.localError.empty()) {
            ImGui::TextColored(theme::GodotTheme::ErrorColor(), "%s", st.localError.c_str());
        }
        const AiConnectionTestState testState = rt.ConnectionTestState();
        if (testState == AiConnectionTestState::Running) {
            ImGui::TextColored(theme::GodotTheme::AccentColor(), "%s", tr("ai.connect.testing").c_str());
        } else if (testState == AiConnectionTestState::Success) {
            ImGui::TextColored(theme::GodotTheme::SuccessColor(), "%s: %s",
                               tr("ai.connect.test_ok").c_str(),
                               rt.ConnectionTestMessage().c_str());
        } else if (testState == AiConnectionTestState::Failed) {
            ImGui::TextColored(theme::GodotTheme::ErrorColor(), "%s: %s",
                               tr("ai.connect.test_failed").c_str(),
                               rt.ConnectionTestMessage().c_str());
        }
        if (testState == AiConnectionTestState::Running) ImGui::BeginDisabled(true);
        if (ImGui::Button(tr("ai.connect.test").c_str(), ImVec2(132.0f * s, 34.0f * s))) {
            AiProviderConfig provider;
            std::string error;
            if (!buildEditedProvider(provider, error)) {
                st.localError = error;
            } else {
                st.localError.clear();
                rt.StartConnectionTest(provider);
            }
        }
        if (testState == AiConnectionTestState::Running) ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_Button, theme::GodotTheme::AccentColor());
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, theme::GodotTheme::AccentHover());
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, theme::GodotTheme::AccentActive());
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 1.0f, 1.0f, 1.0f));
        const bool saveClicked = ImGui::Button(tr("ai.connect.save").c_str(),
                                               ImVec2(156.0f * s, 34.0f * s));
        ImGui::PopStyleColor(4);
        if (saveClicked) {
            AiProviderConfig provider;
            std::string error;
            if (!buildEditedProvider(provider, error)) {
                st.localError = error;
            } else {
                st.localError.clear();
                ai::UpsertProvider(cfg, provider);
                cfg.activeProvider = provider.id;
                if (rt.SaveConfig()) {
                    rt.RebuildProvider();
                    rt.ResetConnectionTest();
                    ctx.statusMessage = std::string(tr("ai.connect.saved_status")) + " " +
                                        ProviderDisplayName(provider);
                    ctx.showAiConnect = false;
                } else {
                    st.localError = tr("ai.connect.error_save");
                }
            }
        }
        ImGui::SameLine();
        if (ImGui::Button(tr("ai.connect.cancel").c_str(), ImVec2(92.0f * s, 34.0f * s))) {
            ctx.showAiConnect = false;
        }
        ImGui::Spacing();

        // ---- advanced: permission / context / bridge ----
        if (ImGui::CollapsingHeader(tr("ai.advanced.title").c_str())) {
            ImGui::TextUnformatted(tr("ai.permission").c_str());
            ImGui::SameLine();
            ImGui::SetNextItemWidth(180.0f * s);
            const AiPermission currentPermission = cfg.permission;
            if (ImGui::BeginCombo("##ai_perm",
                                  tr(ai::PermissionDisplayKey(currentPermission)).c_str())) {
                const AiPermission tiers[3] = {AiPermission::ReadOnly,
                                               AiPermission::ConfirmEveryTime,
                                               AiPermission::AutoApproveLowRisk};
                for (AiPermission tier : tiers) {
                    if (ImGui::Selectable(tr(ai::PermissionDisplayKey(tier)).c_str(),
                                          tier == currentPermission)) {
                        rt.SetPermission(tier);
                        rt.SaveConfig();
                    }
                }
                ImGui::EndCombo();
            }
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
            ImGui::TextDisabled("%s: %d / %d  |  %s: %d", tr("ai.budget").c_str(),
                                rt.Budget().UsedToday(), rt.Budget().MaxPerDay(),
                                tr("ai.budget.per_request").c_str(), rt.Budget().MaxPerRequest());
            ImGui::Separator();
            ImGui::TextUnformatted(tr("ai.bridge.title").c_str());
            ImGui::TextWrapped("%s", tr("ai.bridge.desc").c_str());
            bool bridgeOn = rt.IsBridgeEnabled();
            if (ImGui::Checkbox(tr("ai.bridge.enable").c_str(), &bridgeOn)) {
                std::string message;
                if (rt.SetBridgeEnabled(bridgeOn, &message)) {
                    rt.SaveConfig();
                }
                ctx.statusMessage = message;
            }
            if (rt.IsBridgeEnabled()) {
                const std::string endpoint =
                    "http://127.0.0.1:" + std::to_string(rt.BridgePort()) + "/mcp";
                ImGui::TextDisabled("Endpoint: %s", endpoint.c_str());
                ImGui::TextDisabled("%s: %s", tr("ai.bridge.token").c_str(),
                                    rt.BridgeToken().c_str());
                if (ImGui::SmallButton(tr("ai.bridge.copy_endpoint").c_str())) {
                    ImGui::SetClipboardText(endpoint.c_str());
                }
                ImGui::SameLine();
                if (ImGui::SmallButton(tr("ai.bridge.copy").c_str())) {
                    ImGui::SetClipboardText(rt.BridgeToken().c_str());
                }
                ImGui::SameLine();
                if (ImGui::SmallButton(tr("ai.bridge.copy_config").c_str())) {
                    const std::string snippet =
                        "Endpoint: " + endpoint + "\nAuthorization: Bearer " + rt.BridgeToken() +
                        "\nProtocol: MCP-style JSON-RPC over HTTP (POST /mcp: initialize, "
                        "tools/list, tools/call)\n";
                    ImGui::SetClipboardText(snippet.c_str());
                }
                ImGui::TextWrapped("%s", tr("ai.bridge.instructions").c_str());
            }
        }
    }
    ImGui::End();
}

void DrawMcpSection(EditorContext& ctx, AiRuntime& rt) {
    ai::McpMonitor& monitor = rt.Monitor();
    monitor.Tick();
    const float s = ctx.uiScale > 0.0f ? ctx.uiScale : 1.0f;

    if (!ImGui::CollapsingHeader("MCP 状态 / 活动流", ImGuiTreeNodeFlags_DefaultOpen)) return;

    // ---- action buttons ----
    if (ImGui::SmallButton("刷新")) monitor.Refresh();
    ImGui::SameLine();
    if (ImGui::SmallButton("启动 HTTP MCP")) {
        std::string err;
        if (monitor.StartHttp(&err)) ctx.statusMessage = "HTTP MCP 启动中，稍后自动刷新";
        else ctx.statusMessage = "启动 HTTP MCP 失败：" + err;
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("停止 HTTP")) {
        std::string err;
        if (monitor.StopHttp(&err)) ctx.statusMessage = "已请求停止 HTTP MCP";
        else ctx.statusMessage = "停止 HTTP MCP 失败：" + err;
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("安装到客户端")) {
        std::string err;
        if (monitor.InstallClients(&err)) ctx.statusMessage = "已调用 install_mcp.ps1（auto）";
        else ctx.statusMessage = "安装脚本执行失败：" + err;
    }
    ImGui::SameLine();
    ImGui::TextDisabled("日志目录: %s", monitor.LogDir().c_str());

    // ---- server cards ----
    const std::vector<ai::McpServerInfo>& servers = monitor.Servers();
    if (servers.empty()) {
        ImGui::TextDisabled("未检测到 MCP 服务，点击「启动 HTTP MCP」或「安装到客户端」");
    } else {
        for (const ai::McpServerInfo& srv : servers) {
            ImGui::PushID(srv.pid);
            const ImVec4 stateColor = srv.alive ? theme::GodotTheme::SuccessColor()
                                                : theme::GodotTheme::ErrorColor();
            ImGui::TextColored(stateColor, "[%s] %s  pid=%d  port=%d  client=%s  v%s",
                               srv.alive ? "存活" : "过期", srv.transport.c_str(), srv.pid,
                               srv.port, srv.client.c_str(), srv.version.c_str());
            ImGui::TextDisabled("  工程: %s", srv.projectRoot.c_str());
            const double age = ai::McpMonitor::NowSeconds() - srv.lastHeartbeat;
            ImGui::TextDisabled("  心跳 %.0f 秒前 · 调用 %d 次", age, srv.callCount);
            if (!srv.lastCallTool.empty()) {
                ImGui::TextDisabled("  最近调用: %s %s %d ms", srv.lastCallTool.c_str(),
                                   srv.lastCallOk ? "ok" : "失败", srv.lastCallDurationMs);
            }
            ImGui::PopID();
        }
    }

    // ---- activity stream ----
    ImGui::Separator();
    ImGui::TextDisabled("活动流（最近 %d 条，ai_request/ai_response 以气泡显示）",
                        ai::McpMonitor::kMaxEvents);
    const std::vector<ai::McpActivityEvent>& events = monitor.Events();
    static size_t s_lastActivityCount = 0;
    const bool activityAppended = events.size() != s_lastActivityCount;
    s_lastActivityCount = events.size();
    // Screenshot aid (GE_AI_MCP_SHOT=1): taller stream + outer scroll so bubbles are captured.
    static const bool shotMode = std::getenv("GE_AI_MCP_SHOT") != nullptr;
    const float activityHeight = (shotMode ? 420.0f : 158.0f) * s;
    ImGui::BeginChild("##mcp_activity", ImVec2(0.0f, activityHeight), true);
    if (events.empty()) {
        ImGui::TextDisabled("暂无活动：在 MCP 客户端调用工具后，这里会实时显示");
    } else {
        for (const ai::McpActivityEvent& ev : events) {
            std::time_t t = static_cast<std::time_t>(ev.ts);
            std::tm tmv{};
#if defined(_WIN32)
            localtime_s(&tmv, &t);
#else
            localtime_r(&t, &tmv);
#endif
            char timeBuf[16];
            std::strftime(timeBuf, sizeof(timeBuf), "%H:%M:%S", &tmv);

            if (ev.kind == "ai_request") {
                ImGui::PushStyleColor(ImGuiCol_Text, theme::GodotTheme::AccentColor());
                ImGui::TextUnformatted("我（MCP 客户端）");
                ImGui::PopStyleColor();
                ImGui::PushTextWrapPos(0.0f);
                ImGui::TextWrapped("%s", ev.summary.c_str());
                ImGui::PopTextWrapPos();
            } else if (ev.kind == "ai_response") {
                ImGui::PushStyleColor(ImGuiCol_Text, theme::GodotTheme::SuccessColor());
                ImGui::TextUnformatted("AI 回复");
                ImGui::PopStyleColor();
                ImGui::PushTextWrapPos(0.0f);
                ImGui::TextWrapped("%s", ev.summary.c_str());
                ImGui::PopTextWrapPos();
            } else {
                const ImVec4 color = ev.hasOk
                                         ? (ev.ok ? theme::GodotTheme::SuccessColor()
                                                  : theme::GodotTheme::ErrorColor())
                                         : theme::GodotTheme::TextDimColor();
                ImGui::PushStyleColor(ImGuiCol_Text, color);
                ImGui::Text("[%s] %s %s%s", timeBuf, ev.kind.c_str(), ev.tool.c_str(),
                            ev.hasOk ? (ev.ok ? " ok" : " FAIL") : "");
                ImGui::PopStyleColor();
                if (!ev.summary.empty()) {
                    ImGui::PushStyleColor(ImGuiCol_Text, theme::GodotTheme::TextDimColor());
                    ImGui::PushTextWrapPos(0.0f);
                    ImGui::TextWrapped("    %s", ev.summary.c_str());
                    ImGui::PopTextWrapPos();
                    ImGui::PopStyleColor();
                }
            }
            ImGui::Spacing();
        }
        const bool nearBottom = ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 24.0f;
        if (activityAppended || nearBottom) {
            ImGui::SetScrollHereY(1.0f);
        }
    }
    ImGui::EndChild();
    if (shotMode) {
        // Reveal the activity stream inside the outer AI workspace/panel scroll.
        ImGui::SetScrollHereY(1.0f);
    }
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
    const float s = ctx.uiScale > 0.0f ? ctx.uiScale : 1.0f;
    const AiProviderConfig* active = cfg.ActiveProvider();
    const bool usingMock = cfg.IsUsingMockProvider();

    // ---- connection banner (newbie friendly) ----
    if (usingMock) {
        ImGui::PushStyleColor(ImGuiCol_Text, theme::GodotTheme::WarnColor());
        ImGui::TextUnformatted(tr("ai.mock_banner.title").c_str());
        ImGui::PopStyleColor();
        ImGui::TextWrapped("%s", tr("ai.mock_banner.desc").c_str());
        if (ui::IconTextButton("ai_connect_open", ui::Icon::Settings,
                               tr("ai.connect.open").c_str(), ImVec2(ImGui::CalcTextSize(tr("ai.connect.open").c_str()).x + 44.0f * s, 0.0f), false, true)) {
            ctx.showAiConnect = true;
        }
        ImGui::SameLine();
        if (ImGui::SmallButton(tr("ai.advanced.button").c_str())) ctx.showAiConnect = true;
    } else if (active != nullptr) {
        const std::string displayName = ProviderDisplayName(*active);
        ImGui::TextColored(theme::GodotTheme::SuccessColor(), "%s: %s", tr("ai.connected").c_str(),
                           displayName.c_str());
        ImGui::SameLine();
        ImGui::TextDisabled("· %s", active->model.c_str());
        if (ui::IconTextButton("ai_test_conn", ui::Icon::Play, tr("ai.test_connection").c_str(),
                               ImVec2(ImGui::CalcTextSize(tr("ai.test_connection").c_str()).x + 44.0f * s, 0.0f))) {
            rt.StartConnectionTest(*active);
        }
        ImGui::SameLine();
        if (ui::IconTextButton("ai_open_settings", ui::Icon::Settings,
                               tr("ai.settings.button").c_str(), ImVec2(ImGui::CalcTextSize(tr("ai.settings.button").c_str()).x + 44.0f * s, 0.0f))) {
            ctx.showAiConnect = true;
        }
        const AiConnectionTestState testState = rt.ConnectionTestState();
        if (testState == AiConnectionTestState::Running) {
            ImGui::TextColored(theme::GodotTheme::AccentColor(), "%s",
                               tr("ai.connect.testing").c_str());
        } else if (testState == AiConnectionTestState::Success) {
            ImGui::TextColored(theme::GodotTheme::SuccessColor(), "%s: %s",
                               tr("ai.connect.test_ok").c_str(),
                               rt.ConnectionTestMessage().c_str());
        } else if (testState == AiConnectionTestState::Failed) {
            ImGui::TextColored(theme::GodotTheme::ErrorColor(), "%s: %s",
                               tr("ai.connect.test_failed").c_str(),
                               rt.ConnectionTestMessage().c_str());
        }
        ImGui::TextDisabled("%s: %s  ·  %s: %d / %d", tr("ai.permission").c_str(),
                            tr(ai::PermissionDisplayKey(cfg.permission)).c_str(),
                            tr("ai.budget").c_str(), rt.Budget().UsedToday(),
                            rt.Budget().MaxPerDay());
    }
    ImGui::Separator();

    const ai::AgentTurnResult& last = rt.Core().LastResult();
    if (last.degraded) {
        ImGui::TextColored(theme::GodotTheme::WarnColor(), "%s", tr("ai.degraded").c_str());
    }
    if (rt.IsTurnRunning()) {
        ImGui::TextColored(theme::GodotTheme::AccentColor(), "%s", tr("ai.thinking").c_str());
    }
    if (!rt.LastError().empty()) {
        ImGui::TextColored(theme::GodotTheme::ErrorColor(), "%s", rt.LastError().c_str());
    }

    // ---- chat history ----
    const float footerHeight = 150.0f * s;
    const float historyHeight = fillHeight ? ImGui::GetContentRegionAvail().y - footerHeight
                                           : 220.0f * s;
    ImGui::PushStyleColor(ImGuiCol_ChildBg, theme::GodotTheme::BaseColor());
    if (ImGui::BeginChild("##chat_history",
                          ImVec2(0.0f, historyHeight > 80.0f * s ? historyHeight : 80.0f * s), true)) {
        const auto& history = rt.Core().History();
        if (history.empty()) {
            ImGui::TextColored(theme::GodotTheme::AccentColor(), "%s",
                               tr("ai.welcome.title").c_str());
            ImGui::TextWrapped("%s", tr("ai.welcome.desc").c_str());
            ImGui::TextWrapped("%s", usingMock ? tr("ai.welcome.mock_hint").c_str()
                                               : tr("ai.welcome.ready_hint").c_str());
            ImGui::Spacing();
            struct Suggestion {
                const char* labelKey;
                const char* promptKey;
            };
            const Suggestion suggestions[] = {
                {"ai.suggest.scene.label", "ai.suggest.scene.prompt"},
                {"ai.suggest.script.label", "ai.suggest.script.prompt"},
                {"ai.suggest.errors.label", "ai.suggest.errors.prompt"},
            };
            const bool running = rt.IsTurnRunning();
            for (const Suggestion& item : suggestions) {
                if (running) ImGui::BeginDisabled(true);
                if (ImGui::SmallButton(tr(item.labelKey).c_str())) {
                    rt.SendUserMessage(tr(item.promptKey));
                }
                if (running) ImGui::EndDisabled();
                ImGui::SameLine();
            }
            ImGui::NewLine();
            if (usingMock) {
                if (ImGui::Button(tr("ai.connect.open").c_str())) ctx.showAiConnect = true;
            }
        }
        for (const auto& message : history) {
            switch (message.role) {
                case ai::AiRole::User:
                    ImGui::TextColored(theme::GodotTheme::AccentColor(), "%s",
                                       tr("ai.role.user").c_str());
                    ImGui::TextWrapped("%s", message.content.c_str());
                    break;
                case ai::AiRole::Assistant:
                    ImGui::TextColored(theme::GodotTheme::SuccessColor(), "%s",
                                       tr("ai.role.assistant").c_str());
                    if (!message.content.empty()) {
                        ImGui::TextWrapped("%s", message.content.c_str());
                    }
                    for (const auto& call : message.toolCalls) {
                        ImGui::TextDisabled("  -> %s %.120s", call.name.c_str(),
                                            call.arguments.c_str());
                    }
                    break;
                case ai::AiRole::Tool:
                    ImGui::PushStyleColor(ImGuiCol_Text, message.isError
                                                             ? theme::GodotTheme::ErrorColor()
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

    // ---- MCP status + live activity stream ----
    DrawMcpSection(ctx, rt);

    // ---- input box ----
    static char input[2048] = "";
    ImGui::InputTextMultiline("##ai_input", input, sizeof(input), ImVec2(-1.0f, 58.0f * s));
    const bool running = rt.IsTurnRunning();
    if (running) ImGui::BeginDisabled(true);
    if (ui::IconTextButton("ai_send", ui::Icon::Sparkle, tr("ai.send").c_str(),
                           ImVec2(ImGui::CalcTextSize(tr("ai.send").c_str()).x + 44.0f * s, 0.0f), false, true)) {
        const std::string text = TrimCopy(input);
        if (!text.empty() && rt.SendUserMessage(text)) {
            input[0] = '\0';
            ctx.SetWorkspace(Workspace::AI);
        }
    }
    if (running) ImGui::EndDisabled();
    ImGui::SameLine();
    if (!running) ImGui::BeginDisabled(true);
    if (ui::IconTextButton("ai_stop", ui::Icon::Stop, tr("ai.stop").c_str(),
                           ImVec2(ImGui::CalcTextSize(tr("ai.stop").c_str()).x + 44.0f * s, 0.0f), false, false, true)) {
        rt.CancelTurn();
        ctx.statusMessage = "AI stop requested";
    }
    if (!running) ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::TextDisabled("%s", tr("ai.input_hint").c_str());

    ImGui::PopID();
}

} // namespace

void DrawAiConnectWindow(EditorContext& ctx) { DrawAiConnectWindowInternal(ctx); }

void DrawAiPanel(EditorContext& ctx) {
    if (ctx.aiRuntime == nullptr) return;
    if (!ImGui::Begin(ui::StableWindowTitle(tr("panel.ai"), "panel_ai").c_str())) {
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
void DrawAiConnectWindow(EditorContext& ctx) { (void)ctx; }
bool SendLogToAi(EditorContext& ctx, const std::string& logLine) {
    (void)ctx;
    (void)logLine;
    return false;
}
} // namespace ge::editor

#endif
