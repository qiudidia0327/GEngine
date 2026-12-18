#include "GE_Test.h"

#include "core/ErrorCode.h"
#include "platform/FileSystem.h"
#include "platform/Paths.h"
#include "render/Material.h"
#include "render/Shader.h"

#include <map>
#include <string>
#include <vector>

using namespace ge;

namespace {

std::string SampleShaderPath() {
    return fs::JoinPath(paths::EngineRoot(), "assets/shaders/sprite_tint.geshader");
}

std::string SampleMaterialPath() {
    return fs::JoinPath(paths::EngineRoot(), "assets/materials/gold_tint.gemat");
}

ShaderDefinition MakeValidShader() {
    ShaderDefinition def;
    def.name = "test";
    def.vertexSource =
        "#version 330 core\n"
        "layout(location = 0) in vec3 a_position;\n"
        "void main() { gl_Position = vec4(a_position, 1.0); }\n";
    def.fragmentSource =
        "#version 330 core\n"
        "out vec4 fragColor;\n"
        "uniform vec4 u_color;\n"
        "void main() { fragColor = u_color; }\n";
    ShaderParamDef param;
    param.name = "u_color";
    param.type = ShaderParamType::Vec4;
    param.defaultValue = nlohmann::json::array({1.0, 1.0, 1.0, 1.0});
    def.params.push_back(param);
    return def;
}

} // namespace

GE_TEST(shader, parse_validate_and_compile) {
    ShaderDefinition def;
    ErrorCode err = ErrorCode::Ok;
    GE_CHECK(ShaderDefinition::LoadFromFile(SampleShaderPath(), def, &err));
    GE_CHECK_EQ(ToInt(err), ToInt(ErrorCode::Ok));
    GE_CHECK_EQ(def.name, std::string("sprite_tint"));
    GE_CHECK_EQ(def.params.size(), static_cast<size_t>(2));
    GE_CHECK_NOT_NULL(def.FindParam("u_tint"));
    GE_CHECK(def.FindParam("u_tint")->type == ShaderParamType::Vec4);
    GE_CHECK(def.FindParam("u_intensity")->type == ShaderParamType::Float);
    std::vector<std::string> errors;
    GE_CHECK(def.Validate(&errors));
    GE_CHECK(errors.empty());

    // Headless compile: structural validation succeeds and no GL program is created.
    GLShaderProgram program;
    GE_CHECK_MSG(program.Compile(def, &errors), errors.empty() ? "" : errors[0].c_str());
    GE_CHECK_FALSE(program.CompiledOnGpu());
    GE_CHECK_EQ(program.Handle(), 0u);

    // ---- validation catches malformed GLSL and bad parameter metadata ----
    ShaderDefinition bad = MakeValidShader();
    GE_CHECK(bad.Validate(&errors));
    GE_CHECK(errors.empty());

    ShaderDefinition noVersion = bad;
    noVersion.vertexSource = "void main() { gl_Position = vec4(0.0); }";
    GE_CHECK_FALSE(noVersion.Validate(&errors));
    GE_CHECK(!errors.empty());

    ShaderDefinition unbalanced = bad;
    unbalanced.fragmentSource =
        "#version 330 core\nuniform vec4 u_color;\nvoid main() { fragColor = u_color; ";
    GE_CHECK_FALSE(unbalanced.Validate(&errors));

    ShaderDefinition missingUniform = bad;
    missingUniform.params[0].name = "u_missing";
    GE_CHECK_FALSE(missingUniform.Validate(&errors));
    bool foundUniformError = false;
    for (const auto& e : errors) {
        if (e.find("uniform") != std::string::npos) foundUniformError = true;
    }
    GE_CHECK(foundUniformError);

    ShaderDefinition badDefault = bad;
    badDefault.params[0].defaultValue = nlohmann::json::array({1.0, 2.0}); // vec4 needs 4 values
    GE_CHECK_FALSE(badDefault.Validate(&errors));

    GLShaderProgram badProgram;
    GE_CHECK_FALSE(badProgram.Compile(noVersion, &errors));
    GE_CHECK(!errors.empty());
    GE_CHECK_EQ(badProgram.Handle(), 0u);

    // ---- save / parse roundtrip ----
    const std::string text = ShaderDefinition::SaveToString(def);
    GE_CHECK(text.find("\"format_version\": 1") != std::string::npos);
    ShaderDefinition parsed;
    GE_CHECK(ShaderDefinition::ParseFromString(text, parsed, &err));
    GE_CHECK_EQ(parsed.name, std::string("sprite_tint"));
    GE_CHECK_EQ(parsed.params.size(), def.params.size());
    GE_CHECK(parsed.Validate());

    // ---- parse errors ----
    ShaderDefinition discard;
    GE_CHECK_FALSE(ShaderDefinition::ParseFromString("{ bad json", discard, &err));
    GE_CHECK_EQ(ToInt(err), ToInt(ErrorCode::ShaderParseFailed));
    GE_CHECK_FALSE(ShaderDefinition::ParseFromString(
        "{\"format_version\": 99, \"vertex\":\"x\", \"fragment\":\"y\"}", discard, &err));
    GE_CHECK_EQ(ToInt(err), ToInt(ErrorCode::ShaderParseFailed));
    GE_CHECK_FALSE(ShaderDefinition::LoadFromFile(
        fs::JoinPath(paths::BuildTmpDir(), "unit_shader/nope.geshader"), discard, &err));
    GE_CHECK_EQ(ToInt(err), ToInt(ErrorCode::ResourceNotFound));

    // ---- format_version migration chain (legacy v0 used vs/fs keys) ----
    ShaderDefinition legacy;
    const std::string legacyJson =
        "{\"format_version\":0,\"name\":\"legacy\","
        "\"vs\":\"#version 330 core\\nvoid main() { gl_Position = vec4(0.0); }\\n\","
        "\"fs\":\"#version 330 core\\nout vec4 c;\\nvoid main() { c = vec4(1.0); }\\n\"}";
    GE_CHECK_FALSE(ShaderDefinition::ParseFromString(legacyJson, legacy, &err));
    GE_CHECK_EQ(ToInt(err), ToInt(ErrorCode::ShaderParseFailed));
    ShaderDefinition::RegisterMigration(0, [](nlohmann::json& doc) {
        if (doc.contains("vs")) doc["vertex"] = doc["vs"];
        if (doc.contains("fs")) doc["fragment"] = doc["fs"];
        doc.erase("vs");
        doc.erase("fs");
        return true;
    });
    GE_CHECK(ShaderDefinition::ParseFromString(legacyJson, legacy, &err));
    GE_CHECK_EQ(ToInt(err), ToInt(ErrorCode::Ok));
    GE_CHECK_EQ(legacy.name, std::string("legacy"));
    GE_CHECK(legacy.Validate());
    ShaderDefinition::ClearMigrations();
}

