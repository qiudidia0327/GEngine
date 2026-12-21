#include "GE_Test.h"

#include "core/CommandLine.h"
#include "core/Version.h"
#include "render/SceneRenderer.h"
#include "render/SpriteBatchRenderer.h"
#include "render/VulkanContext.h"
#include "render/VulkanRenderer.h"
#include "render/vulkan/SpirvShaders.h"

#include <cstdint>
#include <string>
#include <vector>

using namespace ge;

namespace {
AppOptions ParseArgs(const std::vector<std::string>& args) {
    std::vector<char*> argv;
    argv.reserve(args.size());
    for (const auto& s : args) argv.push_back(const_cast<char*>(s.c_str()));
    return ParseCommandLine(static_cast<int>(argv.size()), argv.data());
}

// SPIR-V 5-word header: [0] magic, [1] version, [2] generator, [3] id bound, [4] schema.
// generator magic: generator id 8 (glslang) << 16 | version 11 → 0x0008000B.
constexpr uint32_t kGlslangGenerator = 0x0008000Bu;
bool IsValidSpirv(const unsigned int* words, unsigned int wordCount) {
    if (words == nullptr || wordCount < 5) return false;
    if (words[0] != 0x07230203u) return false; // SPIR-V magic
    if (words[2] != kGlslangGenerator) return false;
    if (words[3] == 0u) return false; // bound must be non-zero
    if (words[4] != 0u) return false; // instruction schema must be 0
    return true;
}
} // namespace

GE_TEST(vulkan, renderer_cli_selection) {
    // Default: auto (prefer Vulkan, fall back to OpenGL).
    const AppOptions def = ParseArgs({"GEEditor.exe"});
    GE_CHECK_EQ(def.renderer, std::string("auto"));

    GE_CHECK_EQ(ParseArgs({"GEEditor.exe", "--renderer", "vulkan"}).renderer, std::string("vulkan"));
    GE_CHECK_EQ(ParseArgs({"GEEditor.exe", "--renderer", "opengl"}).renderer, std::string("opengl"));
    GE_CHECK_EQ(ParseArgs({"GEEditor.exe", "--renderer", "auto"}).renderer, std::string("auto"));
    // Aliases + case-insensitivity.
    GE_CHECK_EQ(ParseArgs({"GEEditor.exe", "--renderer", "vk"}).renderer, std::string("vulkan"));
    GE_CHECK_EQ(ParseArgs({"GEEditor.exe", "--renderer", "GL"}).renderer, std::string("opengl"));
    GE_CHECK_EQ(ParseArgs({"GEEditor.exe", "--renderer", "OpenGL"}).renderer, std::string("opengl"));
    GE_CHECK_EQ(ParseArgs({"GEEditor.exe", "--renderer", "VULKAN"}).renderer, std::string("vulkan"));
    // Invalid values are ignored (keep whatever was selected before).
    GE_CHECK_EQ(ParseArgs({"GEEditor.exe", "--renderer", "metal"}).renderer, std::string("auto"));
    GE_CHECK_EQ(ParseArgs({"GEEditor.exe", "--renderer", "vulkan", "--renderer", "d3d12"}).renderer,
                std::string("vulkan"));
    // Missing value does not crash / change the default.
    GE_CHECK_EQ(ParseArgs({"GEEditor.exe", "--renderer"}).renderer, std::string("auto"));

    // Help text documents the option.
    const std::string usage = UsageText();
    GE_CHECK(usage.find("--renderer") != std::string::npos);
    GE_CHECK(usage.find("vulkan") != std::string::npos);
}

