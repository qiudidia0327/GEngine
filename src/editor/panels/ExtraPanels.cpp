#include "editor/panels/Panels.h"

#include "build/AssetImport.h"
#include "build/BuildConfig.h"
#include "build/BuildPipeline.h"
#include "build/UpdateChecker.h"
#include "core/Version.h"
#include "editor/i18n/I18n.h"
#include "editor/onboarding/Onboarding.h"
#include "editor/shell/EditorContext.h"
#include "editor/theme/GodotTheme.h"
#include "editor/ui/Widgets.h"
#include "platform/Desktop.h"
#include "platform/FileSystem.h"
#include "platform/Paths.h"

#include "imgui.h"

#include <algorithm>
#include <cfloat>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace ge::editor {

using theme::GodotTheme;

namespace {

ImVec4 SeverityColor(ImportSeverity severity) {
    switch (severity) {
        case ImportSeverity::Error: return GodotTheme::ErrorColor();
        case ImportSeverity::Warn: return GodotTheme::WarnColor();
        default: return GodotTheme::AccentColor();
    }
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

std::string TrimText(const std::string& s) {
    size_t start = 0;
    while (start < s.size() && (s[start] == ' ' || s[start] == '\t' || s[start] == '\n' ||
                                s[start] == '\r')) {
        ++start;
    }
    size_t end = s.size();
    while (end > start && (s[end - 1] == ' ' || s[end - 1] == '\t' || s[end - 1] == '\n' ||
                           s[end - 1] == '\r')) {
        --end;
    }
    return s.substr(start, end - start);
}

std::string FormatBytes(uint64_t bytes) {
    char buf[64];
    if (bytes >= 1024ull * 1024ull) {
        std::snprintf(buf, sizeof(buf), "%.2f MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
    } else if (bytes >= 1024ull) {
        std::snprintf(buf, sizeof(buf), "%.1f KB", static_cast<double>(bytes) / 1024.0);
    } else {
        std::snprintf(buf, sizeof(buf), "%llu B", static_cast<unsigned long long>(bytes));
    }
    return buf;
}

// Converts an absolute path inside the project into a project-relative slash path.
std::string RelativeToProject(const std::string& path, const std::string& projectRoot) {
    const std::string norm = fs::Normalize(fs::Absolute(path));
    const std::string base = fs::Normalize(fs::Absolute(projectRoot));
    if (norm.size() > base.size() + 1 && norm.compare(0, base.size(), base) == 0 &&
        norm[base.size()] == '/') {
        return norm.substr(base.size() + 1);
    }
    return norm;
}

bool PlatformCard(const char* id, const std::string& title, const std::string& desc,
                  const std::string& badge, bool available, bool selected, const ImVec2& size,
                  float s) {
    ImGui::PushID(id);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool clicked = ImGui::InvisibleButton("##platform_card", size);
    const bool hovered = ImGui::IsItemHovered() && available;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p2(p.x + size.x, p.y + size.y);
    ImVec4 bg = GodotTheme::PanelColor();
    if (!available) {
        bg = ImVec4(bg.x, bg.y, bg.z, 0.55f);
    } else if (selected) {
        bg = ImVec4(GodotTheme::AccentColor().x, GodotTheme::AccentColor().y,
                    GodotTheme::AccentColor().z, 0.24f);
    } else if (hovered) {
        bg = GodotTheme::PanelHeaderColor();
    }
    dl->AddRectFilled(p, p2, ToU32(bg), 10.0f * s);
    const ImVec4 border = (selected && available) ? GodotTheme::AccentColor()
                                                  : (hovered ? GodotTheme::AccentHover()
                                                             : GodotTheme::BorderColor());
    dl->AddRect(p, p2, ToU32(ImVec4(border.x, border.y, border.z, available ? 1.0f : 0.6f)),
                10.0f * s, 0, selected ? 2.0f * s : 1.0f * s);
    ImFont* font = ImGui::GetFont();
    const float fs = font->FontSize;
    const ImVec4 titleColor = available ? GodotTheme::TextColor() : GodotTheme::TextDimColor();
    dl->AddText(font, fs, ImVec2(p.x + 14.0f * s, p.y + 12.0f * s), ToU32(titleColor), title.c_str());
    if (!badge.empty()) {
        const ImVec2 bs = font->CalcTextSizeA(fs * 0.8f, FLT_MAX, 0.0f, badge.c_str());
        const ImVec4 badgeColor = available ? GodotTheme::SuccessColor() : GodotTheme::TextDimColor();
        dl->AddText(font, fs * 0.8f,
                    ImVec2(p2.x - 12.0f * s - bs.x, p.y + 13.0f * s), ToU32(badgeColor),
                    badge.c_str());
    }
    dl->AddText(font, fs * 0.86f, ImVec2(p.x + 14.0f * s, p.y + 12.0f * s + fs + 6.0f * s),
                ToU32(GodotTheme::TextDimColor()), desc.c_str(), nullptr, size.x - 28.0f * s);
    ImGui::PopID();
    return clicked && available;
}

} // namespace

// ---- 16.1 resource import wizard -------------------------------------------------------
void DrawImportWizard(EditorContext& ctx) {
    if (!ctx.showImportWizard) return;
    static char s_path[512] = "";
    static ImportReport s_report;
    static bool s_hasReport = false;
    static std::string s_seededFrom;
    static std::string s_saveMessage;
    const std::string desiredSeed =
        !ctx.importAssetPath.empty() ? ctx.importAssetPath : ctx.selectedAssetPath;
    if (desiredSeed != s_seededFrom) {
        s_seededFrom = desiredSeed;
        if (!desiredSeed.empty()) {
            std::snprintf(s_path, sizeof(s_path), "%s", desiredSeed.c_str());
            s_report = ImportReport{};
            s_hasReport = false;
            s_saveMessage.clear();
        }
    }

    ImGui::SetNextWindowSize(ImVec2(640, 480), ImGuiCond_FirstUseEver);
    if (ImGui::Begin(ui::StableWindowTitle(tr("import.title"), "window_import").c_str(), &ctx.showImportWizard)) {
        ImGui::TextUnformatted(tr("import.hint").c_str());
        ImGui::SetNextItemWidth(-1.0f);
        ImGui::InputTextWithHint("##import_path", tr("import.path_hint").c_str(), s_path,
                                 sizeof(s_path));
        if (ImGui::Button(tr("import.inspect").c_str())) {
            s_report = AssetImport::Inspect(s_path);
            s_hasReport = true;
            s_saveMessage.clear();
            ctx.statusMessage = s_report.ok ? tr("import.ok") : tr("import.failed");
        }
        if (s_hasReport) {
            ImGui::Separator();
            ImGui::Text("%s: %s   (%s)", tr("import.asset").c_str(), s_report.assetPath.c_str(),
                        s_report.type.c_str());
            ImGui::SameLine();
            ImGui::TextColored(GodotTheme::ErrorColor(), " %s: %d", tr("import.errors").c_str(),
                               s_report.Count(ImportSeverity::Error));
            ImGui::SameLine();
            ImGui::TextColored(GodotTheme::WarnColor(), " %s: %d", tr("import.warns").c_str(),
                               s_report.Count(ImportSeverity::Warn));
            ImGui::SameLine();
            ImGui::TextColored(GodotTheme::AccentColor(), " %s: %d", tr("import.tips").c_str(),
                               s_report.Count(ImportSeverity::Tip));

            if (ImGui::BeginChild("##import_issues", ImVec2(0.0f, 230.0f), true)) {
                if (s_report.issues.empty()) {
                    ImGui::TextDisabled("%s", tr("import.no_issues").c_str());
                }
                for (const auto& issue : s_report.issues) {
                    const char* sev = ImportSeverityName(issue.severity);
                    ImGui::PushStyleColor(ImGuiCol_Text, SeverityColor(issue.severity));
                    ImGui::Text("[%s] %s: %s", sev, issue.code.c_str(), issue.message.c_str());
                    ImGui::PopStyleColor();
                    if (!issue.suggestion.empty()) {
                        ImGui::TextDisabled("    %s: %s", tr("import.suggestion").c_str(),
                                            issue.suggestion.c_str());
                    }
                }
            }
            ImGui::EndChild();
            ImGui::Separator();
            if (!s_report.ok) ImGui::BeginDisabled(true);
            if (ImGui::Button(tr("import.save").c_str())) {
                std::string outPath;
                ErrorCode err = ErrorCode::Ok;
                if (AssetImport::SaveSettings(s_report, &outPath, &err)) {
                    s_saveMessage = std::string(tr("import.saved")) + ": " + outPath;
                    ctx.statusMessage = tr("import.saved");
                } else {
                    s_saveMessage = std::string(tr("import.save_failed")) + " (" +
                                    std::to_string(ToInt(err)) + ")";
                }
            }
            if (!s_report.ok) ImGui::EndDisabled();
            if (!s_report.ok) {
                ImGui::SameLine();
                ImGui::TextColored(GodotTheme::ErrorColor(), "%s", tr("import.fix_errors").c_str());
            }
            if (!s_saveMessage.empty()) ImGui::TextWrapped("%s", s_saveMessage.c_str());
        }
    }
    ImGui::End();
}

// ---- export wizard 2.0 (stage 19) ------------------------------------------------------
void DrawExportDialog(EditorContext& ctx) {
    if (!ctx.showExportDialog) return;
    const float s = ctx.uiScale > 0.0f ? ctx.uiScale : 1.0f;
    const std::string projectRoot = paths::ProjectRoot();
    static bool s_seeded = false;
    static std::string s_seededRoot;
    static char s_name[128] = "";
    static char s_scene[256] = "";
    static char s_output[512] = "";
    static char s_exe[128] = "";
    static bool s_verify = true;
    static bool s_compressPak = false;
    static bool s_hideConsole = false;
    static bool s_saveConfig = true;
    static bool s_exeTouched = false;
    static std::vector<std::string> s_scenes;
    static bool s_hasResult = false;
    static bool s_lastOk = false;
    static BuildResult s_result;
    static std::string s_fieldError;
    static std::string s_savedMessage;

    auto loadFields = [&](bool useSavedConfig) {
        BuildConfig def = BuildPipeline::DefaultConfigForProject(projectRoot);
        if (useSavedConfig) {
            const std::string configPath = fs::JoinPath(projectRoot, "project.gebuild");
            if (fs::IsRegularFile(configPath)) {
                BuildConfig loaded;
                if (BuildConfig::LoadFromFile(configPath, loaded)) def = loaded;
            }
        }
        std::snprintf(s_name, sizeof(s_name), "%s", def.name.c_str());
        std::snprintf(s_scene, sizeof(s_scene), "%s", def.startScene.c_str());
        std::snprintf(s_output, sizeof(s_output), "%s", def.outputDir.c_str());
        const std::string exe =
            def.executableName.empty() ? BuildConfig::SanitizeExecutableName(def.name)
                                       : def.executableName;
        std::snprintf(s_exe, sizeof(s_exe), "%s", exe.c_str());
        s_verify = def.verifyRun;
        s_compressPak = def.compressPak;
        s_hideConsole = def.hideConsole;
        s_exeTouched = !def.executableName.empty();
        s_scenes = BuildPipeline::ListProjectScenes(projectRoot);
        if (s_scene[0] != '\0' &&
            std::find(s_scenes.begin(), s_scenes.end(), std::string(s_scene)) == s_scenes.end()) {
            s_scenes.insert(s_scenes.begin(), s_scene);
        }
        s_fieldError.clear();
        s_savedMessage.clear();
    };

    if (!s_seeded || s_seededRoot != projectRoot) {
        s_seeded = true;
        s_seededRoot = projectRoot;
        s_hasResult = false;
        s_lastOk = false;
        s_result = BuildResult{};
        loadFields(true);
    }

    auto runExport = [&]() {
        s_fieldError.clear();
        s_savedMessage.clear();
        BuildConfig config;
        config.name = TrimText(s_name);
        config.startScene = TrimText(s_scene);
        config.outputDir = TrimText(s_output);
        config.executableName = TrimText(s_exe);
        config.verifyRun = s_verify;
        config.compressPak = s_compressPak;
        config.hideConsole = s_hideConsole;
        std::string message;
        if (!config.NormalizeAndValidate(&message)) {
            s_fieldError = std::string(tr("export.invalid")) + ": " + message;
            return;
        }
        std::snprintf(s_name, sizeof(s_name), "%s", config.name.c_str());
        std::snprintf(s_scene, sizeof(s_scene), "%s", config.startScene.c_str());
        std::snprintf(s_output, sizeof(s_output), "%s", config.outputDir.c_str());
        std::snprintf(s_exe, sizeof(s_exe), "%s", config.executableName.c_str());
        s_result = BuildResult{};
        BuildPipeline::Export(config, projectRoot, s_result);
        s_lastOk = s_result.ok;
        s_hasResult = true;
        if (s_lastOk && s_saveConfig) {
            if (BuildConfig::SaveToFile(config, fs::JoinPath(projectRoot, "project.gebuild"))) {
                s_savedMessage = tr("export.config_saved");
            }
        }
        ctx.statusMessage = s_lastOk ? tr("export.ok") : tr("export.failed");
    };

    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const ImVec2 disp = vp != nullptr ? vp->Size : ImVec2(1280.0f, 720.0f);
    const float winW = std::min(860.0f * s, disp.x - 60.0f);
    const float winH = std::min(730.0f * s, disp.y - 60.0f);
    ImGui::SetNextWindowPos(ImVec2(vp != nullptr ? vp->Pos.x + disp.x * 0.5f : 640.0f,
                                   vp != nullptr ? vp->Pos.y + disp.y * 0.5f : 360.0f),
                            ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(winW, winH), ImGuiCond_Appearing);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16.0f * s, 14.0f * s));
    if (ImGui::Begin(ui::StableWindowTitle(tr("export.title"), "window_export").c_str(), &ctx.showExportDialog, ImGuiWindowFlags_NoCollapse)) {
        ImGui::TextColored(GodotTheme::AccentColor(), "%s", tr("export.heading").c_str());
        ImGui::TextWrapped("%s", tr("export.intro").c_str());
        ImGui::Spacing();

        // ---- target platform cards ----
        ImGui::TextUnformatted(tr("export.platform").c_str());
        const float gap = 10.0f * s;
        const float cardW = (ImGui::GetContentRegionAvail().x - gap * 2.0f) / 3.0f;
        const ImVec2 cardSize(std::max(120.0f * s, cardW), 76.0f * s);
        if (PlatformCard("win-x64", tr("export.platform_win"), tr("export.platform_win_desc"),
                         tr("export.platform_available"), true, true, cardSize, s)) {
        }
        ImGui::SameLine();
        PlatformCard("web", tr("export.platform_web"), tr("export.platform_web_desc"),
                     tr("export.platform_soon"), false, false, cardSize, s);
        ImGui::SameLine();
        PlatformCard("android", tr("export.platform_android"), tr("export.platform_android_desc"),
                     tr("export.platform_soon"), false, false, cardSize, s);
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        // ---- project & output settings ----
        ImGui::TextUnformatted(tr("export.section_basic").c_str());
        ImGui::Spacing();
        const float labelW = 132.0f * s;
        auto fieldLabel = [&](const std::string& text) {
            ImGui::BeginDisabled(true);
            ImGui::Button(text.c_str(), ImVec2(labelW, 0.0f));
            ImGui::EndDisabled();
            ImGui::SameLine();
        };

        fieldLabel(tr("export.name"));
        ImGui::SetNextItemWidth(-1.0f);
        if (ImGui::InputText("##export_name", s_name, sizeof(s_name))) {
            s_fieldError.clear();
            if (!s_exeTouched) {
                std::snprintf(s_exe, sizeof(s_exe), "%s",
                              BuildConfig::SanitizeExecutableName(s_name).c_str());
            }
        }

        fieldLabel(tr("export.start_scene"));
        ImGui::SetNextItemWidth(-1.0f);
        const std::string scenePreview = s_scene[0] != '\0' ? std::string(s_scene)
                                                            : std::string(tr("export.select_scene"));
        if (ImGui::BeginCombo("##export_scene", scenePreview.c_str())) {
            if (s_scenes.empty()) ImGui::TextDisabled("%s", tr("export.no_scenes").c_str());
            for (const auto& scene : s_scenes) {
                const bool selected = scene == s_scene;
                if (ImGui::Selectable(scene.c_str(), selected)) {
                    std::snprintf(s_scene, sizeof(s_scene), "%s", scene.c_str());
                    s_fieldError.clear();
                }
                if (selected) ImGui::SetItemDefaultFocus();
            }
            ImGui::EndCombo();
        }
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + labelW + 8.0f * s);
        ImGui::TextDisabled("%s", tr("export.scene_hint").c_str());

