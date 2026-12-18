#include "editor/welcome/WelcomeScreen.h"

#include "core/ErrorCode.h"
#include "core/Version.h"
#include "editor/i18n/I18n.h"
#include "editor/shell/EditorContext.h"
#include "editor/theme/GodotTheme.h"
#include "log/Logger.h"
#include "platform/Desktop.h"
#include "platform/FileSystem.h"
#include "platform/Paths.h"
#include "scene/ProjectTemplate.h"

#include "nlohmann/json.hpp"
#include "imgui.h"

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

namespace ge::editor {

std::string RecentProjectsSettingsPath() {
    return fs::JoinPath(paths::EngineRoot(), "user_settings.json");
}

std::vector<std::string> LoadRecentProjectsFromFile(const std::string& settingsPath) {
    std::vector<std::string> out;
    std::string text;
    if (!fs::ReadTextFile(settingsPath, text)) return out;
    const nlohmann::json doc = nlohmann::json::parse(text, nullptr, false);
    if (doc.is_discarded() || !doc.is_object()) return out;
    if (doc.contains("recent_projects") && doc["recent_projects"].is_array()) {
        for (const auto& value : doc["recent_projects"]) {
            if (!value.is_string()) continue;
            const std::string normalized = fs::Normalize(value.get<std::string>());
            if (!normalized.empty()) out.push_back(normalized);
        }
    }
    return out;
}

bool AddRecentProjectToFile(const std::string& settingsPath, const std::string& projectDir,
                            size_t maxCount) {
    if (projectDir.empty() || maxCount == 0) return false;
    const std::string normalized = fs::Normalize(fs::Absolute(projectDir));
    if (normalized.empty()) return false;
    nlohmann::json doc = nlohmann::json::object();
    std::string text;
    if (fs::ReadTextFile(settingsPath, text)) {
        const nlohmann::json parsed = nlohmann::json::parse(text, nullptr, false);
        if (!parsed.is_discarded() && parsed.is_object()) doc = parsed;
    }
    std::vector<std::string> recent;
    recent.push_back(normalized);
    if (doc.contains("recent_projects") && doc["recent_projects"].is_array()) {
        for (const auto& value : doc["recent_projects"]) {
            if (!value.is_string()) continue;
            const std::string existing = fs::Normalize(fs::Absolute(value.get<std::string>()));
            if (existing.empty() || existing == normalized) continue;
            if (std::find(recent.begin(), recent.end(), existing) != recent.end()) continue;
            recent.push_back(existing);
            if (recent.size() >= maxCount) break;
        }
    }
    doc["recent_projects"] = recent;
    fs::CreateParentDirectories(settingsPath);
    return fs::WriteTextFile(settingsPath, doc.dump(2) + "\n");
}

std::vector<std::string> LoadRecentProjects() {
    return LoadRecentProjectsFromFile(RecentProjectsSettingsPath());
}

void RememberRecentProject(const std::string& projectDir) {
    AddRecentProjectToFile(RecentProjectsSettingsPath(), projectDir, 8);
}

namespace {

using namespace ge::editor::theme;

// Shorthand accessors for the GodotTheme palette (static members require the class scope).
ImVec4 AccentColor() { return GodotTheme::AccentColor(); }
ImVec4 AccentHover() { return GodotTheme::AccentHover(); }
ImVec4 AccentActive() { return GodotTheme::AccentActive(); }
ImVec4 PanelColor() { return GodotTheme::PanelColor(); }
ImVec4 PanelHeaderColor() { return GodotTheme::PanelHeaderColor(); }
ImVec4 TextColor() { return GodotTheme::TextColor(); }
ImVec4 TextDimColor() { return GodotTheme::TextDimColor(); }
ImVec4 BorderColor() { return GodotTheme::BorderColor(); }
ImVec4 SeparatorColor() { return GodotTheme::SeparatorColor(); }
ImVec4 WarnColor() { return GodotTheme::WarnColor(); }

ImU32 ToU32(const ImVec4& c, float alphaOverride = -1.0f) {
    auto ch = [](float v) -> unsigned {
        if (v < 0.0f) v = 0.0f;
        if (v > 1.0f) v = 1.0f;
        return static_cast<unsigned>(v * 255.0f + 0.5f);
    };
    const float a = alphaOverride >= 0.0f ? alphaOverride : c.w;
    return IM_COL32(ch(c.x), ch(c.y), ch(c.z), ch(a));
}

// Modern rounded card with title + wrapped description; returns true when clicked.
bool ActionCard(const char* id, const char* title, const char* desc, bool primary,
                const ImVec2& size, float s) {
    ImGui::PushID(id);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool pressed = ImGui::InvisibleButton("##card", size);
    const bool hovered = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p2(p.x + size.x, p.y + size.y);
    ImVec4 fill = primary ? ImVec4(AccentColor().x, AccentColor().y, AccentColor().z,
                                   hovered ? 0.34f : 0.22f)
                          : ImVec4(PanelColor().x, PanelColor().y, PanelColor().z, 1.0f);
    if (!primary && hovered) fill = PanelHeaderColor();
    dl->AddRectFilled(p, p2, ToU32(fill), 12.0f * s);
    const ImVec4 border = (hovered || primary) ? AccentColor() : BorderColor();
    dl->AddRect(p, p2, ToU32(ImVec4(border.x, border.y, border.z, hovered ? 1.0f : 0.75f)),
                12.0f * s, 0, (hovered ? 2.0f : 1.0f) * s);
    ImFont* font = ImGui::GetFont();
    const float fs = font->FontSize;
    const float pad = 18.0f * s;
    dl->AddText(font, fs, ImVec2(p.x + pad, p.y + 16.0f * s), ToU32(TextColor()), title);
    dl->AddText(font, fs * 0.92f, ImVec2(p.x + pad, p.y + 16.0f * s + fs + 8.0f * s),
                ToU32(TextDimColor()), desc, nullptr, size.x - pad * 2.0f);
    ImGui::PopID();
    return pressed;
}

// Compact row used for recent projects and template selection.
bool RowCard(const char* id, const char* title, const char* subtitle, bool selected,
             const ImVec2& size, float s) {
    ImGui::PushID(id);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool pressed = ImGui::InvisibleButton("##row", size);
    const bool hovered = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p2(p.x + size.x, p.y + size.y);
    ImVec4 fill = PanelColor();
    if (selected) fill = ImVec4(AccentColor().x, AccentColor().y, AccentColor().z, 0.22f);
    else if (hovered) fill = PanelHeaderColor();
    dl->AddRectFilled(p, p2, ToU32(fill), 9.0f * s);
    const ImVec4 border = (selected || hovered) ? AccentColor() : BorderColor();
    dl->AddRect(p, p2, ToU32(ImVec4(border.x, border.y, border.z, selected ? 1.0f : 0.7f)),
                9.0f * s, 0, selected ? 2.0f * s : 1.0f * s);
    ImFont* font = ImGui::GetFont();
    const float fs = font->FontSize;
    const float pad = 14.0f * s;
    const float titleY = subtitle != nullptr && subtitle[0] != '\0'
                             ? p.y + (size.y - fs * 2.15f) * 0.5f
                             : p.y + (size.y - fs) * 0.5f;
    dl->AddText(font, fs, ImVec2(p.x + pad, titleY), ToU32(TextColor()), title);
    if (subtitle != nullptr && subtitle[0] != '\0') {
        dl->AddText(font, fs * 0.88f, ImVec2(p.x + pad, titleY + fs + 1.0f * s),
                    ToU32(TextDimColor()), subtitle, nullptr, size.x - pad * 2.0f);
    }
    ImGui::PopID();
    return pressed;
}

} // namespace

void DrawWelcomeScreen(EditorContext& ctx, bool& showWelcome) {
    static bool s_initialized = false;
    static int s_page = 0; // 0 = hub, 1 = new project
    static std::vector<std::string> s_recent;
    static std::vector<ProjectTemplateInfo> s_templates;
    static std::string s_selectedTemplate;
    static char s_name[128] = "MyGame";
    static char s_dest[512] = "";
    static char s_openDir[512] = "";
    static bool s_destTouched = false;
    static std::string s_message;

    const float s = ctx.uiScale > 0.0f ? ctx.uiScale : 1.0f;
    if (!s_initialized) {
        s_initialized = true;
        s_recent = LoadRecentProjects();
        s_templates = ProjectTemplate::ListTemplates();
        if (!s_templates.empty()) s_selectedTemplate = s_templates.front().id;
        const std::string defaultDest =
            fs::JoinPath(paths::EngineRoot(),
                         "projects/" + ProjectTemplate::SanitizeProjectDirName(s_name));
        std::snprintf(s_dest, sizeof(s_dest), "%s", defaultDest.c_str());
    }

    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->Pos);
    ImGui::SetNextWindowSize(vp->Size);
    const ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoCollapse |
        ImGuiWindowFlags_NoBringToFrontOnFocus;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::Begin("##WelcomeHub", nullptr, flags);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 winMin = vp->Pos;
    const ImVec2 winMax(vp->Pos.x + vp->Size.x, vp->Pos.y + vp->Size.y);
    dl->AddRectFilledMultiColor(winMin, winMax, IM_COL32(18, 24, 34, 255), IM_COL32(18, 24, 34, 255),
                                IM_COL32(10, 13, 18, 255), IM_COL32(10, 13, 18, 255));
    // Subtle accent glow behind the header.
    dl->AddCircleFilled(ImVec2(winMin.x + vp->Size.x * 0.22f, winMin.y + 30.0f * s),
                        260.0f * s, IM_COL32(78, 136, 199, 26), 64);

