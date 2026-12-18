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
#include "platform/FileSystem.h"
#include "platform/Paths.h"

#include "imgui.h"

#include <cstdio>
#include <string>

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
    if (ImGui::Begin(tr("import.title").c_str(), &ctx.showImportWizard)) {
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

// ---- 16 one-click export dialog --------------------------------------------------------
void DrawExportDialog(EditorContext& ctx) {
    if (!ctx.showExportDialog) return;
    static bool s_initialized = false;
    static char s_name[128] = "";
    static char s_scene[256] = "";
    static char s_output[256] = "";
    static char s_exe[128] = "";
    static bool s_verify = true;
    static bool s_hasResult = false;
    static bool s_lastOk = false;
    static std::string s_result;
    const auto resetDefaults = [](const std::string& gameName) {
        const BuildConfig def =
            BuildPipeline::DefaultConfigForProject(paths::ProjectRoot(), gameName);
        std::snprintf(s_name, sizeof(s_name), "%s", def.name.c_str());
        std::snprintf(s_scene, sizeof(s_scene), "%s", def.startScene.c_str());
        std::snprintf(s_output, sizeof(s_output), "%s", def.outputDir.c_str());
        std::snprintf(s_exe, sizeof(s_exe), "%s", def.executableName.c_str());
        s_verify = def.verifyRun;
    };
    if (!s_initialized) {
        resetDefaults("");
        s_initialized = true;
    }

    ImGui::SetNextWindowSize(ImVec2(560, 400), ImGuiCond_FirstUseEver);
    if (ImGui::Begin(tr("export.title").c_str(), &ctx.showExportDialog)) {
        ImGui::InputText(tr("export.name").c_str(), s_name, sizeof(s_name));
        ImGui::InputText(tr("export.start_scene").c_str(), s_scene, sizeof(s_scene));
        ImGui::InputText(tr("export.output_dir").c_str(), s_output, sizeof(s_output));
        ImGui::InputText(tr("export.executable").c_str(), s_exe, sizeof(s_exe));
        ImGui::Checkbox(tr("export.verify").c_str(), &s_verify);
        ImGui::Separator();
        if (ImGui::Button(tr("export.run").c_str())) {
            BuildConfig config;
            config.name = s_name;
            config.startScene = s_scene;
            config.outputDir = s_output;
            config.executableName = s_exe;
            config.verifyRun = s_verify;
            BuildResult result;
            BuildPipeline::Export(config, paths::ProjectRoot(), result);
            s_lastOk = result.ok;
            s_hasResult = true;
            s_result = result.message;
            if (!result.logPath.empty()) {
                s_result += "\n" + std::string(tr("export.log")) + ": " + result.logPath;
            }
            if (!result.outputDir.empty()) {
                s_result += "\n" + std::string(tr("export.output")) + ": " + result.outputDir;
            }
            ctx.statusMessage = result.ok ? tr("export.ok") : tr("export.failed");
        }
        ImGui::SameLine();
        if (ImGui::Button(tr("export.reset_defaults").c_str())) {
            resetDefaults(s_name);
            s_hasResult = false;
            s_result.clear();
        }
        if (s_hasResult) {
            ImGui::Separator();
            ImGui::PushStyleColor(ImGuiCol_Text,
                                  s_lastOk ? GodotTheme::SuccessColor() : GodotTheme::ErrorColor());
            ImGui::TextWrapped("%s", s_result.empty() ? "(no message)" : s_result.c_str());
            ImGui::PopStyleColor();
        }
    }
    ImGui::End();
}

// ---- 16.1 first-run 5-step onboarding guide -------------------------------------------
void DrawOnboardingWindow(EditorContext& ctx) {
    if (!ctx.showOnboarding) return;
    Onboarding& guide = Onboarding::Get();
    const std::string settingsPath = Onboarding::SettingsPath();
    ImGui::SetNextWindowSize(ImVec2(560, 320), ImGuiCond_FirstUseEver);
    if (ImGui::Begin(tr("guide.title").c_str(), &ctx.showOnboarding,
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

// ---- 16.1 Help -> Check for Updates (read-only, silent failure) -----------------------
void RunUpdateCheckAction(EditorContext& ctx) {
    const std::string settingsPath = fs::JoinPath(paths::ProjectRoot(), "user_settings.json");
    const std::string url = UpdateChecker::LoadUrlFromSettings(settingsPath);
    const UpdateCheckResult result = UpdateChecker::CheckForUpdates(url, kEngineVersion);
    switch (result.status) {
        case UpdateStatus::Disabled:
            ctx.statusMessage = tr("update.disabled");
            break;
        case UpdateStatus::UpdateAvailable:
            ctx.statusMessage = std::string(tr("update.available")) + ": " + result.latestVersion;
            break;
        case UpdateStatus::UpToDate:
            ctx.statusMessage = tr("update.uptodate");
            break;
        case UpdateStatus::Failed:
        default:
            // Failure stays silent in the UI; the Warn log is written by UpdateChecker.
            break;
    }
}

} // namespace ge::editor