GE_TEST(vulkan, spirv_shader_blobs_are_valid) {
    using namespace ge::vkshader;
    // Every embedded shader is a SPIR-V module with the expected word count (1.0 magic, glslang id 8).
    GE_CHECK(IsValidSpirv(kLitVertSpv, kLitVertSpvWords));
    GE_CHECK(IsValidSpirv(kLitFragSpv, kLitFragSpvWords));
    GE_CHECK(IsValidSpirv(kDepthVertSpv, kDepthVertSpvWords));
    GE_CHECK(IsValidSpirv(kDepthFragSpv, kDepthFragSpvWords));
    GE_CHECK(IsValidSpirv(kLineVertSpv, kLineVertSpvWords));
    GE_CHECK(IsValidSpirv(kLineFragSpv, kLineFragSpvWords));
    GE_CHECK(IsValidSpirv(kSpriteVertSpv, kSpriteVertSpvWords));
    GE_CHECK(IsValidSpirv(kSpriteFragSpv, kSpriteFragSpvWords));
    GE_CHECK(IsValidSpirv(kSkyVertSpv, kSkyVertSpvWords));
    GE_CHECK(IsValidSpirv(kSkyFragSpv, kSkyFragSpvWords));
    GE_CHECK_GT(kSkyVertSpvWords, 20u);
    GE_CHECK_GT(kSkyFragSpvWords, 60u);
    GE_CHECK_EQ(sizeof(kLitVertSpv) / sizeof(unsigned int), static_cast<size_t>(kLitVertSpvWords));
    GE_CHECK_EQ(sizeof(kLitFragSpv) / sizeof(unsigned int), static_cast<size_t>(kLitFragSpvWords));
    GE_CHECK_EQ(sizeof(kSpriteVertSpv) / sizeof(unsigned int), static_cast<size_t>(kSpriteVertSpvWords));
    GE_CHECK_EQ(sizeof(kSpriteFragSpv) / sizeof(unsigned int), static_cast<size_t>(kSpriteFragSpvWords));
    GE_CHECK_GT(kLitVertSpvWords, 100u);
    GE_CHECK_GT(kLitFragSpvWords, 100u);
    GE_CHECK_GT(kSpriteVertSpvWords, 100u);
    GE_CHECK_GT(kSpriteFragSpvWords, 100u);
    GE_CHECK_GT(kDepthVertSpvWords, 100u);
    GE_CHECK_GT(kLineVertSpvWords, 100u);
    // Version 1.0 SPIR-V header: word[1] = 0x00010000.
    GE_CHECK_EQ(kLitVertSpv[1], 0x00010000u);
    // Every module has non-zero bytecode beyond the 5-word header.
    GE_CHECK_GT(kDepthFragSpvWords, 5u);
}

GE_TEST(vulkan, context_stubs_are_inert_in_headless) {
    VulkanContext& ctx = VulkanContext::Get();
    // Never initialized in headless runs: every entry point must be a safe no-op / failure.
    GE_CHECK_FALSE(ctx.IsActive());
    GE_CHECK_FALSE(ctx.IsInFrame());
    GE_CHECK_FALSE(ctx.IsInMainPass());
    GE_CHECK(ctx.BackendName() != nullptr);
    const float clear[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    GE_CHECK_FALSE(ctx.BeginFrame(clear, 640, 360));
    GE_CHECK_FALSE(ctx.BeginMainPass());
    ctx.EndMainPass();
    GE_CHECK_FALSE(ctx.EndFrame());
    ctx.SetVsync(true);
    GE_CHECK_EQ(ctx.RegisterTexture(nullptr, nullptr, 7), 0ULL);
    ctx.UnregisterTexture(0);
    ctx.SetTextureHooks(nullptr, nullptr);
    GE_CHECK_EQ(ctx.Width(), 0);
    GE_CHECK_EQ(ctx.Height(), 0);

    // VulkanRenderer / SceneRenderer / SpriteBatchRenderer stay inert without a context.
    VulkanRenderer vr;
    GE_CHECK_EQ(std::string(vr.Name()), std::string("Vulkan"));
    GE_CHECK_FALSE(vr.IsNull());
    vr.SetClearColor(0.1f, 0.2f, 0.3f, 1.0f);
    vr.BeginFrame(640, 360);
    vr.Clear();
    vr.EndFrame();
    vr.Shutdown();

    SceneRenderer sceneRenderer;
    GE_CHECK_FALSE(sceneRenderer.UsingVulkan());
    GE_CHECK_FALSE(sceneRenderer.Initialize());
    GE_CHECK_FALSE(sceneRenderer.IsInitialized());
    sceneRenderer.Shutdown();

    SpriteBatchRenderer spriteRenderer;
    GE_CHECK_FALSE(spriteRenderer.Initialize());
    GE_CHECK_FALSE(spriteRenderer.IsInitialized());
    spriteRenderer.Shutdown();
    GE_CHECK(spriteRenderer.LastDrawCalls() >= 0);

    // Version bumped for the Vulkan backend milestone.
    GE_CHECK_EQ(std::string(kEngineVersion), std::string("4.1.0"));
}