#pragma once

#include "core/ErrorCode.h"
#include "nlohmann/json.hpp"

#include <functional>
#include <map>
#include <string>
#include <vector>

namespace ge {

class Material;

enum class ShaderParamType : int {
    Float = 0,
    Vec2 = 1,
    Vec3 = 2,
    Vec4 = 3,
    Int = 4,
    Bool = 5,
};

const char* ShaderParamTypeName(ShaderParamType type); // "float" / "vec2" / "vec3" / "vec4" / "int" / "bool"
ShaderParamType ShaderParamTypeFromName(const std::string& name, bool* outOk = nullptr);

// Validates a JSON value against a parameter type (number, [x,y], [x,y,z], [x,y,z,w], integer, bool).
bool ValidateShaderParamValue(ShaderParamType type, const nlohmann::json& value,
                              std::string* outError = nullptr);
// Converts a JSON value to the canonical representation of the parameter type (e.g. integer
// numbers become floats for float params; bool/int coerce to float for float params).
bool CoerceShaderParamValue(ShaderParamType type, const nlohmann::json& value,
                            nlohmann::json& outValue);

struct ShaderParamDef {
    std::string name;
    ShaderParamType type = ShaderParamType::Float;
    nlohmann::json defaultValue;
    std::string description;
};

// .geshader JSON definition (format_version + vertex/fragment GLSL + typed parameters):
// {
//   "format_version": 1,
//   "name": "sprite_tint",
//   "vertex": "#version 330 core\n...",
//   "fragment": "#version 330 core\n...",
//   "params": [ {"name":"u_tint","type":"vec4","default":[1,1,1,1]} ]
// }
struct ShaderDefinition {
    static constexpr int kLatestFormatVersion = 1;

    std::string name;
    std::string vertexSource;
    std::string fragmentSource;
    std::vector<ShaderParamDef> params;

    const ShaderParamDef* FindParam(const std::string& name) const;

    // Structural GLSL validation that works without an OpenGL context: #version, void main(),
    // balanced delimiters, uniform declarations for every parameter and default type checks.
    bool Validate(std::vector<std::string>* outErrors = nullptr) const;

    static bool ParseFromString(const std::string& text, ShaderDefinition& out,
                                ErrorCode* outError = nullptr);
    static bool LoadFromFile(const std::string& path, ShaderDefinition& out,
                             ErrorCode* outError = nullptr);
    static std::string SaveToString(const ShaderDefinition& definition);

    // ---- format_version migration chain (vN -> vN+1) ----
    using MigrationFn = std::function<bool(nlohmann::json&)>;
    static void RegisterMigration(int fromVersion, MigrationFn fn);
    static void ClearMigrations();
};

// GPU shader program. When an OpenGL context is current, Compile() builds and links the
// vertex/fragment programs; without a GL context (headless/agent runs) it performs structural
// validation only and leaves the GL program handle at 0 so no GL calls are ever made.
class GLShaderProgram {
public:
    GLShaderProgram() = default;
    ~GLShaderProgram();
    GLShaderProgram(const GLShaderProgram&) = delete;
    GLShaderProgram& operator=(const GLShaderProgram&) = delete;

    // Returns false only when structural validation or (if a context is current) GPU
    // compilation/linking fails.
    bool Compile(const ShaderDefinition& definition, std::vector<std::string>* outErrors = nullptr);
    void Destroy();
    bool IsValid() const { return m_program != 0; }
    bool CompiledOnGpu() const { return m_program != 0; }
    unsigned int Handle() const { return m_program; }

    // Resolves material params against the shader definition and uploads uniforms when the
    // program exists on the GPU (headless: structural binding/validation only).
    bool ApplyMaterial(const Material& material, const ShaderDefinition& definition,
                       std::vector<std::string>* outWarnings = nullptr) const;

private:
    unsigned int m_program = 0;
};

} // namespace ge
