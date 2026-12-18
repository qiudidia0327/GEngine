#include "build/AssetImport.h"

#include "log/Logger.h"
#include "platform/FileSystem.h"
#include "platform/Paths.h"

#include "miniaudio/miniaudio.h"
#include "stb/stb_image.h"
#include "tinyobjloader/tiny_obj_loader.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <limits>
#include <sstream>

namespace ge {

namespace {

std::string ToLower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

bool IsAbsPath(const std::string& p) {
    return (p.size() >= 2 && p[1] == ':') || (!p.empty() && (p[0] == '/' || p[0] == '\\'));
}

bool IsPowerOfTwo(int v) { return v > 0 && (v & (v - 1)) == 0; }

int NextPowerOfTwo(int v) {
    int p = 1;
    while (p < v && p < (1 << 30)) p <<= 1;
    return p;
}

void AddIssue(ImportReport& report, ImportSeverity severity, const std::string& code,
              const std::string& message, const std::string& suggestion) {
    ImportIssue issue;
    issue.severity = severity;
    issue.code = code;
    issue.message = message;
    issue.suggestion = suggestion;
    report.issues.push_back(std::move(issue));
}

void InspectTexture(ImportReport& report, const std::string& absPath, uint64_t fileBytes) {
    int width = 0;
    int height = 0;
    int channels = 0;
    if (stbi_info(absPath.c_str(), &width, &height, &channels) == 0 || width <= 0 || height <= 0) {
        const char* reason = stbi_failure_reason();
        AddIssue(report, ImportSeverity::Error, "decode_failed",
                 std::string("Cannot decode texture: ") + (reason != nullptr ? reason : "unknown"),
                 "Re-export the image as PNG/JPG/BMP/TGA (the file may be corrupt).");
        return;
    }
    report.stats = {{"width", width},
                    {"height", height},
                    {"channels", channels},
                    {"file_bytes", fileBytes}};
    report.settings = {{"wrap", "clamp"}, {"filter", "linear"}, {"mipmaps", true}};

    if (!IsPowerOfTwo(width) || !IsPowerOfTwo(height)) {
        const int pw = NextPowerOfTwo(width);
        const int ph = NextPowerOfTwo(height);
        report.settings["suggested_width"] = pw;
        report.settings["suggested_height"] = ph;
        AddIssue(report, ImportSeverity::Tip, "non_power_of_two",
                 "Texture is " + std::to_string(width) + "x" + std::to_string(height) +
                     " (non-power-of-two).",
                 "Resize to " + std::to_string(pw) + "x" + std::to_string(ph) +
                     " for best mipmap/anisotropy behavior on all GPUs.");
    }
    if (width > 4096 || height > 4096) {
        AddIssue(report, ImportSeverity::Warn, "large_texture",
                 "Texture dimensions exceed 4096 px and may exceed GPU limits/memory.",
                 "Downscale the texture or split it into tiles.");
    }
    if (fileBytes > 4ull * 1024ull * 1024ull) {
        AddIssue(report, ImportSeverity::Warn, "large_file",
                 "Texture file is larger than 4 MB.",
                 "Consider compressing or converting to a smaller effective resolution.");
    }
    if (channels == 4) {
        AddIssue(report, ImportSeverity::Tip, "alpha_channel",
                 "Texture contains an alpha channel.",
                 "Confirm whether premultiplied alpha is intended; opaque textures can be RGB.");
    }
    report.ok = true;
}

void InspectModel(ImportReport& report, const std::string& absPath, uint64_t fileBytes) {
    std::string content;
    if (!fs::ReadTextFile(absPath, content) || content.empty()) {
        AddIssue(report, ImportSeverity::Error, "obj_empty", "OBJ model is empty or unreadable.",
                 "Re-export the model from your DCC tool.");
        return;
    }
    tinyobj::attrib_t attrib;
    std::vector<tinyobj::shape_t> shapes;
    std::vector<tinyobj::material_t> materials;
    std::string warn;
    std::istringstream stream(content);
    const bool parsed = tinyobj::LoadObj(&attrib, &shapes, &materials, &warn, &stream, nullptr, true);
    size_t indexCount = 0;
    for (const auto& shape : shapes) indexCount += shape.mesh.indices.size();
    if (!parsed || attrib.vertices.empty() || indexCount == 0) {
        AddIssue(report, ImportSeverity::Error, "obj_no_geometry",
                 "OBJ file contains no usable geometry" +
                     (warn.empty() ? std::string(".") : (": " + warn)),
                 "Check that the model has faces and was exported as Wavefront OBJ.");
        return;
    }
    const size_t vertexCount = attrib.vertices.size() / 3;
    const size_t faceCount = indexCount / 3;
    report.stats = {{"vertices", vertexCount},
                    {"faces", faceCount},
                    {"normals", attrib.normals.size() / 3},
                    {"texcoords", attrib.texcoords.size() / 2},
                    {"file_bytes", fileBytes}};
    report.settings = {{"scale", 1.0}, {"axis", "y_up"}, {"generate_normals", attrib.normals.empty()}};

    if (attrib.normals.empty()) {
        AddIssue(report, ImportSeverity::Tip, "missing_normals",
                 "OBJ has no normals.", "Enable normal export or let the engine generate flat normals.");
    }
    if (attrib.texcoords.empty()) {
        AddIssue(report, ImportSeverity::Tip, "missing_uvs",
                 "OBJ has no texture coordinates (UVs).", "Unwrap UVs if the model uses textures.");
    }
    double minX = std::numeric_limits<double>::max();
    double minY = std::numeric_limits<double>::max();
    double minZ = std::numeric_limits<double>::max();
    double maxX = std::numeric_limits<double>::lowest();
    double maxY = std::numeric_limits<double>::lowest();
    double maxZ = std::numeric_limits<double>::lowest();
    for (size_t i = 0; i + 2 < attrib.vertices.size(); i += 3) {
        minX = std::min(minX, static_cast<double>(attrib.vertices[i]));
        minY = std::min(minY, static_cast<double>(attrib.vertices[i + 1]));
        minZ = std::min(minZ, static_cast<double>(attrib.vertices[i + 2]));
        maxX = std::max(maxX, static_cast<double>(attrib.vertices[i]));
        maxY = std::max(maxY, static_cast<double>(attrib.vertices[i + 1]));
        maxZ = std::max(maxZ, static_cast<double>(attrib.vertices[i + 2]));
    }
    const double extent = std::max({maxX - minX, maxY - minY, maxZ - minZ});
    report.stats["extent"] = extent;
    if (extent < 0.01) {
        AddIssue(report, ImportSeverity::Warn, "too_small",
                 "Model bounding box is extremely small (extent " + std::to_string(extent) + ").",
                 "Check the export units (meters vs centimeters); scale up by 100x if needed.");
    } else if (extent > 1000.0) {
        AddIssue(report, ImportSeverity::Warn, "too_large",
                 "Model bounding box is very large (extent " + std::to_string(extent) + ").",
                 "Check the export units/scale; scale down by 0.01x if needed.");
    }
    AddIssue(report, ImportSeverity::Tip, "axis_check",
             "OBJ commonly uses Y-up coordinates.",
             "Verify the facing direction after import; adjust axis/rotation if the model lies down.");
    report.ok = true;
}

void InspectAudio(ImportReport& report, const std::string& absPath, uint64_t fileBytes) {
    ma_decoder_config config = ma_decoder_config_init(ma_format_f32, 0, 0);
    ma_decoder decoder;
    if (ma_decoder_init_file(absPath.c_str(), &config, &decoder) != MA_SUCCESS) {
        AddIssue(report, ImportSeverity::Error, "audio_decode_failed",
                 "Cannot decode audio file.", "Re-export as WAV (PCM) or OGG Vorbis.");
        return;
    }
    const ma_uint32 sampleRate = decoder.outputSampleRate;
    const ma_uint32 channels = decoder.outputChannels;
    ma_uint64 frames = 0;
    if (ma_decoder_get_length_in_pcm_frames(&decoder, &frames) != MA_SUCCESS) frames = 0;
    ma_decoder_uninit(&decoder);
    const double duration =
        sampleRate > 0 ? static_cast<double>(frames) / static_cast<double>(sampleRate) : 0.0;
    if (frames == 0) {
        AddIssue(report, ImportSeverity::Error, "audio_empty", "Audio file contains no frames.",
                 "Check the export settings (duration/bitrate).");
        return;
    }
    report.stats = {{"sample_rate", sampleRate},
                    {"channels", channels},
                    {"frames", frames},
                    {"duration_sec", duration},
                    {"file_bytes", fileBytes}};
    report.settings = {{"loop", false}, {"volume", 1.0}, {"sample_rate", sampleRate}};
    if (sampleRate != 44100 && sampleRate != 48000) {
        AddIssue(report, ImportSeverity::Warn, "unusual_sample_rate",
                 "Sample rate is " + std::to_string(sampleRate) + " Hz.",
                 "Resample to 44100 or 48000 Hz to avoid runtime resampling.");
    }
    if (channels > 2) {
        AddIssue(report, ImportSeverity::Warn, "too_many_channels",
                 "Audio has " + std::to_string(channels) + " channels.",
                 "Downmix to mono/stereo; the engine plays stereo output.");
    }
    if (duration > 60.0) {
        AddIssue(report, ImportSeverity::Tip, "long_audio",
                 "Audio is longer than 60 seconds (" + std::to_string(duration) + " s).",
                 "Consider looping/streaming long music tracks.");
    }
    if (duration < 0.05) {
        AddIssue(report, ImportSeverity::Tip, "short_audio",
                 "Audio is shorter than 50 ms.", "Confirm this is intended (e.g. a UI click).");
    }
    report.ok = true;
}

} // namespace

const char* ImportSeverityName(ImportSeverity severity) {
    switch (severity) {
        case ImportSeverity::Error: return "error";
        case ImportSeverity::Warn: return "warn";
        default: return "tip";
    }
}

ImportSeverity ImportSeverityFromName(const std::string& name) {
    if (name == "error") return ImportSeverity::Error;
    if (name == "warn") return ImportSeverity::Warn;
    return ImportSeverity::Tip;
}

bool ImportReport::HasErrors() const { return Count(ImportSeverity::Error) > 0; }

int ImportReport::Count(ImportSeverity severity) const {
    int count = 0;
    for (const auto& issue : issues) {
        if (issue.severity == severity) ++count;
    }
    return count;
}

nlohmann::json ImportReport::ToJson() const {
    nlohmann::json issuesJson = nlohmann::json::array();
    for (const auto& issue : issues) {
        issuesJson.push_back({{"severity", ImportSeverityName(issue.severity)},
                              {"code", issue.code},
                              {"message", issue.message},
                              {"suggestion", issue.suggestion}});
    }
    nlohmann::json doc = nlohmann::json::object();
    doc["format_version"] = 1;
    doc["asset"] = assetPath;
    doc["type"] = type;
    doc["ok"] = ok;
    doc["settings"] = settings;
    doc["stats"] = stats;
    doc["issues"] = std::move(issuesJson);
    return doc;
}

ImportReport AssetImport::Inspect(const std::string& path, const std::string& projectRoot) {
    ImportReport report;
    const std::string root =
        fs::Normalize(fs::Absolute(projectRoot.empty() ? paths::ProjectRoot() : projectRoot));
    const std::string abs = fs::Normalize(fs::Absolute(IsAbsPath(path) ? path : fs::JoinPath(root, path)));
    report.absolutePath = abs;
    const std::string rootLower = ToLower(root);
    const std::string absLower = ToLower(abs);
    if (absLower.size() > rootLower.size() &&
        absLower.compare(0, rootLower.size(), rootLower) == 0 && absLower[rootLower.size()] == '/') {
        report.assetPath = abs.substr(root.size() + 1);
    } else {
        report.assetPath = fs::Normalize(path);
    }
    const std::string ext = ToLower(fs::Extension(abs));
    if (ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".bmp" || ext == ".tga") {
        report.type = "texture";
    } else if (ext == ".obj") {
        report.type = "model";
    } else if (ext == ".wav" || ext == ".ogg") {
        report.type = "audio";
    } else {
        report.type = "unknown";
    }

    if (!fs::IsRegularFile(abs)) {
        AddIssue(report, ImportSeverity::Error, "file_missing",
                 "Asset file not found: " + report.assetPath, "Check the path and try again.");
        report.ok = false;
        return report;
    }
    const uint64_t fileBytes = fs::FileSize(abs);
    if (fileBytes == 0) {
        AddIssue(report, ImportSeverity::Error, "file_empty", "Asset file is empty.",
                 "Re-export the asset.");
        report.ok = false;
        return report;
    }

    if (report.type == "texture") {
        InspectTexture(report, abs, fileBytes);
    } else if (report.type == "model") {
        InspectModel(report, abs, fileBytes);
    } else if (report.type == "audio") {
        InspectAudio(report, abs, fileBytes);
    } else {
        AddIssue(report, ImportSeverity::Error, "unsupported_format",
                 "Unsupported asset type '" + ext + "' for the import wizard.",
                 "Supported types: png/jpg/bmp/tga (texture), obj (model), wav/ogg (audio).");
    }
    report.ok = !report.HasErrors();
    GE_INFOF("import", ErrorCode::Ok, "Inspected asset '%s' (type=%s, ok=%d, errors=%d, warns=%d, tips=%d)",
             report.assetPath.c_str(), report.type.c_str(), report.ok ? 1 : 0,
             report.Count(ImportSeverity::Error), report.Count(ImportSeverity::Warn),
             report.Count(ImportSeverity::Tip));
    return report;
}

std::string AssetImport::SettingsPathFor(const std::string& assetPath) {
    return fs::Normalize(assetPath) + ".geimport";
}

bool AssetImport::SaveSettings(const ImportReport& report, std::string* outPath,
                               ErrorCode* outError) {
    if (outError != nullptr) *outError = ErrorCode::Ok;
    if (report.absolutePath.empty()) {
        if (outError != nullptr) *outError = ErrorCode::InvalidArgument;
        return false;
    }
    const std::string target = SettingsPathFor(report.absolutePath);
    if (!fs::WriteTextFile(target, report.ToJson().dump(2) + "\n")) {
        GE_ERRORF("import", ErrorCode::FileWriteFailed, "Failed to write import settings '%s'",
                  target.c_str());
        if (outError != nullptr) *outError = ErrorCode::FileWriteFailed;
        return false;
    }
    if (outPath != nullptr) *outPath = target;
    GE_INFOF("import", ErrorCode::Ok, "Wrote import settings '%s'", target.c_str());
    return true;
}

bool AssetImport::LoadSettings(const std::string& geimportPath, nlohmann::json& outDoc,
                               ErrorCode* outError) {
    if (outError != nullptr) *outError = ErrorCode::Ok;
    std::string text;
    if (!fs::ReadTextFile(geimportPath, text)) {
        if (outError != nullptr) *outError = ErrorCode::ResourceNotFound;
        return false;
    }
    nlohmann::json doc = nlohmann::json::parse(text, nullptr, false);
    if (doc.is_discarded() || !doc.is_object()) {
        if (outError != nullptr) *outError = ErrorCode::ResourceLoadFailed;
        return false;
    }
    outDoc = std::move(doc);
    return true;
}

} // namespace ge
