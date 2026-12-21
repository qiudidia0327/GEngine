#include "build/AssetImport.h"

#include "import/AtlasSlice.h"
#include "import/GltfLoader.h"

#include "log/Logger.h"
#include "platform/FileSystem.h"
#include "platform/Paths.h"

#include "miniaudio/miniaudio.h"
#include "stb/stb_image.h"
#include "tinyobjloader/tiny_obj_loader.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <limits>
#include <sstream>

// Optional parallel tilemap module (owner D). The header may not exist until that module lands;
// __has_include keeps this TU compiling. When present, Import() converts Tiled files to .getilemap.
#if defined(__has_include)
#  if __has_include("tilemap/TileMapProject.h")
#    include "tilemap/TileMapProject.h"
#    define GE_HAVE_TILEMAP_MODULE 1
#  endif
#endif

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

void InspectGltf(ImportReport& report, const std::string& absPath, uint64_t fileBytes) {
    std::string err;
    nlohmann::json stats;
    if (!import::ValidateGltfFile(absPath, &err, &stats)) {
        AddIssue(report, ImportSeverity::Error, "gltf_parse_failed",
                 "glTF validation failed: " + err,
                 "Re-export as glTF 2.0 (.gltf/.glb) with POSITION triangle primitives.");
        return;
    }
    report.stats = stats;
    report.stats["file_bytes"] = fileBytes;
    report.settings = {{"scale", 1.0}, {"axis", "y_up"}, {"generate_normals", false}};
    report.ok = true;
}

void InspectFont(ImportReport& report, const std::string& absPath, uint64_t fileBytes) {
    std::vector<uint8_t> bytes;
    if (!fs::ReadBinaryFile(absPath, bytes) || bytes.size() < 4) {
        AddIssue(report, ImportSeverity::Error, "font_empty", "Font file is empty or unreadable.",
                 "Re-export the font as TTF/OTF.");
        return;
    }
    const uint32_t magic = (static_cast<uint32_t>(bytes[0]) << 24) |
                           (static_cast<uint32_t>(bytes[1]) << 16) |
                           (static_cast<uint32_t>(bytes[2]) << 8) |
                           static_cast<uint32_t>(bytes[3]);
    const bool valid = magic == 0x00010000u || magic == 0x74727565u || magic == 0x4F54544Fu ||
                       magic == 0x74797031u;
    if (!valid) {
        AddIssue(report, ImportSeverity::Error, "font_invalid",
                 "File is not a valid TTF/OTF font (bad magic).",
                 "Provide a .ttf/.otf font file.");
        return;
    }
    const char* format = (magic == 0x4F54544Fu) ? "otf" : "ttf";
    report.stats = {{"file_bytes", fileBytes}, {"format", format}};
    report.settings = {{"font_format", format}};
    report.ok = true;
}

void InspectShader(ImportReport& report, const std::string& absPath, uint64_t fileBytes) {
    std::string text;
    if (!fs::ReadTextFile(absPath, text) || text.empty()) {
        AddIssue(report, ImportSeverity::Error, "shader_empty", "Shader file is empty or unreadable.",
                 "Provide a non-empty GLSL shader (.vert/.frag/.glsl/.shader).");
        return;
    }
    report.stats = {{"file_bytes", fileBytes}, {"bytes", static_cast<uint64_t>(text.size())}};
    report.settings = {{"shader_type", "glsl"}};
    if (text.find("main") == std::string::npos) {
        AddIssue(report, ImportSeverity::Tip, "shader_no_main",
                 "Shader source does not contain a 'main' entry point.",
                 "Add void main() { ... } for a compilable vertex/fragment shader.");
    }
    report.ok = true;
}

bool LooksLikeTiledJson(const std::string& text) {
    nlohmann::json doc = nlohmann::json::parse(text, nullptr, false);
    if (!doc.is_object()) return false;
    return doc.contains("layers") || doc.contains("tilesets") || doc.contains("orientation");
}