    const float contentW = std::min(vp->Size.x * 0.84f, 1040.0f * s);
    const float x0 = (vp->Size.x - contentW) * 0.5f;
    float y = 48.0f * s;

    // ---- header: logo badge + wordmark + tagline ----
    const ImVec2 logoPos(winMin.x + x0, winMin.y + y);
    const float logoSize = 52.0f * s;
    dl->AddRectFilled(logoPos, ImVec2(logoPos.x + logoSize, logoPos.y + logoSize),
                      ToU32(AccentColor()), 14.0f * s);
    dl->AddRect(logoPos, ImVec2(logoPos.x + logoSize, logoPos.y + logoSize),
                IM_COL32(255, 255, 255, 36), 14.0f * s, 0, 1.5f * s);
    ImFont* titleFont = theme::GodotTheme::TitleFont();
    if (titleFont != nullptr) {
        ImGui::PushFont(titleFont);
        const char* g = "G";
        const ImVec2 gs = ImGui::CalcTextSize(g);
        dl->AddText(ImVec2(logoPos.x + (logoSize - gs.x) * 0.5f, logoPos.y + (logoSize - gs.y) * 0.5f),
                    IM_COL32(255, 255, 255, 255), g);
        ImGui::SetCursorPos(ImVec2(x0 + logoSize + 16.0f * s, y - 6.0f * s));
        ImGui::TextUnformatted("GEngine");
        ImGui::PopFont();
    } else {
        ImGui::SetCursorPos(ImVec2(x0 + logoSize + 14.0f * s, y + 12.0f * s));
        ImGui::TextUnformatted("GEngine");
    }
    ImGui::SetCursorPos(ImVec2(x0 + logoSize + 16.0f * s, y + 38.0f * s));
    ImGui::TextColored(TextDimColor(), "%s", tr("welcome.tagline").c_str());

