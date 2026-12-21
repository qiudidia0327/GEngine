#include "render/Shader.h"

#include "log/Logger.h"
#include "platform/FileSystem.h"
#include "render/Material.h"

#include <SDL.h>

#include <cctype>
#include <map>
#include <memory>

namespace ge {

using json = nlohmann::json;

namespace {

const char* kGlslTypeNames[] = {"float", "vec2", "vec3", "vec4", "int", "bool"};

// Removes // and /* */ comments and replaces string literal contents (keeps delimiters) so
// tokenization never sees braces or keywords inside them.
std::string CleanGlsl(const std::string& src) {
    std::string out;
    out.reserve(src.size());
    size_t i = 0;
    while (i < src.size()) {
        const char c = src[i];
        if (c == '/' && i + 1 < src.size() && src[i + 1] == '/') {
            while (i < src.size() && src[i] != '\n') ++i;
            continue;
        }
        if (c == '/' && i + 1 < src.size() && src[i + 1] == '*') {
            i += 2;
            while (i + 1 < src.size() && !(src[i] == '*' && src[i + 1] == '/')) ++i;
            i = (i + 1 < src.size()) ? i + 2 : src.size();
            out += ' ';
            continue;
        }
        if (c == '"' || c == '\'') {
            const char quote = c;
            out += quote;
            ++i;
            while (i < src.size() && src[i] != quote) {
                if (src[i] == '\\' && i + 1 < src.size()) ++i;
                ++i;
            }
            if (i < src.size()) {
                out += quote;
                ++i;
            }
            continue;
        }
        out += c;
        ++i;
    }
    return out;
}

std::vector<std::string> TokenizeGlsl(const std::string& cleaned) {
    std::vector<std::string> tokens;
    size_t i = 0;
    while (i < cleaned.size()) {
        const unsigned char c = static_cast<unsigned char>(cleaned[i]);
        if (std::isspace(c) != 0) {
            ++i;
            continue;
        }
        if (std::isalpha(c) != 0 || c == '_') {
            size_t start = i;
            while (i < cleaned.size()) {
                const unsigned char d = static_cast<unsigned char>(cleaned[i]);
                if (std::isalnum(d) == 0 && d != '_') break;
                ++i;
            }
            tokens.push_back(cleaned.substr(start, i - start));
        } else if (std::isdigit(c) != 0) {
            size_t start = i;
            while (i < cleaned.size()) {
                const unsigned char d = static_cast<unsigned char>(cleaned[i]);
                if (std::isalnum(d) == 0 && d != '.') break;
                ++i;
            }
            tokens.push_back(cleaned.substr(start, i - start));
        } else {
            tokens.push_back(std::string(1, static_cast<char>(c)));
            ++i;
        }
    }
    return tokens;
}

bool ValidateStageSource(const char* stageName, const std::string& source,
                         std::vector<std::string>& errors) {
    const size_t errorsBefore = errors.size();
    if (source.empty()) {
        errors.push_back(std::string(stageName) + " source is empty");
        return false;
    }
    if (source.find("#version") == std::string::npos) {
        errors.push_back(std::string(stageName) + ": missing #version directive");
    }
    const std::string cleaned = CleanGlsl(source);
    int brace = 0, paren = 0, bracket = 0;
    for (char c : cleaned) {
        if (c == '{') ++brace;
        else if (c == '}') { if (--brace < 0) { errors.push_back(std::string(stageName) + ": unbalanced '}'"); brace = 0; } }
        else if (c == '(') ++paren;
        else if (c == ')') { if (--paren < 0) { errors.push_back(std::string(stageName) + ": unbalanced ')'"); paren = 0; } }
        else if (c == '[') ++bracket;
        else if (c == ']') { if (--bracket < 0) { errors.push_back(std::string(stageName) + ": unbalanced ']'"); bracket = 0; } }
    }
    if (brace != 0) errors.push_back(std::string(stageName) + ": unbalanced '{'");
    if (paren != 0) errors.push_back(std::string(stageName) + ": unbalanced '('");
    if (bracket != 0) errors.push_back(std::string(stageName) + ": unbalanced '['");

    const std::vector<std::string> tokens = TokenizeGlsl(cleaned);
    bool hasMain = false;
    for (size_t i = 0; i + 2 < tokens.size(); ++i) {
        if (tokens[i] == "void" && tokens[i + 1] == "main" && tokens[i + 2] == "(") {
            hasMain = true;
            break;
        }
    }
    if (!hasMain) errors.push_back(std::string(stageName) + ": missing 'void main()'");
    return errors.size() == errorsBefore;
}

bool HasUniformDeclaration(const std::string& source, const std::string& glslType,
                           const std::string& name) {
    const std::vector<std::string> tokens = TokenizeGlsl(CleanGlsl(source));
    for (size_t i = 0; i + 3 < tokens.size(); ++i) {
        if (tokens[i] != "uniform") continue;
        if (tokens[i + 1] == glslType && tokens[i + 3] == name) {
            // tokens[i+2] may be an array specifier in rare cases; accept the simple form.
            if (tokens[i + 2] == name) return true;
        }
        if (tokens[i + 1] == glslType && tokens[i + 2] == name) {
            // Accept "uniform type name;" or "uniform type name[...];".
            if (i + 3 < tokens.size() &&
                (tokens[i + 3] == ";" || tokens[i + 3] == "[" || tokens[i + 3] == ",")) {
                return true;
            }
        }
    }
    return false;
}

// ---------------------------------------------------------------------------
// Minimal OpenGL extension loader (no GL headers/link dependency; works on Windows & Linux)
// ---------------------------------------------------------------------------
typedef unsigned int (*PFN_CreateShader)(unsigned int type);
typedef void (*PFN_ShaderSource)(unsigned int shader, int count, const char* const* string, const int* length);
typedef void (*PFN_CompileShader)(unsigned int shader);
typedef void (*PFN_GetShaderiv)(unsigned int shader, unsigned int pname, int* params);
typedef void (*PFN_GetShaderInfoLog)(unsigned int shader, int maxLength, int* length, char* infoLog);
typedef void (*PFN_DeleteShader)(unsigned int shader);
typedef unsigned int (*PFN_CreateProgram)();
typedef void (*PFN_AttachShader)(unsigned int program, unsigned int shader);
typedef void (*PFN_LinkProgram)(unsigned int program);
typedef void (*PFN_GetProgramiv)(unsigned int program, unsigned int pname, int* params);
typedef void (*PFN_GetProgramInfoLog)(unsigned int program, int maxLength, int* length, char* infoLog);
typedef void (*PFN_DeleteProgram)(unsigned int program);
typedef int (*PFN_GetUniformLocation)(unsigned int program, const char* name);
typedef void (*PFN_Uniform1f)(int location, float v0);
typedef void (*PFN_Uniform2f)(int location, float v0, float v1);
typedef void (*PFN_Uniform3f)(int location, float v0, float v1, float v2);
typedef void (*PFN_Uniform4f)(int location, float v0, float v1, float v2, float v3);
typedef void (*PFN_Uniform1i)(int location, int v0);

struct GLApi {
    PFN_CreateShader createShader = nullptr;
    PFN_ShaderSource shaderSource = nullptr;
    PFN_CompileShader compileShader = nullptr;
    PFN_GetShaderiv getShaderiv = nullptr;
    PFN_GetShaderInfoLog getShaderInfoLog = nullptr;
    PFN_DeleteShader deleteShader = nullptr;
    PFN_CreateProgram createProgram = nullptr;
    PFN_AttachShader attachShader = nullptr;
    PFN_LinkProgram linkProgram = nullptr;
    PFN_GetProgramiv getProgramiv = nullptr;
    PFN_GetProgramInfoLog getProgramInfoLog = nullptr;
    PFN_DeleteProgram deleteProgram = nullptr;
    PFN_GetUniformLocation getUniformLocation = nullptr;
    PFN_Uniform1f uniform1f = nullptr;
    PFN_Uniform2f uniform2f = nullptr;
    PFN_Uniform3f uniform3f = nullptr;
    PFN_Uniform4f uniform4f = nullptr;
    PFN_Uniform1i uniform1i = nullptr;
    bool loaded = false;
    bool available = false;

