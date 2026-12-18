#pragma once

#include "render/Shader.h"

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace ge {

// Material description (.gemat JSON, format_version + migration chain):
// {
//   "format_version": 1,
//   "name": "gold_tint",
//   "shader": "assets/shaders/sprite_tint.geshader",
//   "params": { "u_tint": [1.0, 0.85, 0.2, 1.0], "u_intensity": 1.1 }
// }
struct Material {
    static constexpr int kLatestFormatVersion = 1;

    std::string name;
    std::string shaderPath;
    std::map<std::string, nlohmann::json> params;

    const nlohmann::json* FindParam(const std::string& name) const;
    void SetParam(const std::string& name, const nlohmann::json& value);

    static bool ParseFromString(const std::string& text, Material& out,
                                ErrorCode* outError = nullptr);
    static bool LoadFromFile(const std::string& path, Material& out,
                             ErrorCode* outError = nullptr);
    static std::string SaveToString(const Material& material);

    // Resolves every shader parameter to a typed uniform value (material value coerced to the
    // declared type, otherwise the shader default). Unknown material params produce warnings
    // and are ignored; invalid value types fall back to the shader default with a warning.
    bool ResolveUniforms(const ShaderDefinition& shader,
                         std::map<std::string, nlohmann::json>& outUniforms,
                         std::vector<std::string>* outWarnings = nullptr) const;

    // ---- format_version migration chain (vN -> vN+1) ----
    using MigrationFn = std::function<bool(nlohmann::json&)>;
    static void RegisterMigration(int fromVersion, MigrationFn fn);
    static void ClearMigrations();
};

// Shared material/shader cache: loading the same .gemat/.geshader path returns the same
// shared_ptr (material reuse across nodes). Reload() drops cached entries for hot reload.
class MaterialLibrary {
public:
    static MaterialLibrary& Get();

    void Initialize(const std::string& baseDir = "");
    void Clear();
    bool Reload(const std::string& path);

    std::shared_ptr<const ShaderDefinition> LoadShader(const std::string& path,
                                                       ErrorCode* outError = nullptr);
    std::shared_ptr<const Material> LoadMaterial(const std::string& path,
                                                 ErrorCode* outError = nullptr);
    size_t CachedShaderCount() const { return m_shaders.size(); }
    size_t CachedMaterialCount() const { return m_materials.size(); }
    std::string ResolvePath(const std::string& path) const;

private:
    MaterialLibrary() = default;
    std::string m_baseDir;
    std::map<std::string, std::shared_ptr<const ShaderDefinition>> m_shaders;
    std::map<std::string, std::shared_ptr<const Material>> m_materials;
};

} // namespace ge