        fieldLabel(tr("export.executable"));
        ImGui::SetNextItemWidth(-1.0f);
        if (ImGui::InputTextWithHint("##export_exe", BuildConfig::SanitizeExecutableName(s_name).c_str(),
                                     s_exe, sizeof(s_exe))) {
            s_exeTouched = true;
            s_fieldError.clear();
        }

        fieldLabel(tr("export.output_dir"));
        const float browseW = 94.0f * s;
        ImGui::SetNextItemWidth(-(browseW + 8.0f * s));
        if (ImGui::InputTextWithHint("##export_out", tr("export.output_hint").c_str(), s_output,
                                     sizeof(s_output))) {
            s_fieldError.clear();
        }
        ImGui::SameLine();
        if (ImGui::Button(tr("common.browse").c_str(), ImVec2(browseW, 0.0f))) {
            std::string picked;
            if (platform::PickFolder(picked, tr("export.output_dir"))) {
                const std::string rel = RelativeToProject(picked, projectRoot);
                std::snprintf(s_output, sizeof(s_output), "%s", rel.c_str());
                s_fieldError.clear();
            }
        }
        const std::string exePreview =
            BuildConfig::SanitizeExecutableName(s_exe[0] != '\0' ? s_exe : s_name);
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + labelW + 8.0f * s);
        ImGui::TextDisabled("%s %s.exe + %s.gepak", tr("export.executable_preview").c_str(),
                            exePreview.c_str(), exePreview.c_str());

        // Live validation (const, non-mutating): disables the export button and shows
        // the first failing field before the user clicks export.
        BuildConfig liveCfg;
        liveCfg.name = TrimText(s_name);
        liveCfg.startScene = TrimText(s_scene);
        liveCfg.outputDir = TrimText(s_output);
        liveCfg.executableName = TrimText(s_exe);
        std::string liveMessage;
        const bool liveValid = liveCfg.Validate(&liveMessage);

        ImGui::Spacing();
        auto optionRow = [&](const char* labelKey, bool* value, const char* hintKey) {
            if (ImGui::Checkbox(tr(labelKey).c_str(), value)) s_fieldError.clear();
            if (hintKey != nullptr && hintKey[0] != '\0') {
                ImGui::Indent(20.0f * s);
                ImGui::TextWrapped("%s", tr(hintKey).c_str());
                ImGui::Unindent(20.0f * s);
            }
        };
        optionRow("export.verify", &s_verify, "export.verify_hint");
        optionRow("export.compress_pak", &s_compressPak, "export.compress_hint");
        optionRow("export.hide_console", &s_hideConsole, "export.hide_console_hint");
        ImGui::Checkbox(tr("export.remember_config").c_str(), &s_saveConfig);
        ImGui::Spacing();
        const std::string displayError =
            !s_fieldError.empty()
                ? s_fieldError
                : (liveValid ? std::string()
                             : std::string(tr("export.live_invalid")) + ": " + liveMessage);
        if (!displayError.empty()) {
            ImGui::TextColored(GodotTheme::ErrorColor(), "%s", displayError.c_str());
        }

        ImGui::BeginDisabled(!liveValid);
        ImGui::PushStyleColor(ImGuiCol_Button, GodotTheme::AccentColor());
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, GodotTheme::AccentHover());
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, GodotTheme::AccentActive());
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 1.0f, 1.0f, 1.0f));
        if (ImGui::Button(tr("export.run").c_str(), ImVec2(178.0f * s, 40.0f * s))) runExport();
        ImGui::PopStyleColor(4);
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button(tr("export.reset_defaults").c_str(), ImVec2(0.0f, 40.0f * s))) {
            loadFields(false);
            s_hasResult = false;
            s_lastOk = false;
            s_result = BuildResult{};
        }
        ImGui::SameLine();
        if (ImGui::Button(tr("export.close").c_str(), ImVec2(0.0f, 40.0f * s))) {
            ctx.showExportDialog = false;
        }

        if (s_hasResult) {
            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();
            if (s_lastOk) {
                ImGui::TextColored(GodotTheme::SuccessColor(), "%s", tr("export.ok").c_str());
                if (!s_result.message.empty()) ImGui::TextWrapped("%s", s_result.message.c_str());
                ImGui::Spacing();
                ImGui::Text("%s: %d", tr("export.result_files").c_str(), s_result.fileCount);
                ImGui::SameLine();
                ImGui::TextDisabled("|");
                ImGui::SameLine();
                ImGui::Text("%s: %s", tr("export.result_pak").c_str(),
                            FormatBytes(s_result.pakBytes).c_str());
                ImGui::SameLine();
                ImGui::TextDisabled("|");
                ImGui::SameLine();
                const bool verified = s_result.runtimeVerified;
                const std::string verifyText =
                    verified ? tr("export.verify_ok")
                             : (s_verify ? tr("export.verify_failed") : tr("export.verify_skipped"));
                ImGui::TextColored(verified ? GodotTheme::SuccessColor()
                                            : (s_verify ? GodotTheme::ErrorColor()
                                                        : GodotTheme::TextDimColor()),
                                   "%s: %s", tr("export.result_verify").c_str(),
                                   verifyText.c_str());
                if (s_result.runtimeExitCode >= 0) {
                    ImGui::SameLine();
                    ImGui::TextDisabled("|");
                    ImGui::SameLine();
                    const bool exitOk = s_result.runtimeExitCode == 0;
                    ImGui::TextColored(exitOk ? GodotTheme::SuccessColor()
                                              : GodotTheme::ErrorColor(),
                                       "%s: %d", tr("export.result_exit_code").c_str(),
                                       s_result.runtimeExitCode);
                }
                if (!s_result.runtimeDlls.empty()) {
                    ImGui::SameLine();
                    ImGui::TextDisabled("|");
                    ImGui::SameLine();
                    ImGui::Text("%s: %zu", tr("export.result_dlls").c_str(),
                                s_result.runtimeDlls.size());
                }
                if (!s_result.stages.empty()) {
                    ImGui::Spacing();
                    if (ImGui::CollapsingHeader(tr("export.stages").c_str())) {
                        for (const std::string& stage : s_result.stages) {
                            ImGui::BulletText("%s", stage.c_str());
                        }
                    }
                }
                if (!s_result.outputDir.empty()) {
                    ImGui::TextDisabled("%s: %s", tr("export.output").c_str(),
                                        s_result.outputDir.c_str());
                }
                if (!s_result.executablePath.empty()) {
                    ImGui::TextDisabled("%s: %s", tr("export.result_exe").c_str(),
                                        s_result.executablePath.c_str());
                }
                if (!s_result.logPath.empty()) {
                    ImGui::TextDisabled("%s: %s", tr("export.log").c_str(), s_result.logPath.c_str());
                }
                ImGui::Spacing();
                const std::string revealTarget = s_result.outputDir.empty()
                                                     ? s_result.executablePath
                                                     : s_result.outputDir;
                if (ImGui::Button(tr("export.open_folder").c_str())) {
                    if (!platform::RevealInFileManager(revealTarget)) {
                        ctx.statusMessage = tr("export.open_failed");
                    }
                }
                ImGui::SameLine();
                if (ImGui::Button(tr("export.copy_path").c_str())) {
                    ImGui::SetClipboardText(revealTarget.c_str());
                    ctx.statusMessage = tr("export.copied");
                }
                if (!s_result.logPath.empty()) {
                    ImGui::SameLine();
                    if (ImGui::Button(tr("export.open_log_folder").c_str())) {
                        if (!platform::RevealInFileManager(s_result.logPath)) {
                            ctx.statusMessage = tr("export.open_failed");
                        }
                    }
                }
                if (!s_savedMessage.empty()) {
                    ImGui::TextDisabled("%s", s_savedMessage.c_str());
                }
            } else {
                ImGui::TextColored(GodotTheme::ErrorColor(), "%s", tr("export.failed").c_str());
                ImGui::TextWrapped("%s", s_result.message.empty() ? tr("export.failed").c_str()
                                                                  : s_result.message.c_str());
                if (!s_result.stages.empty()) {
                    ImGui::Spacing();
                    if (ImGui::CollapsingHeader(tr("export.stages").c_str(),
                                               ImGuiTreeNodeFlags_DefaultOpen)) {
                        for (const std::string& stage : s_result.stages) {
                            ImGui::BulletText("%s", stage.c_str());
                        }
                    }
                }
                if (!s_result.logPath.empty()) {
                    ImGui::TextDisabled("%s: %s", tr("export.log").c_str(), s_result.logPath.c_str());
                }
                ImGui::Spacing();
                if (!s_result.logPath.empty()) {
                    if (ImGui::Button(tr("export.open_log_folder").c_str())) {
                        if (!platform::RevealInFileManager(s_result.logPath)) {
                            ctx.statusMessage = tr("export.open_failed");
                        }
                    }
                    ImGui::SameLine();
                }
                if (ImGui::Button(tr("export.retry").c_str())) runExport();
            }
        }
    }
    ImGui::End();
    ImGui::PopStyleVar();
}

