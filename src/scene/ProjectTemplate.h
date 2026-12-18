#pragma once

#include "core/ErrorCode.h"

#include <string>
#include <vector>

namespace ge {

struct ProjectTemplateInfo {
    std::string id;          // directory name under templates/, e.g. "2d_platformer"
    std::string name;        // display name from project.geproj
    std::string description; // optional description from project.geproj
    std::string path;        // <templates>/<id>
};

struct TemplateCreateResult {
    bool ok = false;
    std::string projectDir;
    std::string projectName;
    std::string startScene;            // relative to the new project directory
    std::vector<std::string> files;    // copied/created files (relative)
    ErrorCode error = ErrorCode::Ok;
    std::string message;
};

// Project templates (templates/2d_platformer, templates/fps_target) and the "new project"
// wizard backend: copies a template, rewrites project.geproj (project name) and regenerates
// every node Uid in .gescene / .geprefab files so the new project is independent.
class ProjectTemplate {
public:
    // <engine root>/templates (or an explicit override).
    static std::string TemplatesRoot();

    static std::vector<ProjectTemplateInfo> ListTemplates(const std::string& templatesDir = "");

    // Lowercase ASCII/digits/underscore/'-' directory-name friendly form of a project name.
    static std::string SanitizeProjectDirName(const std::string& projectName);

    // Copies template <templateId> into destDir (must be absent or empty), rewrites the project
    // name and regenerates Uids. On failure result.ok is false with error/message set.
    static TemplateCreateResult CreateProject(const std::string& templateId,
                                              const std::string& projectName,
                                              const std::string& destDir);
};

} // namespace ge