GE_TEST(material, params_binding_library_reuse_and_migration) {
    ShaderDefinition shader;
    ErrorCode err = ErrorCode::Ok;
    GE_CHECK(ShaderDefinition::LoadFromFile(SampleShaderPath(), shader, &err));

    Material material;
    GE_CHECK(Material::LoadFromFile(SampleMaterialPath(), material, &err));
    GE_CHECK_EQ(ToInt(err), ToInt(ErrorCode::Ok));
    GE_CHECK_EQ(material.name, std::string("gold_tint"));
    GE_CHECK_EQ(material.shaderPath, std::string("assets/shaders/sprite_tint.geshader"));

    std::map<std::string, nlohmann::json> uniforms;
    std::vector<std::string> warnings;
    GE_CHECK(material.ResolveUniforms(shader, uniforms, &warnings));
    GE_CHECK(warnings.empty());
    GE_CHECK_EQ(uniforms.size(), static_cast<size_t>(2));
    GE_CHECK_NEAR(uniforms["u_tint"][0].get<double>(), 1.0, 1e-6);
    GE_CHECK_NEAR(uniforms["u_tint"][1].get<double>(), 0.85, 1e-6);
    GE_CHECK_NEAR(uniforms["u_intensity"].get<double>(), 1.1, 1e-6);

    // Material values override shader defaults; missing params use defaults; unknown params
    // warn and are ignored.
    Material custom;
    custom.name = "custom";
    custom.shaderPath = material.shaderPath;
    custom.SetParam("u_tint", nlohmann::json::array({0.5, 0.25, 0.75, 1.0}));
    custom.SetParam("u_extra", 3.0);
    GE_CHECK(custom.ResolveUniforms(shader, uniforms, &warnings));
    GE_CHECK_EQ(warnings.size(), static_cast<size_t>(1));
    GE_CHECK(warnings[0].find("u_extra") != std::string::npos);
    GE_CHECK_NEAR(uniforms["u_tint"][1].get<double>(), 0.25, 1e-6);
    GE_CHECK_NEAR(uniforms["u_intensity"].get<double>(), 1.0, 1e-6); // shader default

    // Invalid value types fall back to the shader default with a warning; integer numbers
    // coerce to float parameters.
    Material broken;
    broken.name = "broken";
    broken.shaderPath = material.shaderPath;
    broken.SetParam("u_tint", 42);
    broken.SetParam("u_intensity", 2);
    warnings.clear();
    GE_CHECK(broken.ResolveUniforms(shader, uniforms, &warnings));
    GE_CHECK_EQ(warnings.size(), static_cast<size_t>(1));
    GE_CHECK_NEAR(uniforms["u_tint"][0].get<double>(), 1.0, 1e-6);
    GE_CHECK_NEAR(uniforms["u_intensity"].get<double>(), 2.0, 1e-6);

    // Save / parse roundtrip.
    const std::string materialText = Material::SaveToString(material);
    GE_CHECK(materialText.find("\"format_version\": 1") != std::string::npos);
    Material reparsed;
    GE_CHECK(Material::ParseFromString(materialText, reparsed, &err));
    GE_CHECK_EQ(reparsed.name, std::string("gold_tint"));
    GE_CHECK_NOT_NULL(reparsed.FindParam("u_intensity"));

    // ApplyMaterial on a headless (structurally validated) program checks uniform binding.
    GLShaderProgram program;
    GE_CHECK(program.Compile(shader));
    warnings.clear();
    GE_CHECK(program.ApplyMaterial(material, shader, &warnings));
    GE_CHECK(warnings.empty());

    // ---- MaterialLibrary caches shared materials and shaders (reuse across nodes) ----
    MaterialLibrary& library = MaterialLibrary::Get();
    library.Clear();
    library.Initialize(paths::EngineRoot());
    auto m1 = library.LoadMaterial("assets/materials/gold_tint.gemat", &err);
    GE_CHECK_NOT_NULL(m1.get());
    GE_CHECK_EQ(ToInt(err), ToInt(ErrorCode::Ok));
    auto m2 = library.LoadMaterial("assets/materials/gold_tint.gemat", &err);
    GE_CHECK(m1 == m2); // same shared_ptr instance
    auto s1 = library.LoadShader(m1->shaderPath, &err);
    auto s2 = library.LoadShader("assets/shaders/sprite_tint.geshader", &err);
    GE_CHECK_NOT_NULL(s1.get());
    GE_CHECK(s1 == s2);
    GE_CHECK_EQ(library.CachedMaterialCount(), static_cast<size_t>(1));
    GE_CHECK_EQ(library.CachedShaderCount(), static_cast<size_t>(1));
    GE_CHECK(library.Reload("assets/materials/gold_tint.gemat"));
    GE_CHECK_EQ(library.CachedMaterialCount(), static_cast<size_t>(0));
    auto m3 = library.LoadMaterial("assets/materials/gold_tint.gemat", &err);
    GE_CHECK_NOT_NULL(m3.get());
    GE_CHECK(m3 != m1); // reloaded fresh instance
    library.Clear();
    GE_CHECK_EQ(library.CachedMaterialCount(), static_cast<size_t>(0));
    GE_CHECK_EQ(library.CachedShaderCount(), static_cast<size_t>(0));

    // ---- .gemat errors + format_version migration chain (v0 used shader_path) ----
    Material legacy;
    const std::string legacyText =
        "{\"format_version\":0,\"name\":\"legacy_mat\","
        "\"shader_path\":\"assets/shaders/sprite_tint.geshader\","
        "\"params\":{\"u_intensity\":0.5}}";
    GE_CHECK_FALSE(Material::ParseFromString(legacyText, legacy, &err));
    GE_CHECK_EQ(ToInt(err), ToInt(ErrorCode::MaterialParseFailed));
    Material::RegisterMigration(0, [](nlohmann::json& doc) {
        if (doc.contains("shader_path")) doc["shader"] = doc["shader_path"];
        doc.erase("shader_path");
        return true;
    });
    GE_CHECK(Material::ParseFromString(legacyText, legacy, &err));
    GE_CHECK_EQ(ToInt(err), ToInt(ErrorCode::Ok));
    GE_CHECK_EQ(legacy.shaderPath, std::string("assets/shaders/sprite_tint.geshader"));
    GE_CHECK_NOT_NULL(legacy.FindParam("u_intensity"));
    GE_CHECK_NEAR(legacy.FindParam("u_intensity")->get<double>(), 0.5, 1e-6);
    Material::ClearMigrations();
    GE_CHECK_FALSE(Material::ParseFromString("{bad", legacy, &err));
    GE_CHECK_EQ(ToInt(err), ToInt(ErrorCode::MaterialParseFailed));
    GE_CHECK_FALSE(Material::LoadFromFile(
        fs::JoinPath(paths::BuildTmpDir(), "unit_shader/missing.gemat"), legacy, &err));
    GE_CHECK_EQ(ToInt(err), ToInt(ErrorCode::MaterialParseFailed));
}