// ---- 16.1 first-run 5-step onboarding guide -------------------------------------------
void DrawOnboardingWindow(EditorContext& ctx) {
    if (!ctx.showOnboarding) return;
    Onboarding& guide = Onboarding::Get();
    const std::string settingsPath = Onboarding::SettingsPath();
    ImGui::SetNextWindowSize(ImVec2(560, 320), ImGuiCond_FirstUseEver);
    if (ImGui::Begin(ui::StableWindowTitle(tr("guide.title"), "window_guide").c_str(), &ctx.showOnboarding,
                     ImGuiWindowFlags_NoCollapse)) {
        const int step = guide.Step();
        ImGui::TextColored(GodotTheme::AccentColor(), "%s %d / %d", tr("guide.progress").c_str(),
                           step + 1, Onboarding::kStepCount);
        for (int i = 0; i < Onboarding::kStepCount; ++i) {
            ImGui::SameLine();
            if (i == step) ImGui::PushStyleColor(ImGuiCol_Text, GodotTheme::AccentColor());
            else ImGui::PushStyleColor(ImGuiCol_Text, i < step ? GodotTheme::SuccessColor()
                                                               : GodotTheme::TextDimColor());
            ImGui::TextUnformatted(i <= step ? "*" : "o");
            ImGui::PopStyleColor();
        }
        ImGui::Separator();
        ImGui::TextColored(GodotTheme::SuccessColor(), "%s",
                           tr(Onboarding::StepTitleKey(step)).c_str());
        ImGui::Spacing();
        ImGui::TextWrapped("%s", tr(Onboarding::StepBodyKey(step)).c_str());
        ImGui::Separator();
        if (ImGui::Button(tr("guide.skip").c_str())) {
            guide.Skip();
            guide.SaveToFile(settingsPath);
            ctx.showOnboarding = false;
        }
        ImGui::SameLine();
        if (step == 0) ImGui::BeginDisabled(true);
        if (ImGui::Button(tr("guide.back").c_str())) {
            guide.Back();
            guide.SaveToFile(settingsPath);
        }
        if (step == 0) ImGui::EndDisabled();
        ImGui::SameLine();
        if (step < Onboarding::kStepCount - 1) {
            if (ImGui::Button(tr("guide.next").c_str())) {
                guide.Next();
                guide.SaveToFile(settingsPath);
            }
        } else {
            if (ImGui::Button(tr("guide.finish").c_str())) {
                guide.Complete();
                guide.SaveToFile(settingsPath);
                ctx.showOnboarding = false;
                ctx.statusMessage = tr("guide.finished");
            }
        }
    }
    ImGui::End();
}