void InspectTilemap(ImportReport& report, const std::string& absPath, uint64_t fileBytes,
                    const std::string& ext) {
    std::string text;
    if (!fs::ReadTextFile(absPath, text) || text.empty()) {
        AddIssue(report, ImportSeverity::Error, "tilemap_empty",
                 "Tiled map file is empty or unreadable.", "Export the map from Tiled as .tmx/.tsx/.tmj.");
        return;
    }
    bool valid = false;
    if (ext == ".tmx" || ext == ".tsx") {
        const std::string lower = ToLower(text);
        valid = lower.find("<map") != std::string::npos || lower.find("<tileset") != std::string::npos;
    } else {
        valid = LooksLikeTiledJson(text);
    }
    if (!valid) {
        AddIssue(report, ImportSeverity::Error, "tilemap_invalid",
                 "File does not look like a Tiled map/tileset.",
                 "Use a Tiled .tmx/.tsx/.tmj file (or Tiled JSON with layers/tilesets).");
        return;
    }
    report.stats = {{"file_bytes", fileBytes}, {"format", ext}};
    report.settings = {{"tilemap_format", "tiled"}};
    report.ok = true;
}

// ---- Import() helpers ----

std::string DefaultSubdirForType(const std::string& type) {
    if (type == "texture") return "textures";
    if (type == "model") return "models";
    if (type == "audio") return "sounds";
    if (type == "font") return "fonts";
    if (type == "shader") return "shaders";
    if (type == "tilemap") return "maps";
    return "assets";
}

// Accepts relative subdirectories only; rejects drive letters, leading slashes and ".." tokens.
bool IsSafeRelativeSubdir(const std::string& dest) {
    if (dest.empty()) return false;
    if (dest.size() >= 2 && dest[1] == ':') return false;
    if (dest[0] == '/' || dest[0] == '\\') return false;
    std::string token;
    std::istringstream ss(dest);
    while (std::getline(ss, token, '/')) {
        if (token == "..") return false;
    }
    return true;
}

std::string UniqueDestinationPath(const std::string& targetPath) {
    const std::string dir = fs::ParentPath(targetPath);
    const std::string stem = fs::Stem(targetPath);
    const std::string ext = fs::Extension(targetPath);
    for (int i = 1; i < 100000; ++i) {
        const std::string candidate = fs::JoinPath(dir, stem + "_" + std::to_string(i) + ext);
        if (!fs::Exists(candidate)) return candidate;
    }
    return targetPath;
}

nlohmann::json ResolveSliceOptions(const nlohmann::json& options, const std::string& sourceAbs) {
    if (options.is_object() && options.contains("slice") && options["slice"].is_object()) {
        return options["slice"];
    }
    // Fall back to a slice block persisted in the source's .geimport settings.
    nlohmann::json doc;
    ErrorCode err = ErrorCode::Ok;
    if (AssetImport::LoadSettings(AssetImport::SettingsPathFor(sourceAbs), doc, &err) &&
        doc.is_object() && doc.contains("settings") && doc["settings"].is_object() &&
        doc["settings"].contains("slice") && doc["settings"]["slice"].is_object()) {
        return doc["settings"]["slice"];
    }
    return nlohmann::json(nullptr);
}

