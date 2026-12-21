#include "render/Material.h"

#include "log/Logger.h"
#include "platform/FileSystem.h"
#include "platform/Paths.h"

namespace ge {

using json = nlohmann::json;

namespace {

std::string NormalizeKey(const std::string& path) { return fs::Normalize(path); }

} // namespace

std::map<int, Material::MigrationFn>& MaterialMigrations() {
    static std::map<int, Material::MigrationFn> migrations;
    return migrations;
}

void Material::RegisterMigration(int fromVersion, MigrationFn fn) {
    MaterialMigrations()[fromVersion] = std::move(fn);
}

void Material::ClearMigrations() { MaterialMigrations().clear(); }

const nlohmann::json* Material::FindParam(const std::string& name) const {
    auto it = params.find(name);
    return it == params.end() ? nullptr : &it->second;
}

void Material::SetParam(const std::string& name, const nlohmann::json& value) {
    if (name.empty()) return;
    params[name] = value;
}

bool Material::ParseFromString(const std::string& text, Material& out, ErrorCode* outError) {
    json doc = json::parse(text, nullptr, false);
    if (doc.is_discarded() || !doc.is_object()) {
        GE_ERROR("material", ErrorCode::MaterialParseFailed, "Material JSON parse failed");
        if (outError != nullptr) *outError = ErrorCode::MaterialParseFailed;
        return false;
    }
    int formatVersion = 1;
    if (doc.contains("format_version") && doc["format_version"].is_number_integer()) {
        formatVersion = doc["format_version"].get<int>();
    } else {
        GE_WARN("material", ErrorCode::MaterialParseFailed,
                "Material JSON lacks format_version; assuming legacy version 1");
    }
    if (formatVersion > kLatestFormatVersion) {
        GE_ERRORF("material", ErrorCode::MaterialParseFailed,
                  "Material format_version %d is newer than supported version %d", formatVersion,
                  kLatestFormatVersion);
        if (outError != nullptr) *outError = ErrorCode::MaterialParseFailed;
        return false;
    }
    if (formatVersion < kLatestFormatVersion) {
        auto& migrations = MaterialMigrations();
        for (int v = formatVersion; v < kLatestFormatVersion; ++v) {
            auto it = migrations.find(v);
            if (it == migrations.end() || !it->second(doc)) {
                GE_ERRORF("material", ErrorCode::MaterialParseFailed,
                          "No working material migration from format_version %d to %d", v, v + 1);
                if (outError != nullptr) *outError = ErrorCode::MaterialParseFailed;
                return false;
            }
            doc["format_version"] = v + 1;
        }
    }

    Material material;
    material.name = (doc.contains("name") && doc["name"].is_string())
                        ? doc["name"].get<std::string>()
                        : std::string("material");
    material.shaderPath = (doc.contains("shader") && doc["shader"].is_string())
                              ? doc["shader"].get<std::string>()
                              : std::string("");
    if (material.shaderPath.empty()) {
        GE_ERRORF("material", ErrorCode::MaterialParseFailed,
                  "Material '%s' has no shader path", material.name.c_str());
        if (outError != nullptr) *outError = ErrorCode::MaterialParseFailed;
        return false;
    }
    if (doc.contains("params") && doc["params"].is_object()) {
        for (auto it = doc["params"].begin(); it != doc["params"].end(); ++it) {
            material.params[it.key()] = it.value();
        }
    }
    out = std::move(material);
    if (outError != nullptr) *outError = ErrorCode::Ok;
    return true;
}

bool Material::LoadFromFile(const std::string& path, Material& out, ErrorCode* outError) {
    std::string text;
    if (!fs::Exists(path) || !fs::ReadTextFile(path, text)) {
        GE_ERRORF("material", ErrorCode::MaterialParseFailed, "Material file not found: '%s'",
                  path.c_str());
        if (outError != nullptr) *outError = ErrorCode::MaterialParseFailed;
        return false;
    }
    return ParseFromString(text, out, outError);
}

std::string Material::SaveToString(const Material& material) {
    json doc;
    doc["format_version"] = kLatestFormatVersion;
    doc["name"] = material.name;
    doc["shader"] = material.shaderPath;
    json params = json::object();
    for (const auto& kv : material.params) params[kv.first] = kv.second;
    doc["params"] = std::move(params);
    return doc.dump(2);
}

bool Material::ResolveUniforms(const ShaderDefinition& shader,
                               std::map<std::string, nlohmann::json>& outUniforms,
                               std::vector<std::string>* outWarnings) const {
    outUniforms.clear();
    for (const auto& param : shader.params) {
        json resolved;
        const json* override = FindParam(param.name);
        if (override != nullptr) {
            std::string error;
            if (ValidateShaderParamValue(param.type, *override, &error)) {
                CoerceShaderParamValue(param.type, *override, resolved);
            } else {
                if (outWarnings != nullptr) {
                    outWarnings->push_back("material parameter '" + param.name + "': " + error +
                                           "; using shader default");
                }
                GE_WARNF("material", ErrorCode::MaterialParseFailed,
                         "Material '%s' parameter '%s': %s; using shader default",
                         name.c_str(), param.name.c_str(), error.c_str());
                CoerceShaderParamValue(param.type, param.defaultValue, resolved);
            }
        } else if (!CoerceShaderParamValue(param.type, param.defaultValue, resolved)) {
            if (outWarnings != nullptr) {
                outWarnings->push_back("shader parameter '" + param.name +
                                       "' has an invalid default value");
            }
            resolved = 0.0;
        }
        outUniforms[param.name] = std::move(resolved);
    }
    for (const auto& kv : params) {
        if (shader.FindParam(kv.first) == nullptr) {
            if (outWarnings != nullptr) {
                outWarnings->push_back("unknown material parameter '" + kv.first + "' ignored");
            }
            GE_WARNF("material", ErrorCode::MaterialParseFailed,
                     "Material '%s': unknown parameter '%s' ignored", name.c_str(),
                     kv.first.c_str());
        }
    }
    return true;
}

// ---------------------------------------------------------------------------
// MaterialLibrary
// ---------------------------------------------------------------------------
MaterialLibrary& MaterialLibrary::Get() {
    static MaterialLibrary instance;
    return instance;
}

void MaterialLibrary::Initialize(const std::string& baseDir) {
    m_baseDir = baseDir.empty() ? paths::ProjectRoot() : fs::Normalize(baseDir);
}

void MaterialLibrary::Clear() {
    m_shaders.clear();
    m_materials.clear();
}

std::string MaterialLibrary::ResolvePath(const std::string& path) const {
    const std::string norm = fs::Normalize(path);
    if (norm.size() >= 2 && norm[1] == ':') return norm;
    if (!norm.empty() && (norm[0] == '/' || norm[0] == '\\')) return norm;
    const std::string base = m_baseDir.empty() ? paths::ProjectRoot() : m_baseDir;
    return fs::JoinPath(base, norm);
}

bool MaterialLibrary::Reload(const std::string& path) {
    const std::string key = NormalizeKey(path);
    bool removed = m_materials.erase(key) > 0;
    removed = m_shaders.erase(key) > 0 || removed;
    return removed;
}

std::shared_ptr<const ShaderDefinition> MaterialLibrary::LoadShader(const std::string& path,
                                                                    ErrorCode* outError) {
    const std::string key = NormalizeKey(path);
    auto it = m_shaders.find(key);
    if (it != m_shaders.end()) {
        if (outError != nullptr) *outError = ErrorCode::Ok;
        return it->second;
    }
    auto def = std::make_shared<ShaderDefinition>();
    if (!ShaderDefinition::LoadFromFile(ResolvePath(key), *def, outError)) return nullptr;
    m_shaders[key] = def;
    return def;
}

std::shared_ptr<const Material> MaterialLibrary::LoadMaterial(const std::string& path,
                                                              ErrorCode* outError) {
    const std::string key = NormalizeKey(path);
    auto it = m_materials.find(key);
    if (it != m_materials.end()) {
        if (outError != nullptr) *outError = ErrorCode::Ok;
        return it->second;
    }
    auto material = std::make_shared<Material>();
    if (!Material::LoadFromFile(ResolvePath(key), *material, outError)) return nullptr;
    m_materials[key] = material;
    return material;
}

} // namespace ge