// ---- 16.1 Help -> Check for Updates (read-only GitHub Releases sync) -----------------
void RunUpdateCheckAction(EditorContext& ctx) {
    const std::string settingsPath = fs::JoinPath(paths::ProjectRoot(), "user_settings.json");
    std::string url = UpdateChecker::LoadUrlFromSettings(settingsPath);
    // Default to the project's GitHub Releases feed; an explicit update_url still overrides it.
    if (url.empty()) url = UpdateChecker::DefaultFeedUrl();
    const UpdateCheckResult result = UpdateChecker::CheckForUpdates(url, kEngineVersion);
    switch (result.status) {
        case UpdateStatus::Disabled:
            ctx.statusMessage = tr("update.disabled");
            break;
        case UpdateStatus::UpdateAvailable: {
            std::string latest = result.latestVersion;
            if (!latest.empty() && (latest[0] == 'v' || latest[0] == 'V')) latest.erase(0, 1);
            ctx.statusMessage = std::string(tr("update.available")) + " " + latest;
            ctx.updateLatestVersion = latest;
            ctx.updateNotes = result.notes;
            ctx.updateDownloadUrl = result.downloadUrl.empty() ? url : result.downloadUrl;
            ctx.showUpdateDialog = true;
            break;
        }
        case UpdateStatus::UpToDate:
            ctx.statusMessage = std::string(tr("update.uptodate")) + " (" + kEngineVersion +
                                " · GitHub)";
            break;
        case UpdateStatus::Failed:
        default:
            ctx.statusMessage = tr("update.failed");
            break;
    }
}