    template <typename T>
    static T LoadProc(const char* name) {
        return reinterpret_cast<T>(SDL_GL_GetProcAddress(name));
    }

    void Load() {
        if (loaded) return;
        loaded = true;
        createShader = LoadProc<PFN_CreateShader>("glCreateShader");
        shaderSource = LoadProc<PFN_ShaderSource>("glShaderSource");
        compileShader = LoadProc<PFN_CompileShader>("glCompileShader");
        getShaderiv = LoadProc<PFN_GetShaderiv>("glGetShaderiv");
        getShaderInfoLog = LoadProc<PFN_GetShaderInfoLog>("glGetShaderInfoLog");
        deleteShader = LoadProc<PFN_DeleteShader>("glDeleteShader");
        createProgram = LoadProc<PFN_CreateProgram>("glCreateProgram");
        attachShader = LoadProc<PFN_AttachShader>("glAttachShader");
        linkProgram = LoadProc<PFN_LinkProgram>("glLinkProgram");
        getProgramiv = LoadProc<PFN_GetProgramiv>("glGetProgramiv");
        getProgramInfoLog = LoadProc<PFN_GetProgramInfoLog>("glGetProgramInfoLog");
        deleteProgram = LoadProc<PFN_DeleteProgram>("glDeleteProgram");
        getUniformLocation = LoadProc<PFN_GetUniformLocation>("glGetUniformLocation");
        uniform1f = LoadProc<PFN_Uniform1f>("glUniform1f");
        uniform2f = LoadProc<PFN_Uniform2f>("glUniform2f");
        uniform3f = LoadProc<PFN_Uniform3f>("glUniform3f");
        uniform4f = LoadProc<PFN_Uniform4f>("glUniform4f");
        uniform1i = LoadProc<PFN_Uniform1i>("glUniform1i");
        available = createShader != nullptr && shaderSource != nullptr && compileShader != nullptr &&
                    getShaderiv != nullptr && getShaderInfoLog != nullptr && deleteShader != nullptr &&
                    createProgram != nullptr && attachShader != nullptr && linkProgram != nullptr &&
                    getProgramiv != nullptr && getProgramInfoLog != nullptr && deleteProgram != nullptr &&
                    getUniformLocation != nullptr && uniform1f != nullptr && uniform2f != nullptr &&
                    uniform3f != nullptr && uniform4f != nullptr && uniform1i != nullptr;
    }
};

GLApi& Api() {
    static GLApi api;
    api.Load();
    return api;
}

constexpr unsigned int kVertexShader = 0x8B31;
constexpr unsigned int kFragmentShader = 0x8B30;
constexpr unsigned int kCompileStatus = 0x8B81;
constexpr unsigned int kLinkStatus = 0x8B82;

bool CompileStage(GLApi& gl, unsigned int type, const char* stage, const std::string& source,
                  std::vector<std::string>& errors, unsigned int& outShader) {
    const unsigned int shader = gl.createShader(type);
    if (shader == 0) {
        errors.push_back(std::string(stage) + ": glCreateShader failed");
        return false;
    }
    const char* src = source.c_str();
    gl.shaderSource(shader, 1, &src, nullptr);
    gl.compileShader(shader);
    int status = 0;
    gl.getShaderiv(shader, kCompileStatus, &status);
    if (status == 0) {
        int logLength = 0;
        gl.getShaderiv(shader, 0x8B84 /*GL_INFO_LOG_LENGTH*/, &logLength);
        std::string log(logLength > 1 ? static_cast<size_t>(logLength) : 1, '\0');
        if (logLength > 0) gl.getShaderInfoLog(shader, logLength, nullptr, log.data());
        while (!log.empty() && log.back() == '\0') log.pop_back();
        errors.push_back(std::string(stage) + " compile error: " + log);
        gl.deleteShader(shader);
        return false;
    }
    outShader = shader;
    return true;
}

} // namespace

const char* ShaderParamTypeName(ShaderParamType type) {
    const int idx = static_cast<int>(type);
    if (idx < 0 || idx >= static_cast<int>(sizeof(kGlslTypeNames) / sizeof(kGlslTypeNames[0]))) {
        return "float";
    }
    return kGlslTypeNames[idx];
}

ShaderParamType ShaderParamTypeFromName(const std::string& name, bool* outOk) {
    for (int i = 0; i < static_cast<int>(sizeof(kGlslTypeNames) / sizeof(kGlslTypeNames[0])); ++i) {
        if (name == kGlslTypeNames[i]) {
            if (outOk != nullptr) *outOk = true;
            return static_cast<ShaderParamType>(i);
        }
    }
    if (outOk != nullptr) *outOk = false;
    return ShaderParamType::Float;
}

bool ValidateShaderParamValue(ShaderParamType type, const nlohmann::json& value,
                              std::string* outError) {
    auto fail = [&](const std::string& message) {
        if (outError != nullptr) *outError = message;
        return false;
    };
    switch (type) {
        case ShaderParamType::Float:
            return value.is_number() ? true : fail("expected a number");
        case ShaderParamType::Int:
            return value.is_number() ? true : fail("expected an integer");
        case ShaderParamType::Bool:
            return value.is_boolean() ? true : fail("expected a boolean");
        case ShaderParamType::Vec2:
        case ShaderParamType::Vec3:
        case ShaderParamType::Vec4: {
            const size_t need = static_cast<size_t>(static_cast<int>(type) + 1);
            if (!value.is_array() || value.size() < need) {
                return fail("expected an array of " + std::to_string(need) + " numbers");
            }
            for (size_t i = 0; i < need; ++i) {
                if (!value[i].is_number()) return fail("array elements must be numbers");
            }
            return true;
        }
    }
    return fail("unknown parameter type");
}

bool CoerceShaderParamValue(ShaderParamType type, const nlohmann::json& value,
                            nlohmann::json& outValue) {
    if (!ValidateShaderParamValue(type, value)) return false;
    switch (type) {
        case ShaderParamType::Float:
            outValue = value.get<double>();
            return true;
        case ShaderParamType::Int:
            outValue = static_cast<int64_t>(value.get<double>());
            return true;
        case ShaderParamType::Bool:
            outValue = value.get<bool>();
            return true;
        case ShaderParamType::Vec2:
        case ShaderParamType::Vec3:
        case ShaderParamType::Vec4: {
            const size_t need = static_cast<size_t>(static_cast<int>(type) + 1);
            nlohmann::json arr = nlohmann::json::array();
            for (size_t i = 0; i < need; ++i) arr.push_back(value[i].get<double>());
            outValue = std::move(arr);
            return true;
        }
    }
    return false;
}

std::map<int, ShaderDefinition::MigrationFn>& ShaderMigrations() {
    static std::map<int, ShaderDefinition::MigrationFn> migrations;
    return migrations;
}

void ShaderDefinition::RegisterMigration(int fromVersion, MigrationFn fn) {
    ShaderMigrations()[fromVersion] = std::move(fn);
}

void ShaderDefinition::ClearMigrations() { ShaderMigrations().clear(); }

const ShaderParamDef* ShaderDefinition::FindParam(const std::string& name) const {
    for (const auto& param : params) {
        if (param.name == name) return &param;
    }
    return nullptr;
}

bool ShaderDefinition::Validate(std::vector<std::string>* outErrors) const {
    std::vector<std::string> errors;
    if (name.empty()) errors.push_back("shader name is empty");
    ValidateStageSource("vertex", vertexSource, errors);
    ValidateStageSource("fragment", fragmentSource, errors);
    std::map<std::string, int> seen;
    for (const auto& param : params) {
        if (param.name.empty()) {
            errors.push_back("parameter has an empty name");
            continue;
        }
        if (++seen[param.name] > 1) {
            errors.push_back("duplicate parameter '" + param.name + "'");
        }
        std::string valueError;
        if (!ValidateShaderParamValue(param.type, param.defaultValue, &valueError)) {
            errors.push_back("parameter '" + param.name + "' default: " + valueError);
        }
        const std::string glslType = ShaderParamTypeName(param.type);
        if (!HasUniformDeclaration(fragmentSource, glslType, param.name) &&
            !HasUniformDeclaration(vertexSource, glslType, param.name)) {
            errors.push_back("uniform " + glslType + " " + param.name +
                             " is not declared in vertex or fragment stage");
        }
    }
    if (outErrors != nullptr) *outErrors = errors;
    return errors.empty();
}

bool ShaderDefinition::ParseFromString(const std::string& text, ShaderDefinition& out,
                                       ErrorCode* outError) {
    json doc = json::parse(text, nullptr, false);
    if (doc.is_discarded() || !doc.is_object()) {
        GE_ERROR("shader", ErrorCode::ShaderParseFailed, "Shader JSON parse failed");
        if (outError != nullptr) *outError = ErrorCode::ShaderParseFailed;
        return false;
    }
    int formatVersion = 1;
    if (doc.contains("format_version") && doc["format_version"].is_number_integer()) {
        formatVersion = doc["format_version"].get<int>();
    } else {
        GE_WARN("shader", ErrorCode::ShaderParseFailed,
                "Shader JSON lacks format_version; assuming legacy version 1");
    }
    if (formatVersion > kLatestFormatVersion) {
        GE_ERRORF("shader", ErrorCode::ShaderParseFailed,
                  "Shader format_version %d is newer than supported version %d", formatVersion,
                  kLatestFormatVersion);
        if (outError != nullptr) *outError = ErrorCode::ShaderParseFailed;
        return false;
    }
    if (formatVersion < kLatestFormatVersion) {
        auto& migrations = ShaderMigrations();
        for (int v = formatVersion; v < kLatestFormatVersion; ++v) {
            auto it = migrations.find(v);
            if (it == migrations.end() || !it->second(doc)) {
                GE_ERRORF("shader", ErrorCode::ShaderParseFailed,
                          "No working shader migration from format_version %d to %d", v, v + 1);
                if (outError != nullptr) *outError = ErrorCode::ShaderParseFailed;
                return false;
            }
            doc["format_version"] = v + 1;
        }
    }

    ShaderDefinition def;
    def.name = (doc.contains("name") && doc["name"].is_string())
                   ? doc["name"].get<std::string>()
                   : std::string("shader");
    if (!doc.contains("vertex") || !doc["vertex"].is_string() || !doc.contains("fragment") ||
        !doc["fragment"].is_string()) {
        GE_ERROR("shader", ErrorCode::ShaderParseFailed,
                 "Shader JSON requires string 'vertex' and 'fragment' sources");
        if (outError != nullptr) *outError = ErrorCode::ShaderParseFailed;
        return false;
    }
    def.vertexSource = doc["vertex"].get<std::string>();
    def.fragmentSource = doc["fragment"].get<std::string>();
    if (doc.contains("params") && doc["params"].is_array()) {
        for (const auto& pj : doc["params"]) {
            if (!pj.is_object()) continue;
            ShaderParamDef param;
            if (pj.contains("name") && pj["name"].is_string()) {
                param.name = pj["name"].get<std::string>();
            }
            if (param.name.empty()) {
                GE_WARN("shader", ErrorCode::ShaderParseFailed, "Skipping shader param without name");
                continue;
            }
            std::string typeName = "float";
            if (pj.contains("type") && pj["type"].is_string()) {
                typeName = pj["type"].get<std::string>();
            }
            bool typeOk = false;
            param.type = ShaderParamTypeFromName(typeName, &typeOk);
            if (!typeOk) {
                GE_WARNF("shader", ErrorCode::ShaderParseFailed,
                         "Unknown shader param type '%s' for '%s'; using float", typeName.c_str(),
                         param.name.c_str());
            }
            param.defaultValue = pj.contains("default") ? pj["default"] : json(0.0);
            if (pj.contains("description") && pj["description"].is_string()) {
                param.description = pj["description"].get<std::string>();
            }
            def.params.push_back(std::move(param));
        }
    }
    out = std::move(def);
    if (outError != nullptr) *outError = ErrorCode::Ok;
    return true;
}

bool ShaderDefinition::LoadFromFile(const std::string& path, ShaderDefinition& out,
                                    ErrorCode* outError) {
    std::string text;
    if (!fs::Exists(path) || !fs::ReadTextFile(path, text)) {
        GE_ERRORF("shader", ErrorCode::ResourceNotFound, "Shader file not found: '%s'", path.c_str());
        if (outError != nullptr) *outError = ErrorCode::ResourceNotFound;
        return false;
    }
    return ParseFromString(text, out, outError);
}

std::string ShaderDefinition::SaveToString(const ShaderDefinition& definition) {
    json doc;
    doc["format_version"] = kLatestFormatVersion;
    doc["name"] = definition.name;
    doc["vertex"] = definition.vertexSource;
    doc["fragment"] = definition.fragmentSource;
    json params = json::array();
    for (const auto& param : definition.params) {
        json pj;
        pj["name"] = param.name;
        pj["type"] = ShaderParamTypeName(param.type);
        pj["default"] = param.defaultValue;
        if (!param.description.empty()) pj["description"] = param.description;
        params.push_back(std::move(pj));
    }
    doc["params"] = std::move(params);
    return doc.dump(2);
}

GLShaderProgram::~GLShaderProgram() { Destroy(); }

void GLShaderProgram::Destroy() {
    if (m_program != 0) {
        GLApi& gl = Api();
        if (gl.available && gl.deleteProgram != nullptr) gl.deleteProgram(m_program);
        m_program = 0;
    }
}

bool GLShaderProgram::Compile(const ShaderDefinition& definition,
                              std::vector<std::string>* outErrors) {
    Destroy();
    std::vector<std::string> errors;
    if (!definition.Validate(&errors)) {
        if (outErrors != nullptr) *outErrors = errors;
        for (const auto& e : errors) {
            GE_ERRORF("shader", ErrorCode::ShaderCompileFailed, "Shader '%s': %s",
                      definition.name.c_str(), e.c_str());
        }
        return false;
    }
    GLApi& gl = Api();
    if (!gl.available) {
        // Headless / no GL context: structural validation succeeded; never touch GL.
        GE_INFOF("shader", ErrorCode::Ok,
                 "Shader '%s' validated structurally (no OpenGL context; GPU compile skipped)",
                 definition.name.c_str());
        if (outErrors != nullptr) outErrors->clear();
        return true;
    }
    unsigned int vs = 0;
    unsigned int fs = 0;
    if (!CompileStage(gl, kVertexShader, "vertex", definition.vertexSource, errors, vs)) {
        if (outErrors != nullptr) *outErrors = errors;
        for (const auto& e : errors) {
            GE_ERRORF("shader", ErrorCode::ShaderCompileFailed, "Shader '%s': %s",
                      definition.name.c_str(), e.c_str());
        }
        return false;
    }
    if (!CompileStage(gl, kFragmentShader, "fragment", definition.fragmentSource, errors, fs)) {
        gl.deleteShader(vs);
        if (outErrors != nullptr) *outErrors = errors;
        for (const auto& e : errors) {
            GE_ERRORF("shader", ErrorCode::ShaderCompileFailed, "Shader '%s': %s",
                      definition.name.c_str(), e.c_str());
        }
        return false;
    }
    const unsigned int program = gl.createProgram();
    gl.attachShader(program, vs);
    gl.attachShader(program, fs);
    gl.linkProgram(program);
    gl.deleteShader(vs);
    gl.deleteShader(fs);
    int status = 0;
    gl.getProgramiv(program, kLinkStatus, &status);
    if (status == 0) {
        int logLength = 0;
        gl.getProgramiv(program, 0x8B84 /*GL_INFO_LOG_LENGTH*/, &logLength);
        std::string log(logLength > 1 ? static_cast<size_t>(logLength) : 1, '\0');
        if (logLength > 0) gl.getProgramInfoLog(program, logLength, nullptr, log.data());
        while (!log.empty() && log.back() == '\0') log.pop_back();
        errors.push_back("link error: " + log);
        gl.deleteProgram(program);
        if (outErrors != nullptr) *outErrors = errors;
        GE_ERRORF("shader", ErrorCode::ShaderCompileFailed, "Shader '%s': %s",
                  definition.name.c_str(), errors.back().c_str());
        return false;
    }
    m_program = program;
    if (outErrors != nullptr) outErrors->clear();
    GE_INFOF("shader", ErrorCode::Ok, "Compiled shader '%s' on GPU (program %u)",
             definition.name.c_str(), m_program);
    return true;
}

bool GLShaderProgram::ApplyMaterial(const Material& material, const ShaderDefinition& definition,
                                    std::vector<std::string>* outWarnings) const {
    std::map<std::string, json> uniforms;
    if (!material.ResolveUniforms(definition, uniforms, outWarnings)) return false;
    if (m_program == 0) return true; // headless: structural binding only
    GLApi& gl = Api();
    if (!gl.available) return true;
    for (const auto& kv : uniforms) {
        const ShaderParamDef* def = definition.FindParam(kv.first);
        if (def == nullptr) continue;
        const int location = gl.getUniformLocation(m_program, kv.first.c_str());
        if (location < 0) continue; // optimized out / unused in this shader
        const json& value = kv.second;
        switch (def->type) {
            case ShaderParamType::Float:
                gl.uniform1f(location, static_cast<float>(value.get<double>()));
                break;
            case ShaderParamType::Int:
                gl.uniform1i(location, static_cast<int>(value.get<int64_t>()));
                break;
            case ShaderParamType::Bool:
                gl.uniform1i(location, value.get<bool>() ? 1 : 0);
                break;
            case ShaderParamType::Vec2:
                gl.uniform2f(location, static_cast<float>(value[0].get<double>()),
                             static_cast<float>(value[1].get<double>()));
                break;
            case ShaderParamType::Vec3:
                gl.uniform3f(location, static_cast<float>(value[0].get<double>()),
                             static_cast<float>(value[1].get<double>()),
                             static_cast<float>(value[2].get<double>()));
                break;
            case ShaderParamType::Vec4:
                gl.uniform4f(location, static_cast<float>(value[0].get<double>()),
                             static_cast<float>(value[1].get<double>()),
                             static_cast<float>(value[2].get<double>()),
                             static_cast<float>(value[3].get<double>()));
                break;
        }
    }
    return true;
}

} // namespace ge
