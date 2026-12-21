#include "build/BuildConfig.h"

#include "log/Logger.h"
#include "platform/FileSystem.h"

#include <cctype>

namespace ge {

namespace {

std::string Trim(const std::string& s) {
    size_t start = 0;
    while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start]))) ++start;
    size_t end = s.size();
    while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1]))) --end;
    return s.substr(start, end - start);
}

} // namespace

std::string BuildConfig::SanitizeExecutableName(const std::string& name) {
    std::string out;
    for (unsigned char c : name) {
        if (std::isalnum(c) || c == '_' || c == '-' || c == '.') out.push_back(static_cast<char>(c));
        else if (c == ' ' || c == '\t') out.push_back('_');
    }
    // Trim separators that may come from leading/trailing spaces or punctuation.
    while (!out.empty() && (out.front() == '.' || out.front() == '_')) out.erase(out.begin());
    while (!out.empty() && (out.back() == '.' || out.back() == '_')) out.pop_back();
    if (out.empty()) out = "Game";
    return out;
}

BuildConfig BuildConfig::Default(const std::string& gameName) {
    BuildConfig config;
    if (!gameName.empty()) config.name = gameName;
    config.executableName = SanitizeExecutableName(config.name);
    config.outputDir = "dist/" + config.executableName;
    return config;
}

bool BuildConfig::Validate(std::string* outMessage) const {
    if (Trim(name).empty()) {
        if (outMessage != nullptr) *outMessage = "build config: 'name' must not be empty";
        return false;
    }
    if (Trim(startScene).empty()) {
        if (outMessage != nullptr) *outMessage = "build config: 'start_scene' must not be empty";
        return false;
    }
    if (Trim(outputDir).empty()) {
        if (outMessage != nullptr) *outMessage = "build config: 'output_dir' must not be empty";
        return false;
    }
    const std::string exe = executableName.empty() ? SanitizeExecutableName(name) : executableName;
    if (exe.find('/') != std::string::npos || exe.find('\\') != std::string::npos || exe == "." ||
        exe == "..") {
        if (outMessage != nullptr) *outMessage = "build config: 'executable_name' contains path separators";
        return false;
    }
    return true;
}

bool BuildConfig::NormalizeAndValidate(std::string* outMessage) {
    name = Trim(name);
    startScene = Trim(startScene);
    outputDir = Trim(outputDir);
    if (executableName.empty() || Trim(executableName).empty()) {
        executableName = SanitizeExecutableName(name);
    } else {
        executableName = SanitizeExecutableName(Trim(executableName));
    }
    return Validate(outMessage);
}

nlohmann::json BuildConfig::ToJson() const {
    nlohmann::json doc = nlohmann::json::object();
    doc["format_version"] = kLatestFormatVersion;
    doc["name"] = name;
    doc["start_scene"] = startScene;
    doc["output_dir"] = outputDir;
    doc["executable_name"] = executableName;
    doc["verify_run"] = verifyRun;
    doc["compress_pak"] = compressPak;
    doc["hide_console"] = hideConsole;
    return doc;
}

bool BuildConfig::FromJson(const nlohmann::json& doc, BuildConfig& out, std::string* outMessage) {
    if (!doc.is_object()) {
        if (outMessage != nullptr) *outMessage = "build config root must be a JSON object";
        return false;
    }
    const int version = doc.value("format_version", kLatestFormatVersion);
    if (version > kLatestFormatVersion) {
        if (outMessage != nullptr) {
            *outMessage = "build config format_version " + std::to_string(version) +
                          " is newer than supported version " +
                          std::to_string(kLatestFormatVersion);
        }
        return false;
    }
    BuildConfig parsed;
    if (doc.contains("name")) {
        if (!doc["name"].is_string()) {
            if (outMessage != nullptr) *outMessage = "build config: 'name' must be a string";
            return false;
        }
        parsed.name = doc["name"].get<std::string>();
    }
    if (doc.contains("start_scene")) {
        if (!doc["start_scene"].is_string()) {
            if (outMessage != nullptr) *outMessage = "build config: 'start_scene' must be a string";
            return false;
        }
        parsed.startScene = doc["start_scene"].get<std::string>();
    }
    if (doc.contains("output_dir")) {
        if (!doc["output_dir"].is_string()) {
            if (outMessage != nullptr) *outMessage = "build config: 'output_dir' must be a string";
            return false;
        }
        parsed.outputDir = doc["output_dir"].get<std::string>();
    }
    if (doc.contains("executable_name")) {
        if (!doc["executable_name"].is_string()) {
            if (outMessage != nullptr) *outMessage = "build config: 'executable_name' must be a string";
            return false;
        }
        parsed.executableName = doc["executable_name"].get<std::string>();
    }
    parsed.verifyRun = doc.value("verify_run", true);
    parsed.compressPak = doc.value("compress_pak", true);
    parsed.hideConsole = doc.value("hide_console", false);
    if (!parsed.NormalizeAndValidate(outMessage)) return false;
    out = std::move(parsed);
    return true;
}

bool BuildConfig::LoadFromString(const std::string& text, BuildConfig& out, ErrorCode* outError,
                                 std::string* outMessage) {
    if (outError != nullptr) *outError = ErrorCode::Ok;
    nlohmann::json doc = nlohmann::json::parse(text, nullptr, false);
    if (doc.is_discarded()) {
        if (outError != nullptr) *outError = ErrorCode::BuildConfigInvalid;
        if (outMessage != nullptr) *outMessage = "build config JSON parse failed";
        GE_ERROR("build", ErrorCode::BuildConfigInvalid, "BuildConfig JSON parse failed");
        return false;
    }
    std::string message;
    if (!FromJson(doc, out, &message)) {
        if (outError != nullptr) *outError = ErrorCode::BuildConfigInvalid;
        if (outMessage != nullptr) *outMessage = message;
        GE_ERRORF("build", ErrorCode::BuildConfigInvalid, "Invalid .gebuild: %s", message.c_str());
        return false;
    }
    return true;
}

bool BuildConfig::LoadFromFile(const std::string& path, BuildConfig& out, ErrorCode* outError,
                               std::string* outMessage) {
    std::string text;
    if (!fs::ReadTextFile(path, text)) {
        if (outError != nullptr) *outError = ErrorCode::BuildConfigInvalid;
        if (outMessage != nullptr) *outMessage = "build config file not found: " + path;
        GE_ERRORF("build", ErrorCode::BuildConfigInvalid, "Build config file not found: '%s'",
                  path.c_str());
        return false;
    }
    return LoadFromString(text, out, outError, outMessage);
}

std::string BuildConfig::SaveToString(const BuildConfig& config) { return config.ToJson().dump(2); }

bool BuildConfig::SaveToFile(const BuildConfig& config, const std::string& path,
                             ErrorCode* outError) {
    if (!fs::CreateParentDirectories(path) || !fs::WriteTextFile(path, SaveToString(config) + "\n")) {
        GE_ERRORF("build", ErrorCode::FileWriteFailed, "Failed to write build config '%s'",
                  path.c_str());
        if (outError != nullptr) *outError = ErrorCode::FileWriteFailed;
        return false;
    }
    if (outError != nullptr) *outError = ErrorCode::Ok;
    return true;
}

} // namespace ge