void DrawUpdateDialog(EditorContext& ctx) {
    if (!ctx.showUpdateDialog) return;
    const float s = ctx.uiScale > 0.0f ? ctx.uiScale : 1.0f;
    const char* popupId = "##update_available_modal";
    static bool s_opened = false;
    if (!s_opened) {
        ImGui::OpenPopup(popupId);
        s_opened = true;
    }
    ImGui::SetNextWindowSize(ImVec2(540.0f * s, 0.0f), ImGuiCond_Appearing);
    if (ImGui::BeginPopupModal(popupId, nullptr,
                               ImGuiWindowFlags_AlwaysAutoResize |
                                   ImGuiWindowFlags_NoSavedSettings)) {
        ImGui::PushStyleColor(ImGuiCol_Text, GodotTheme::AccentTextColor());
        ImGui::TextUnformatted(tr("update.dialog_title").c_str());
        ImGui::PopStyleColor();
        ImGui::Text("%s: v%s", tr("update.current").c_str(), kEngineVersion);
        ImGui::Text("%s: v%s", tr("update.latest").c_str(), ctx.updateLatestVersion.c_str());
        ImGui::TextDisabled("%s", tr("update.source").c_str());
        ImGui::Separator();
        if (!ctx.updateNotes.empty()) {
            ImGui::TextDisabled("%s", tr("update.notes").c_str());
            ImGui::BeginChild("##update_notes", ImVec2(500.0f * s, 150.0f * s), true);
            ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 480.0f * s);
            ImGui::TextUnformatted(ctx.updateNotes.c_str());
            ImGui::PopTextWrapPos();
            ImGui::EndChild();
        }
        ImGui::Spacing();
        if (ui::IconTextButton("update_open_release", ui::Icon::Sparkle,
                               tr("update.open_release").c_str(), ImVec2(210.0f * s, 36.0f * s),
                               false, true)) {
            if (!ctx.updateDownloadUrl.empty()) {
                platform::OpenExternalUrl(ctx.updateDownloadUrl);
            }
            ctx.showUpdateDialog = false;
            s_opened = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ui::IconTextButton("update_close", ui::Icon::Close, tr("update.close").c_str(),
                               ImVec2(100.0f * s, 36.0f * s))) {
            ctx.showUpdateDialog = false;
            s_opened = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    if (!ctx.showUpdateDialog && !ImGui::IsPopupOpen(popupId)) s_opened = false;
}

} // namespace ge::editor