    y += logoSize + 26.0f * s;
    dl->AddLine(ImVec2(winMin.x + x0, winMin.y + y), ImVec2(winMin.x + x0 + contentW, winMin.y + y),
                ToU32(ImVec4(SeparatorColor().x, SeparatorColor().y, SeparatorColor().z, 1.0f)),
                1.0f * s);
    y += 20.0f * s;

    bool enterEditor = false;
    auto tryOpenProject = [&](const std::string& rawDir) -> bool {
        const std::string dir = fs::Normalize(fs::Absolute(rawDir));
        if (dir.empty()) return false;
        if (!fs::IsRegularFile(fs::JoinPath(dir, "project.geproj"))) {
            s_message = tr("welcome.recent_missing") + ": " + dir;
            return false;
        }
        if (!ctx.openProject || !ctx.openProject(dir)) {
            s_message = tr("welcome.create_failed") + ": " + dir;
            return false;
        }
        RememberRecentProject(dir);
        s_recent = LoadRecentProjects();
        s_message.clear();
        return true;
    };

    const float footerY = vp->Size.y - 58.0f * s;
    const float messageY = vp->Size.y - 88.0f * s;

    if (s_page == 0) {
        ImGui::SetCursorPos(ImVec2(x0, y));
        ImGui::TextColored(TextDimColor(), "%s", tr("welcome.subtitle").c_str());
        y += 32.0f * s;

        const float gap = 16.0f * s;
        const float cardW = (contentW - gap) * 0.5f;
        const float cardH = 106.0f * s;
        ImGui::SetCursorPos(ImVec2(x0, y));
        if (ActionCard("welcome_new", tr("welcome.new_project").c_str(),
                       tr("welcome.new_project_desc").c_str(), true, ImVec2(cardW, cardH), s)) {
            s_page = 1;
            s_message.clear();
        }
        ImGui::SetCursorPos(ImVec2(x0 + cardW + gap, y));
        if (ActionCard("welcome_sample", tr("welcome.open_sample").c_str(),
                       tr("welcome.open_sample_desc").c_str(), false, ImVec2(cardW, cardH), s)) {
            enterEditor = true;
            s_message.clear();
        }
        y += cardH + 24.0f * s;

        // ---- open-from-folder row ----
        ImGui::SetCursorPos(ImVec2(x0, y));
        ImGui::TextUnformatted(tr("welcome.open_folder").c_str());
        y += ImGui::GetFrameHeight() + 6.0f * s;
        const float openBtnW = 96.0f * s;
        const float browseW = 88.0f * s;
        ImGui::SetCursorPos(ImVec2(x0, y));
        ImGui::SetNextItemWidth(contentW - openBtnW - browseW - 20.0f * s);
        ImGui::InputTextWithHint("##welcome_open_dir", tr("welcome.open_folder_hint").c_str(),
                                 s_openDir, sizeof(s_openDir));
        const bool enterPressed = ImGui::IsKeyPressed(ImGuiKey_Enter, false) &&
                                  ImGui::IsItemFocused();
        ImGui::SetCursorPos(ImVec2(x0 + contentW - openBtnW - browseW - 10.0f * s, y));
        if (ImGui::Button(tr("common.browse").c_str(), ImVec2(browseW, 0.0f))) {
            std::string picked;
            if (platform::PickFolder(picked, tr("welcome.open_folder"))) {
                std::snprintf(s_openDir, sizeof(s_openDir), "%s", picked.c_str());
            }
        }
        ImGui::SetCursorPos(ImVec2(x0 + contentW - openBtnW, y));
        if (ImGui::Button(tr("welcome.open").c_str(), ImVec2(openBtnW, 0.0f)) || enterPressed) {
            if (tryOpenProject(s_openDir)) enterEditor = true;
        }
        y += ImGui::GetFrameHeight() + 20.0f * s;

        // ---- recent projects ----
        ImGui::SetCursorPos(ImVec2(x0, y));
        ImGui::TextUnformatted(tr("welcome.recent").c_str());
        y += ImGui::GetFrameHeight() + 6.0f * s;
        if (s_recent.empty()) {
            ImGui::SetCursorPos(ImVec2(x0, y));
            ImGui::TextDisabled("%s", tr("welcome.no_recent").c_str());
        } else {
            const float rowH = 48.0f * s;
            const float rowGap = 8.0f * s;
            const float limitY = std::max(y + rowH, messageY - 12.0f * s);
            int maxRows = static_cast<int>((limitY - y + rowGap) / (rowH + rowGap));
            maxRows = std::clamp(maxRows, 0, 5);
            const int count = std::min<int>(static_cast<int>(s_recent.size()), maxRows);
            for (int i = 0; i < count; ++i) {
                const std::string& dir = s_recent[static_cast<size_t>(i)];
                const std::string label = fs::FileName(dir);
                ImGui::SetCursorPos(ImVec2(x0, y));
                if (RowCard(("recent_" + std::to_string(i)).c_str(), label.c_str(), dir.c_str(),
                            false, ImVec2(contentW, rowH), s)) {
                    if (tryOpenProject(dir)) enterEditor = true;
                }
                y += rowH + rowGap;
            }
        }
    } else {
        // ---- new project page ----
        ImGui::SetCursorPos(ImVec2(x0, y));
        ImGui::TextColored(TextDimColor(), "%s", tr("welcome.templates").c_str());
        const float backW = 88.0f * s;
        ImGui::SetCursorPos(ImVec2(x0 + contentW - backW, y - 4.0f * s));
        if (ImGui::Button(tr("welcome.back").c_str(), ImVec2(backW, 0.0f))) {
            s_page = 0;
            s_message.clear();
        }
        y += ImGui::GetFrameHeight() + 10.0f * s;

        if (s_templates.empty()) {
            ImGui::SetCursorPos(ImVec2(x0, y));
            ImGui::TextDisabled("%s", tr("welcome.template_missing").c_str());
            y += ImGui::GetFrameHeight() + 10.0f * s;
        } else {
            const float rowH = 72.0f * s;
            for (size_t i = 0; i < s_templates.size(); ++i) {
                const ProjectTemplateInfo& info = s_templates[i];
                const bool selected = info.id == s_selectedTemplate;
                const std::string subtitle =
                    (info.description.empty() ? info.id : info.description + "  ·  " + info.id);
                ImGui::SetCursorPos(ImVec2(x0, y));
                if (RowCard(("template_" + info.id).c_str(),
                            info.name.empty() ? info.id.c_str() : info.name.c_str(),
                            subtitle.c_str(), selected, ImVec2(contentW, rowH), s)) {
                    s_selectedTemplate = info.id;
                    s_message.clear();
                }
                y += rowH + 8.0f * s;
            }
            y += 8.0f * s;
        }

        const float labelH = ImGui::GetFrameHeight() + 6.0f * s;
        ImGui::SetCursorPos(ImVec2(x0, y));
        ImGui::TextUnformatted(tr("welcome.project_name").c_str());
        y += labelH;
        ImGui::SetCursorPos(ImVec2(x0, y));
        ImGui::SetNextItemWidth(contentW);
        if (ImGui::InputText("##welcome_name", s_name, sizeof(s_name))) {
            if (!s_destTouched) {
                const std::string defaultDest =
                    fs::JoinPath(paths::EngineRoot(),
                                 "projects/" + ProjectTemplate::SanitizeProjectDirName(s_name));
                std::snprintf(s_dest, sizeof(s_dest), "%s", defaultDest.c_str());
            }
        }
        y += ImGui::GetFrameHeight() + 14.0f * s;

        ImGui::SetCursorPos(ImVec2(x0, y));
        ImGui::TextUnformatted(tr("welcome.project_dir").c_str());
        y += labelH;
        ImGui::SetCursorPos(ImVec2(x0, y));
        const float destBrowseW = 88.0f * s;
        ImGui::SetNextItemWidth(contentW - destBrowseW - 10.0f * s);
        if (ImGui::InputText("##welcome_dest", s_dest, sizeof(s_dest))) {
            s_destTouched = true;
        }
        ImGui::SameLine();
        if (ImGui::Button(tr("common.browse").c_str(), ImVec2(destBrowseW, 0.0f))) {
            std::string picked;
            if (platform::PickFolder(picked, tr("welcome.project_dir"))) {
                std::snprintf(s_dest, sizeof(s_dest), "%s", picked.c_str());
                s_destTouched = true;
            }
        }
        y += ImGui::GetFrameHeight() + 22.0f * s;

        const float createW = 172.0f * s;
        ImGui::SetCursorPos(ImVec2(x0, y));
        ImGui::PushStyleColor(ImGuiCol_Button, AccentColor());
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, AccentHover());
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, AccentActive());
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 1.0f, 1.0f, 1.0f));
        const bool createClicked = ImGui::Button(tr("welcome.create_and_open").c_str(),
                                                 ImVec2(createW, 38.0f * s));
        ImGui::PopStyleColor(4);
        if (createClicked) {
            if (s_selectedTemplate.empty()) {
                s_message = tr("welcome.template_missing");
            } else {
                const TemplateCreateResult res =
                    ProjectTemplate::CreateProject(s_selectedTemplate, s_name, s_dest);
                if (!res.ok) {
                    s_message = std::string(tr("welcome.create_failed")) + ": " + res.message;
                } else {
                    RememberRecentProject(res.projectDir);
                    s_recent = LoadRecentProjects();
                    if (tryOpenProject(res.projectDir)) {
                        enterEditor = true;
                    }
                }
            }
        }
        y += 38.0f * s + 18.0f * s;
        if (!s_message.empty()) {
            ImGui::SetCursorPos(ImVec2(x0, std::min(y, messageY)));
            ImGui::PushStyleColor(ImGuiCol_Text, WarnColor());
            ImGui::TextWrapped("%s", s_message.c_str());
            ImGui::PopStyleColor();
        }
    }

    if (s_page == 0 && !s_message.empty()) {
        ImGui::SetCursorPos(ImVec2(x0, messageY));
        ImGui::PushStyleColor(ImGuiCol_Text, WarnColor());
        ImGui::TextWrapped("%s", s_message.c_str());
        ImGui::PopStyleColor();
    }

    // ---- footer ----
    ImGui::SetCursorPos(ImVec2(x0, footerY));
    ImGui::TextDisabled("GEngine v%s  ·  %s", kEngineVersion, tr("welcome.tagline").c_str());
    ImGui::SetCursorPos(ImVec2(x0, footerY + 22.0f * s));
    ImGui::TextDisabled("%s", tr("welcome.skip_hint").c_str());

    ImGui::End();
    ImGui::PopStyleVar();

    if (enterEditor) {
        s_page = 0;
        showWelcome = false;
    }
}

} // namespace ge::editor
