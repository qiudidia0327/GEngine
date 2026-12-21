#include "scene/ProjectTemplate.h"

#include "log/Logger.h"
#include "platform/FileSystem.h"
#include "platform/Paths.h"
#include "scene/Uid.h"

#include "nlohmann/json.hpp"

#include <algorithm>
#include <cctype>
#include <set>

namespace ge {

using json = nlohmann::json;

namespace {

// Recursively replaces every "uid" string field in a JSON document with a fresh unique Uid.
int RegenerateUids(json& doc, std::set<std::string>& used) {
    int count = 0;
    if (doc.is_object()) {
        for (auto it = doc.begin(); it != doc.end(); ++it) {
            if (it.key() == "uid" && it.value().is_string()) {
                std::string fresh;
                do {
                    fresh = Uid::Generate().ToString();
                } while (used.count(fresh) != 0);
                used.insert(fresh);
                it.value() = fresh;
                ++count;
            } else {
                count += RegenerateUids(it.value(), used);
            }
        }
    } else if (doc.is_array()) {
        for (auto& element : doc) count += RegenerateUids(element, used);
    }
    return count;
}

} // namespace

std::string ProjectTemplate::TemplatesRoot() {
    return paths::TemplatesDir();
}

std::string ProjectTemplate::SanitizeProjectDirName(const std::string& projectName) {
    std::string out;
    bool lastWasUnderscore = false;
    for (char c : projectName) {
        const unsigned char uc = static_cast<unsigned char>(c);
        if (std::isalnum(uc) != 0 || c == '-' || c == '_') {
            out.push_back(c);
            lastWasUnderscore = false;
        } else if (!out.empty() && !lastWasUnderscore) {
            out.push_back('_');
            lastWasUnderscore = true;
        }
    }
    while (!out.empty() && (out.back() == '_' || out.back() == '-')) out.pop_back();
    return out.empty() ? std::string("project") : out;
}

std::vector<ProjectTemplateInfo> ProjectTemplate::ListTemplates(const std::string& templatesDir) {
    const std::string root = templatesDir.empty() ? TemplatesRoot() : templatesDir;
    std::vector<ProjectTemplateInfo> result;
    if (!fs::Exists(root)) return result;
    for (const auto& dir : fs::ListDirectories(root, false)) {
        const std::string projectFile = fs::JoinPath(dir, "project.geproj");
        if (!fs::Exists(projectFile)) continue;
        ProjectTemplateInfo info;
        info.id = fs::FileName(fs::Normalize(dir));
        info.name = info.id;
        info.path = fs::Normalize(dir);
        std::string text;
        if (fs::ReadTextFile(projectFile, text)) {
            json doc = json::parse(text, nullptr, false);
            if (!doc.is_discarded() && doc.is_object()) {
                info.name = doc.value("name", info.name);
                info.description = doc.value("description", std::string());
            }
        }
        result.push_back(std::move(info));
    }
    std::sort(result.begin(), result.end(), [](const ProjectTemplateInfo& a,
                                               const ProjectTemplateInfo& b) {
        // The clean project is the safest default; gameplay templates follow.
        if (a.id == "blank") return b.id != "blank";
        if (b.id == "blank") return false;
        return a.id < b.id;
    });
    return result;
}

TemplateCreateResult ProjectTemplate::CreateProject(const std::string& templateId,
                                                     const std::string& projectName,
                                                     const std::string& destDir) {
    TemplateCreateResult result;
    result.projectName = projectName;
    if (projectName.empty()) {
        result.error = ErrorCode::InvalidArgument;
        result.message = "Project name is empty";
        return result;
    }
    if (destDir.empty()) {
        result.error = ErrorCode::InvalidArgument;
        result.message = "Destination directory is empty";
        return result;
    }
    const std::vector<ProjectTemplateInfo> templates = ListTemplates();
    const ProjectTemplateInfo* chosen = nullptr;
    for (const auto& t : templates) {
        if (t.id == templateId) {
            chosen = &t;
            break;
        }
    }
    if (chosen == nullptr) {
        result.error = ErrorCode::InvalidArgument;
        result.message = "Unknown template: " + templateId;
        return result;
    }

    const std::string dest = fs::Normalize(fs::Absolute(destDir));
    // Non-empty means any file (recursively) or any subdirectory — an empty-looking folder that
    // only contains empty subfolders must not be treated as a safe destination either.
    const bool destNonEmpty =
        fs::Exists(dest) && (!fs::ListDirectory(dest, true).empty() ||
                             !fs::ListDirectories(dest, false).empty());
    if (destNonEmpty) {
        result.error = ErrorCode::FileWriteFailed;
        result.message = "Destination directory is not empty: " + dest;
        return result;
    }
    if (!fs::CreateDirectories(dest)) {
        result.error = ErrorCode::FileWriteFailed;
        result.message = "Failed to create destination directory: " + dest;
        return result;
    }

    // 1. Copy every template file.
    const std::string srcRoot = fs::Normalize(fs::Absolute(chosen->path));
    std::vector<std::string> copied;
    for (const auto& file : fs::ListDirectory(srcRoot, true)) {
        if (!fs::IsRegularFile(file)) continue;
        const std::string rel = fs::Normalize(fs::Relative(file, srcRoot));
        const std::string dstFile = fs::JoinPath(dest, rel);
        if (!fs::CopyFile(file, dstFile, true)) {
            result.error = ErrorCode::FileWriteFailed;
            result.message = "Failed to copy template file: " + rel;
            return result;
        }
        copied.push_back(rel);
    }

    // 2. Rewrite project.geproj with the new project name.
    const std::string projPath = fs::JoinPath(dest, "project.geproj");
    json proj = json::object();
    std::string projText;
    if (fs::ReadTextFile(projPath, projText)) {
        json parsed = json::parse(projText, nullptr, false);
        if (!parsed.is_discarded() && parsed.is_object()) proj = std::move(parsed);
    }
    if (!proj.contains("format_version")) proj["format_version"] = 1;
    proj["name"] = projectName;
    proj["template"] = templateId;
    if (!proj.contains("start_scene") || !proj["start_scene"].is_string()) {
        proj["start_scene"] = "assets/scenes/main.gescene";
    }
    result.startScene = proj["start_scene"].get<std::string>();
    if (!fs::WriteTextFile(projPath, proj.dump(2))) {
        result.error = ErrorCode::FileWriteFailed;
        result.message = "Failed to write project.geproj";
        return result;
    }

    // 3. Regenerate Uids in scene and prefab files so every new project is unique.
    int regeneratedFiles = 0;
    int regeneratedUids = 0;
    for (const auto& rel : copied) {
        const std::string ext = fs::Extension(rel);
        if (ext != ".gescene" && ext != ".geprefab") continue;
        const std::string filePath = fs::JoinPath(dest, rel);
        std::string text;
        if (!fs::ReadTextFile(filePath, text)) continue;
        json doc = json::parse(text, nullptr, false);
        if (doc.is_discarded() || !doc.is_object()) continue;
        std::set<std::string> used;
        const int count = RegenerateUids(doc, used);
        if (count > 0) {
            fs::WriteTextFile(filePath, doc.dump(2));
            ++regeneratedFiles;
            regeneratedUids += count;
        }
    }

    result.ok = true;
    result.error = ErrorCode::Ok;
    result.projectDir = dest;
    result.files = copied;
    result.files.push_back("project.geproj");
    result.message = "Created project '" + projectName + "' from template '" + templateId + "' (" +
                     std::to_string(copied.size()) + " files, " +
                     std::to_string(regeneratedUids) + " Uids regenerated in " +
                     std::to_string(regeneratedFiles) + " files)";
    GE_INFOF("template", ErrorCode::Ok, "%s -> %s", result.message.c_str(), dest.c_str());
    return result;
}

} // namespace ge