bool ParseSliceOptions(const nlohmann::json& slice, int& tileW, int& tileH, int& margin,
                        int& spacing) {
    if (!slice.is_object()) return false;
    tileW = slice.value("tileWidth", slice.value("tile_width", 0));
    tileH = slice.value("tileHeight", slice.value("tile_height", 0));
    margin = slice.value("margin", 0);
    spacing = slice.value("spacing", 0);
    return tileW > 0 && tileH > 0;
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
    doc["imported_to"] = importedTo;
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
    } else if (ext == ".obj" || ext == ".gltf" || ext == ".glb") {
        report.type = "model";
    } else if (ext == ".wav" || ext == ".ogg" || ext == ".mp3" || ext == ".flac") {
        report.type = "audio";
    } else if (ext == ".ttf" || ext == ".otf") {
        report.type = "font";
    } else if (ext == ".vert" || ext == ".frag" || ext == ".glsl" || ext == ".shader") {
        report.type = "shader";
    } else if (ext == ".tmx" || ext == ".tsx" || ext == ".tmj") {
        report.type = "tilemap";
    } else if (ext == ".json") {
        std::string probe;
        if (fs::IsRegularFile(abs) && fs::ReadTextFile(abs, probe) && LooksLikeTiledJson(probe)) {
            report.type = "tilemap";
        } else {
            report.type = "unknown";
        }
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
        if (ext == ".gltf" || ext == ".glb") InspectGltf(report, abs, fileBytes);
        else InspectModel(report, abs, fileBytes);
    } else if (report.type == "audio") {
        InspectAudio(report, abs, fileBytes);
    } else if (report.type == "font") {
        InspectFont(report, abs, fileBytes);
    } else if (report.type == "shader") {
        InspectShader(report, abs, fileBytes);
    } else if (report.type == "tilemap") {
        InspectTilemap(report, abs, fileBytes, ext);
    } else {
        AddIssue(report, ImportSeverity::Error, "unsupported_format",
                 "Unsupported asset type '" + ext + "' for the import wizard.",
                 "Supported: png/jpg/bmp/tga (texture), obj/gltf/glb (model), wav/ogg/mp3/flac "
                 "(audio), ttf/otf (font), vert/frag/glsl/shader (shader), tmx/tsx/tmj/json (tilemap).");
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

ImportReport AssetImport::Import(const std::string& sourcePath, const std::string& projectRoot,
                                 const nlohmann::json& options) {
    // Step 1: validate/decode first. Inspect() never writes files, so a failed validation leaves
    // no half-copied destination behind. Wrap in try/catch so a malformed parser exception becomes
    // an Error report instead of propagating (and no copy has happened yet at this point).
    ImportReport report;
    try {
        report = Inspect(sourcePath, projectRoot);
    } catch (const std::exception& e) {
        report = ImportReport{};
        report.assetPath = sourcePath;
        report.absolutePath = fs::Absolute(sourcePath);
        report.type = "unknown";
        AddIssue(report, ImportSeverity::Error, "import_exception",
                 std::string("Import validation threw: ") + e.what(),
                 "The source file may be malformed.");
        report.ok = false;
        return report;
    }
    if (!report.ok) {
        GE_INFOF("import", ErrorCode::Ok, "Import aborted (validation failed): '%s'",
                  report.assetPath.c_str());
        return report;
    }

    const std::string root =
        fs::Normalize(fs::Absolute(projectRoot.empty() ? paths::ProjectRoot() : projectRoot));

    // Step 2: resolve destination subdirectory (default per type, options["dest"] override).
    std::string subdir = DefaultSubdirForType(report.type);
    if (options.is_object() && options.contains("dest") && options["dest"].is_string()) {
        std::string requested = fs::Normalize(options["dest"].get<std::string>());
        while (requested.rfind("./", 0) == 0) requested = requested.substr(2);
        const std::string lowerRequested = ToLower(requested);
        if (lowerRequested.rfind("assets/", 0) == 0) requested = requested.substr(7);
        if (!IsSafeRelativeSubdir(requested)) {
            AddIssue(report, ImportSeverity::Error, "invalid_dest",
                     "Invalid import destination '" + options["dest"].get<std::string>() + "'",
                     "Use a relative subdirectory under assets/ without drive letters or '..'.");
            report.ok = false;
            return report;
        }
        if (!requested.empty()) subdir = requested;
    }

    const std::string destDir = fs::JoinPath(fs::JoinPath(root, "assets"), subdir);
    const std::string fileName = fs::FileName(report.absolutePath);
    std::string targetPath = fs::JoinPath(destDir, fileName);

    bool overwrite = true;
    if (options.is_object() && options.contains("overwrite") && options["overwrite"].is_boolean()) {
        overwrite = options["overwrite"].get<bool>();
    }
    if (!overwrite && fs::Exists(targetPath)) {
        targetPath = UniqueDestinationPath(targetPath);
    }

    // Step 3: copy (skip when source already equals the destination).
    const bool sameFile = fs::Normalize(report.absolutePath) == fs::Normalize(targetPath);
    if (!sameFile) {
        if (!fs::CopyFile(report.absolutePath, targetPath, true)) {
            AddIssue(report, ImportSeverity::Error, "copy_failed",
                     "Failed to copy asset to '" + targetPath + "'",
                     "Check destination permissions and available disk space.");
            report.ok = false;
            return report;
        }
    }

    std::string importedRel = fs::Relative(targetPath, root);
    if (importedRel.empty() || importedRel[0] == '.') {
        importedRel = fs::Normalize(fs::JoinPath(fs::JoinPath("assets", subdir), fileName));
    }

    // Step 4a: texture atlas slicing (options.slice, or persisted .geimport settings).
    if (report.type == "texture") {
        const nlohmann::json sliceOpts = ResolveSliceOptions(options, report.absolutePath);
        if (sliceOpts.is_object()) {
            int tileW = 0, tileH = 0, margin = 0, spacing = 0;
            if (ParseSliceOptions(sliceOpts, tileW, tileH, margin, spacing)) {
                const std::string stem = fs::Stem(fileName);
                std::string atlasJsonPath;
                std::vector<import::AtlasSliceRect> slices;
                const int count = import::SliceAtlasToFiles(
                    targetPath, destDir, stem, tileW, tileH, margin, spacing, &atlasJsonPath, &slices);
                if (count > 0) {
                    report.stats["slices"] = count;
                    report.stats["atlas_json"] = fs::Relative(atlasJsonPath, root);
                    report.settings["slice"] = sliceOpts;
                    AddIssue(report, ImportSeverity::Tip, "atlas_sliced",
                             "Sliced texture into " + std::to_string(count) + " tiles.", "");
                } else {
                    AddIssue(report, ImportSeverity::Warn, "slice_failed",
                             "Atlas slicing produced no tiles for the given geometry.",
                             "Check tileWidth/tileHeight against the image size.");
                }
            }
        }
    }

    // Step 4b: Tiled map bridge to the tilemap module (owner D). The module landed as
    // ge::TileMapData (ImportTiled + SaveToFile); the __has_include guard keeps this TU
    // compilable before the module exists.
    if (report.type == "tilemap") {
#ifdef GE_HAVE_TILEMAP_MODULE
        const std::string getilemapPath =
            fs::JoinPath(destDir, fs::Stem(fileName) + ".getilemap");
        ge::TileMapData tileMap;
        std::string convErr;
        if (ge::TileMapData::ImportTiled(targetPath, tileMap, &convErr) &&
            tileMap.SaveToFile(getilemapPath, &convErr)) {
            importedRel = fs::Relative(getilemapPath, root);
            report.stats["converted"] = true;
            report.stats["getilemap"] = importedRel;
        } else {
            AddIssue(report, ImportSeverity::Warn, "tilemap_convert_failed",
                     "Tiled map copied but .getilemap conversion failed: " + convErr,
                     "The raw Tiled file remains available under assets/maps.");
        }
#endif
    }

    // Step 5: finalize report + persist .geimport next to the source.
    report.importedTo = importedRel;
    report.stats["imported_to"] = importedRel;
    report.stats["imported_bytes"] = fs::FileSize(targetPath);
    report.ok = !report.HasErrors();

    std::string settingsPath;
    ErrorCode saveErr = ErrorCode::Ok;
    SaveSettings(report, &settingsPath, &saveErr);

    GE_INFOF("import", ErrorCode::Ok, "Imported '%s' -> '%s' (type=%s, ok=%d)",
             report.assetPath.c_str(), importedRel.c_str(), report.type.c_str(),
             report.ok ? 1 : 0);
    return report;
}

} // namespace ge
