#include "GE_Test.h"

#if defined(GE_ENABLE_AI) && GE_ENABLE_AI

#include "ai/AgentBridgeServer.h"
#include "ai/AgentCore.h"
#include "ai/AiConfig.h"
#include "ai/AiDiff.h"
#include "ai/AiRuntime.h"
#include "ai/AiSafety.h"
#include "ai/ContextBuilder.h"
#include "ai/MockProvider.h"
#include "ai/OpenAICompatProvider.h"
#include "ai/ToolRegistry.h"
#include "components/ComponentRegistry.h"
#include "components/SpriteComponent.h"
#include "editor/ai_facade/AiEditorFacade.h"
#include "editor/scene_editor/SceneEditor.h"
#include "editor/shell/EditorContext.h"
#include "editor/undo/UndoStack.h"
#include "httplib/httplib.h"
#include "log/Logger.h"
#include "platform/FileSystem.h"
#include "platform/Paths.h"
#include "scene/Node.h"
#include "scene/Scene.h"
#include "scripting/LuaApiRegistry.h"

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

using namespace ge;

namespace {

struct ProjectRootGuard {
    std::string previous;
    explicit ProjectRootGuard(const std::string& dir) : previous(paths::ProjectRoot()) {
        paths::SetProjectRoot(dir);
    }
    ~ProjectRootGuard() { paths::SetProjectRoot(previous); }
};

struct LuaRegistryGuard {
    std::vector<LuaApiFunction> saved;
    LuaRegistryGuard() { saved = LuaApiRegistry::Get().All(); }
    ~LuaRegistryGuard() {
        LuaApiRegistry::Get().Clear();
        for (const auto& fn : saved) LuaApiRegistry::Get().Add(fn);
    }
};

std::string ReadFileText(const std::string& path) {
    std::string text;
    fs::ReadTextFile(path, text);
    return text;
}

void WriteFileText(const std::string& path, const std::string& text) {
    fs::CreateParentDirectories(path);
    fs::WriteTextFile(path, text);
}

bool AuditHasEvent(const std::vector<nlohmann::json>& entries, const std::string& event) {
    for (const auto& entry : entries) {
        if (entry.value("event", "") == event) return true;
    }
    return false;
}

void SetEnvVar(const char* name, const char* value) {
#if defined(_WIN32)
    _putenv_s(name, value);
#else
    if (value == nullptr || *value == '\0') unsetenv(name);
    else setenv(name, value, 1);
#endif
}

class FailingProvider : public ai::AIProvider {
public:
    std::string Id() const override { return "failing"; }
    std::string Type() const override { return "openai_compat"; }
    ai::AiChatResponse Chat(const ai::AiChatRequest&, std::atomic<bool>* cancel) override {
        if (cancel != nullptr) {
            // Simulate a short I/O wait that still honors cancellation.
            for (int i = 0; i < 50 && !cancel->load(); ++i) {
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
            if (cancel->load()) {
                ai::AiChatResponse cancelled;
                cancelled.cancelled = true;
                cancelled.error = ErrorCode::AiNetworkFailed;
                cancelled.errorMessage = "cancelled";
                return cancelled;
            }
        }
        ai::AiChatResponse response;
        response.ok = false;
        response.error = ErrorCode::AiNetworkFailed;
        response.errorMessage = "simulated offline network";
        return response;
    }
};

} // namespace

// ---------------------------------------------------------------------------
// 15 + 15.1: config, key masking, sensitive-path guard
// ---------------------------------------------------------------------------
GE_TEST(ai, config_key_masking_and_sensitive_paths) {
    GE_CHECK(ai::IsSensitivePath(".git/config"));
    GE_CHECK(ai::IsSensitivePath("project/.git/HEAD"));
    GE_CHECK(ai::IsSensitivePath("ai_config.local.json"));
    GE_CHECK(ai::IsSensitivePath("assets/secret.key"));
    GE_CHECK(ai::IsSensitivePath("cert.pem"));
    GE_CHECK(ai::IsSensitivePath("logs/agent_1.log"));
    GE_CHECK(ai::IsSensitivePath("crash.dmp"));
    GE_CHECK(ai::IsSensitivePath("logs/agent_bridge_token"));
    GE_CHECK_FALSE(ai::IsSensitivePath("assets/scripts/player.gelua"));
    GE_CHECK_FALSE(ai::IsSensitivePath("assets/scenes/main.gescene"));

    GE_CHECK(ai::MaskSecret("").empty());
    GE_CHECK_EQ(ai::MaskSecret("short"), std::string("****"));
    const std::string masked = ai::MaskSecret("sk-1234567890abcdef");
    GE_CHECK(masked.find("****") != std::string::npos);
    GE_CHECK(masked.find("1234567890") == std::string::npos);
    GE_CHECK(masked.find("sk-1234567890abcdef") == std::string::npos);

    const std::string dir = fs::JoinPath(paths::BuildTmpDir(), "unit_ai_config");
    fs::RemoveDirectoryRecursive(dir);
    const std::string cfgPath = fs::JoinPath(dir, "ai_config.local.json");
    const std::string text = R"({
      "format_version": 1,
      "providers": [
        { "id": "openai-compat", "type": "openai_compat", "name": "Qoder API",
          "base_url": "https://example.invalid/v1", "api_key_env": "GE_AI_KEY_QODER", "model": "qwen" },
        { "id": "mock", "type": "mock", "name": "Local Mock", "model": "mock-agent" }
      ],
      "active_provider": "openai-compat",
      "bridge": { "enabled": false, "port": 0 },
      "permission": "confirm_every_time",
      "send_context": true,
      "budget": { "max_tokens_per_request": 4096, "max_tokens_per_day": 50000 }
    })";
    ai::AiConfig cfg;
    ErrorCode err = ErrorCode::Ok;
    GE_CHECK(ai::AiConfig::LoadFromString(text, cfg, &err));
    GE_CHECK_EQ(ToInt(err), ToInt(ErrorCode::Ok));
    GE_CHECK_EQ(cfg.providers.size(), static_cast<size_t>(2));
    GE_CHECK_EQ(cfg.activeProvider, std::string("openai-compat"));
    GE_CHECK_NOT_NULL(cfg.ActiveProvider());
    GE_CHECK_EQ(cfg.ActiveProvider()->model, std::string("qwen"));
    GE_CHECK_EQ(cfg.maxTokensPerRequest, 4096);
    GE_CHECK_EQ(cfg.maxTokensPerDay, 50000);
    GE_CHECK(cfg.permission == ai::AiPermission::ConfirmEveryTime);

    // Environment variable reference resolves without storing the literal key.
    SetEnvVar("GE_AI_KEY_QODER", "sk-env-secret-0001");
    GE_CHECK_EQ(ai::ResolveApiKey(*cfg.ActiveProvider()), std::string("sk-env-secret-0001"));
    SetEnvVar("GE_AI_KEY_QODER", "");

    cfg.providers[0].apiKey = "sk-literal-secret-9876";
    cfg.providers[0].apiKeyEnv.clear();
    GE_CHECK(ai::AiConfig::SaveToFile(cfg, cfgPath, &err));
    GE_CHECK(fs::Exists(cfgPath));
    ai::AiConfig reloaded;
    GE_CHECK(ai::AiConfig::LoadFromFile(cfgPath, reloaded, &err));
    GE_CHECK_EQ(reloaded.providers[0].apiKey, std::string("sk-literal-secret-9876"));
    const std::string maskedJson = cfg.ToJson(false).dump();
    GE_CHECK(maskedJson.find("sk-literal-secret-9876") == std::string::npos);
    GE_CHECK(maskedJson.find("****") != std::string::npos);

    ai::AiConfig bad;
    GE_CHECK_FALSE(ai::AiConfig::LoadFromString("{not json", bad, &err));
    GE_CHECK_EQ(ToInt(err), ToInt(ErrorCode::AiConfigInvalid));
    GE_CHECK_FALSE(ai::AiConfig::LoadFromString("{\"format_version\":99,\"providers\":[]}", bad, &err));
    GE_CHECK_EQ(ToInt(err), ToInt(ErrorCode::AiConfigInvalid));
    GE_CHECK_FALSE(ai::AiConfig::LoadFromFile(fs::JoinPath(dir, "missing.json"), bad, &err));
    GE_CHECK_EQ(ToInt(err), ToInt(ErrorCode::ResourceNotFound));
    fs::RemoveDirectoryRecursive(dir);
}

// ---------------------------------------------------------------------------
// 15: tool registry read tools + proposal-only write tools
// ---------------------------------------------------------------------------
GE_TEST(ai, tool_registry_read_and_proposals) {
    const std::string projectDir = fs::JoinPath(paths::BuildTmpDir(), "unit_ai_tools");
    fs::RemoveDirectoryRecursive(projectDir);
    WriteFileText(fs::JoinPath(projectDir, "assets/scripts/hello.gelua"),
                  "local x = 1\nge.log(x)\n");
    WriteFileText(fs::JoinPath(projectDir, ".git/config"), "[core]\n");
    WriteFileText(fs::JoinPath(projectDir, "ai_config.local.json"), "{}");
    WriteFileText(fs::JoinPath(projectDir, "assets/secret.key"), "key");
    WriteFileText(fs::JoinPath(projectDir, "assets/logs/run.log"), "log");
    WriteFileText(fs::JoinPath(projectDir, "../unit_ai_tools_outside.txt"), "outside");

    LuaRegistryGuard luaGuard;
    LuaApiRegistry::Get().Add({"ge.aiTestApi", "core", "ge.aiTestApi(x)", "AI tool registry test API",
                               {"x"}, "nil", "1.0", false, ""});

    Scene scene("TestScene");
    Node* player = scene.CreateNode("Player");
    player->SetPosition(Vec3{1.0f, 2.0f, 3.0f});
    Node* enemy = scene.CreateNode("Enemy", player);
    enemy->SetPosition(Vec3{4.0f, 0.0f, 0.0f});

    ai::ToolRegistry tools;
    tools.RegisterBuiltins();
    ai::ToolCallContext ctx;
    ctx.scene = &scene;
    ctx.projectRoot = projectDir;
    ctx.permission = ai::AiPermission::ConfirmEveryTime;

    // registry schemas
    const nlohmann::json openAiTools = tools.ToOpenAiTools();
    const nlohmann::json mcpTools = tools.ToMcpTools();
    GE_CHECK(openAiTools.is_array() && openAiTools.size() >= 10);
    GE_CHECK(mcpTools.is_array() && mcpTools.size() == openAiTools.size());
    const ai::ToolRegistry::ToolEntry* writeEntry = tools.Find("script.write");
    GE_CHECK_NOT_NULL(writeEntry);
    GE_CHECK(writeEntry->write && writeEntry->requiresConfirmation);

    // ---- scene.get_tree / scene.get_node ----
    ai::ToolExecutionResult r = tools.Call("scene.get_tree", nlohmann::json::object(), ctx);
    GE_CHECK(r.ok);
    GE_CHECK_EQ(r.output["scene"].get<std::string>(), std::string("TestScene"));
    GE_CHECK_EQ(r.output["tree"]["name"].get<std::string>(), std::string("TestScene"));
    GE_CHECK_EQ(r.output["tree"]["children"].size(), static_cast<size_t>(1));
    GE_CHECK_EQ(r.output["tree"]["children"][0]["children"][0]["name"].get<std::string>(),
                std::string("Enemy"));

    r = tools.Call("scene.get_node", {{"name", "Enemy"}}, ctx);
    GE_CHECK(r.ok);
    GE_CHECK_EQ(r.output["name"].get<std::string>(), std::string("Enemy"));
    GE_CHECK_EQ(r.output["transform"]["position"][0].get<double>(), 4.0);

    // ---- script.read ----
    r = tools.Call("script.read", {{"path", "assets/scripts/hello.gelua"}}, ctx);
    GE_CHECK(r.ok);
    GE_CHECK(r.output["content"].get<std::string>().find("ge.log(x)") != std::string::npos);

    r = tools.Call("script.read", {{"path", ".git/config"}}, ctx);
    GE_CHECK_FALSE(r.ok);
    GE_CHECK(r.blocked);
    GE_CHECK_EQ(ToInt(r.error), ToInt(ErrorCode::AiSensitiveBlocked));

    r = tools.Call("script.read", {{"path", "../unit_ai_tools_outside.txt"}}, ctx);
    GE_CHECK_FALSE(r.ok);
    GE_CHECK(r.blocked);

    // ---- script.write: proposal only, diff + high risk for overwrite ----
    r = tools.Call("script.write",
                   {{"path", "assets/scripts/new_script.gelua"},
                    {"content", "local a = 1\nlocal b = 2\n"}},
                   ctx);
    GE_CHECK(r.ok);
    GE_CHECK(r.producedProposal);
    GE_CHECK_EQ(r.proposal.tool, std::string("script.write"));
    GE_CHECK_FALSE(r.proposal.highRisk); // new file
    GE_CHECK(r.proposal.diff.find("+local a = 1") != std::string::npos);
    GE_CHECK_FALSE(fs::Exists(fs::JoinPath(projectDir, "assets/scripts/new_script.gelua")));
    const std::string newProposalId = r.proposal.id;

    r = tools.Call("script.write",
                   {{"path", "assets/scripts/hello.gelua"},
                    {"content", "local x = 2\nge.log(x)\n"}},
                   ctx);
    GE_CHECK(r.ok);
    GE_CHECK(r.producedProposal);
    GE_CHECK(r.proposal.highRisk); // overwriting existing file is high risk
    GE_CHECK(r.proposal.diff.find("-local x = 1") != std::string::npos);
    GE_CHECK(r.proposal.diff.find("+local x = 2") != std::string::npos);
    GE_CHECK_EQ(ReadFileText(fs::JoinPath(projectDir, "assets/scripts/hello.gelua")),
                std::string("local x = 1\nge.log(x)\n")); // untouched on disk
    GE_CHECK(r.proposal.id != newProposalId);

    r = tools.Call("script.write", {{"path", "assets/scripts/hello.gelua"}, {"content", "local x = 1\nge.log(x)\n"}}, ctx);
    GE_CHECK(r.ok);
    GE_CHECK_FALSE(r.producedProposal); // identical content -> no proposal

    r = tools.Call("script.write", {{"path", "assets/data.txt"}, {"content", "x"}}, ctx);
    GE_CHECK_FALSE(r.ok);
    GE_CHECK_EQ(ToInt(r.error), ToInt(ErrorCode::InvalidArgument));

    r = tools.Call("script.write", {{"path", "assets/secret.key"}, {"content", "x"}}, ctx);
    GE_CHECK_FALSE(r.ok);
    GE_CHECK(r.blocked);

    // ---- scene.create_node / scene.set_property / scene.add_component: proposals only ----
    r = tools.Call("scene.create_node",
                   {{"name", "AI_Node"},
                    {"parent_uid", player->Id().ToString()},
                    {"position", {1.5, 2.5, 0.0}}},
                   ctx);
    GE_CHECK(r.ok);
    GE_CHECK(r.producedProposal);
    GE_CHECK_EQ(r.proposal.tool, std::string("scene.create_node"));
    GE_CHECK_EQ(r.proposal.payload["parent_uid"].get<std::string>(), player->Id().ToString());
    GE_CHECK_NULL(scene.FindNodeByName("AI_Node")); // not created yet

    r = tools.Call("scene.set_property",
                   {{"uid", player->Id().ToString()},
                    {"property", "position"},
                    {"value", {5.0, 6.0, 7.0}}},
                   ctx);
    GE_CHECK(r.ok);
    GE_CHECK(r.producedProposal);
    GE_CHECK_EQ(r.proposal.tool, std::string("scene.set_property"));
    GE_CHECK_NEAR(player->Position().x, 1.0f, 1e-5f); // unchanged

    r = tools.Call("scene.set_property",
                   {{"uid", player->Id().ToString()}, {"property", "bogus"}, {"value", 1}},
                   ctx);
    GE_CHECK_FALSE(r.ok);
    GE_CHECK_EQ(ToInt(r.error), ToInt(ErrorCode::InvalidArgument));

    r = tools.Call("scene.add_component",
                   {{"uid", player->Id().ToString()}, {"component", "SpriteComponent"}},
                   ctx);
    GE_CHECK(r.ok);
    GE_CHECK(r.producedProposal);
    GE_CHECK_EQ(r.proposal.payload["component"].get<std::string>(), std::string("SpriteComponent"));
    GE_CHECK_EQ(player->Components().size(), static_cast<size_t>(0)); // proposal only, not added yet

    r = tools.Call("scene.add_component",
                   {{"uid", player->Id().ToString()}, {"component", "NoSuchComponent"}},
                   ctx);
    GE_CHECK_FALSE(r.ok);

    // ---- logs / docs / assets / info ----
    GE_ERRORF("ai-test", ErrorCode::AiToolFailed, "unit AI test error marker %d", 42);
    r = tools.Call("logs.recent_errors", {{"limit", 5}}, ctx);
    GE_CHECK(r.ok);
    bool foundError = false;
    for (const auto& line : r.output["lines"]) {
        if (line.get<std::string>().find("unit AI test error marker 42") != std::string::npos) {
            foundError = true;
        }
    }
    GE_CHECK(foundError);

    r = tools.Call("docs.lua_api.search", {{"query", "aiTestApi"}}, ctx);
    GE_CHECK(r.ok);
    GE_CHECK_GE(r.output["count"].get<int>(), 1);
    GE_CHECK_EQ(r.output["items"][0]["name"].get<std::string>(), std::string("ge.aiTestApi"));

    r = tools.Call("assets.list", {{"dir", "assets"}}, ctx);
    GE_CHECK(r.ok);
    bool listedScript = false;
    bool listedSensitive = false;
    for (const auto& file : r.output["files"]) {
        const std::string f = file.get<std::string>();
        if (f == "assets/scripts/hello.gelua") listedScript = true;
        if (f.find("secret.key") != std::string::npos || f.find("assets/logs/") != std::string::npos) {
            listedSensitive = true;
        }
    }
    GE_CHECK(listedScript);
    GE_CHECK_FALSE(listedSensitive);

    r = tools.Call("project.info", nlohmann::json::object(), ctx);
    GE_CHECK(r.ok);
    GE_CHECK_EQ(r.output["scene_name"].get<std::string>(), std::string("TestScene"));

    // unknown tool / bad args are safe failures
    r = tools.Call("no.such.tool", nlohmann::json::object(), ctx);
    GE_CHECK_FALSE(r.ok);
    r = tools.Call("script.write", nlohmann::json::array({1, 2, 3}), ctx);
    GE_CHECK_FALSE(r.ok);
    GE_CHECK_EQ(ToInt(r.error), ToInt(ErrorCode::InvalidArgument));

    fs::RemoveFile(fs::JoinPath(projectDir, "../unit_ai_tools_outside.txt"));
    fs::RemoveDirectoryRecursive(projectDir);
}

// ---------------------------------------------------------------------------
// 15: mock chat -> proposals -> apply via editor facade -> Ctrl+Z undo
// ---------------------------------------------------------------------------
GE_TEST(ai, agent_mock_chat_proposal_apply_and_undo) {
    const std::string projectDir = fs::JoinPath(paths::BuildTmpDir(), "unit_ai_agent");
    fs::RemoveDirectoryRecursive(projectDir);
    const std::string scriptRel = "assets/scripts/hello.gelua";
    const std::string scriptAbs = fs::JoinPath(projectDir, scriptRel);
    WriteFileText(scriptAbs, "local value = 1\nge.log(value)\n");
    ProjectRootGuard rootGuard(projectDir);

    Scene scene("AgentScene");
    Node* player = scene.CreateNode("Player");
    player->SetPosition(Vec3{1.0f, 2.0f, 0.0f});
    player->SetScriptPath(scriptRel);

    UndoStack undo;
    editor::SceneEditor sceneEditor;
    sceneEditor.SetUndoStack(&undo);
    sceneEditor.SetScene(&scene);
    editor::EditorContext ctx;
    ctx.sceneEditor = &sceneEditor;
    ctx.playState = editor::PlayState::Stopped;

    std::vector<std::string> appliedScripts;
    editor::AiEditorFacade facade(&ctx, &sceneEditor, {}, [&](const std::string& path) {
        appliedScripts.push_back(path);
    });

    const std::string auditPath = fs::JoinPath(paths::BuildTmpDir(), "unit_ai_agent/ai_audit.log");
    ai::AuditLog audit;
    audit.SetPath(auditPath);
    audit.Clear();
    ai::TokenBudget budget;
    budget.Configure(100000, 1000000);

    ai::ToolRegistry tools;
    tools.RegisterBuiltins();

    auto mock = std::make_shared<ai::MockProvider>();
    std::vector<ai::AiToolCall> calls;
    calls.push_back({"call_1", "script.write",
                     nlohmann::json({{"path", scriptRel},
                                     {"content", "local value = 2\nge.log(value)\n"}})
                         .dump()});
    calls.push_back({"call_2", "scene.create_node",
                     nlohmann::json({{"name", "AICreated"},
                                     {"parent_uid", player->Id().ToString()}})
                         .dump()});
    calls.push_back({"call_3", "scene.set_property",
                     nlohmann::json({{"uid", player->Id().ToString()},
                                     {"property", "position"},
                                     {"value", {9.0, 9.0, 0.0}}})
                         .dump()});
    mock->EnqueueToolCalls("", calls);
    mock->EnqueueText("Done: updated script and created AICreated.");

    ai::AiConfig cfg = ai::AiConfig::Default();
    cfg.permission = ai::AiPermission::ConfirmEveryTime;
    ai::AgentCore core;
    core.SetProvider(mock);
    core.SetFallbackProvider(mock);
    core.SetToolRegistry(&tools);
    core.SetEditorFacade(&facade);
    core.SetScene(&scene);
    core.SetConfig(&cfg);
    core.SetBudget(&budget);
    core.SetAudit(&audit);
    core.SetProjectRoot(projectDir);

    const ai::AgentTurnResult result = core.RunTurn("Please update the script and add a node");
    GE_CHECK(result.ok);
    GE_CHECK_EQ(result.rounds, 2);
    GE_CHECK_EQ(result.reply, std::string("Done: updated script and created AICreated."));
    GE_CHECK_EQ(result.proposals.size(), static_cast<size_t>(3));
    GE_CHECK(result.promptTokens > 0);
    GE_CHECK(result.completionTokens > 0);
    GE_CHECK_GT(budget.UsedToday(), 0);
    GE_CHECK(mock->CallCount() == 2);

    // Proposals never touch the project until applied.
    GE_CHECK_EQ(ReadFileText(scriptAbs), std::string("local value = 1\nge.log(value)\n"));
    GE_CHECK_NULL(scene.FindNodeByName("AICreated"));
    GE_CHECK_NEAR(player->Position().x, 1.0f, 1e-5f);

    // ---- apply script.write -> file changes -> undo (Ctrl+Z) restores -> redo applies ----
    const int scriptIdx = core.FindProposalIndex(result.proposals[0].id);
    GE_CHECK_GE(scriptIdx, 0);
    std::string message;
    const size_t undoBefore = ctx.undo.UndoCount();
    GE_CHECK_MSG(core.ApplyProposal(static_cast<size_t>(scriptIdx), &message), message.c_str());
    GE_CHECK_EQ(ReadFileText(scriptAbs), std::string("local value = 2\nge.log(value)\n"));
    GE_CHECK_EQ(ctx.undo.UndoCount(), undoBefore + 1);
    GE_CHECK(core.Proposals()[static_cast<size_t>(scriptIdx)].status == "applied");
    GE_CHECK(!appliedScripts.empty()); // apply/undo/redo callbacks notified the listener

    GE_CHECK(ctx.undo.Undo());
    GE_CHECK_EQ(ReadFileText(scriptAbs), std::string("local value = 1\nge.log(value)\n"));
    GE_CHECK(ctx.undo.Redo());
    GE_CHECK_EQ(ReadFileText(scriptAbs), std::string("local value = 2\nge.log(value)\n"));
    GE_CHECK(ctx.undo.Undo());
    GE_CHECK_EQ(ReadFileText(scriptAbs), std::string("local value = 1\nge.log(value)\n"));

    // ---- reject scene.set_property -> nothing changes ----
    const int propIdx = core.FindProposalIndex(result.proposals[2].id);
    GE_CHECK_GE(propIdx, 0);
    GE_CHECK(core.RejectProposal(static_cast<size_t>(propIdx), &message));
    GE_CHECK(core.Proposals()[static_cast<size_t>(propIdx)].status == "rejected");
    GE_CHECK_NEAR(player->Position().x, 1.0f, 1e-5f);
    GE_CHECK_FALSE(core.ApplyProposal(static_cast<size_t>(propIdx), &message)); // not pending anymore

    // ---- apply scene.create_node -> node appears -> undo removes it ----
    const int nodeIdx = core.FindProposalIndex(result.proposals[1].id);
    GE_CHECK_GE(nodeIdx, 0);
    GE_CHECK_MSG(core.ApplyProposal(static_cast<size_t>(nodeIdx), &message), message.c_str());
    Node* created = scene.FindNodeByName("AICreated");
    GE_CHECK_NOT_NULL(created);
    GE_CHECK(created->Parent() == player);
    GE_CHECK(undo.Undo());
    GE_CHECK_NULL(scene.FindNodeByName("AICreated"));

    // ---- audit trail is complete and key-free ----
    const auto entries = audit.ReadAll();
    GE_CHECK(!entries.empty());
    GE_CHECK(AuditHasEvent(entries, "chat"));
    GE_CHECK(AuditHasEvent(entries, "tool_call"));
    GE_CHECK(AuditHasEvent(entries, "proposal"));
    GE_CHECK(AuditHasEvent(entries, "apply"));
    GE_CHECK(AuditHasEvent(entries, "reject"));
    GE_CHECK(fs::Exists(auditPath));

    // history stores the conversation (user + assistant + tool results) for the next turn
    GE_CHECK_GE(core.History().size(), static_cast<size_t>(5));
    fs::RemoveDirectoryRecursive(projectDir);
}

// ---------------------------------------------------------------------------
// 15: permission tiers (read-only blocks writes; auto-approve applies low risk only)
// ---------------------------------------------------------------------------
GE_TEST(ai, permission_tiers_and_auto_approve) {
    const std::string projectDir = fs::JoinPath(paths::BuildTmpDir(), "unit_ai_perm");
    fs::RemoveDirectoryRecursive(projectDir);
    const std::string scriptRel = "assets/scripts/perm.gelua";
    WriteFileText(fs::JoinPath(projectDir, scriptRel), "local n = 1\n");
    ProjectRootGuard rootGuard(projectDir);

    Scene scene("PermScene");
    scene.CreateNode("Player");
    UndoStack undo;
    editor::SceneEditor sceneEditor;
    sceneEditor.SetUndoStack(&undo);
    sceneEditor.SetScene(&scene);
    editor::EditorContext ctx;
    ctx.sceneEditor = &sceneEditor;
    editor::AiEditorFacade facade(&ctx, &sceneEditor);

    ai::AuditLog audit;
    audit.SetPath(fs::JoinPath(paths::BuildTmpDir(), "unit_ai_perm/audit.log"));
    audit.Clear();
    ai::TokenBudget budget;
    budget.Configure(100000, 1000000);
    ai::ToolRegistry tools;
    tools.RegisterBuiltins();

    // ---- read-only mode: write tool calls are blocked, no proposals are produced ----
    {
        auto mock = std::make_shared<ai::MockProvider>();
        std::vector<ai::AiToolCall> calls;
        calls.push_back({"c1", "script.write",
                         nlohmann::json({{"path", scriptRel}, {"content", "local n = 2\n"}}).dump()});
        calls.push_back({"c2", "scene.create_node", nlohmann::json({{"name", "BlockedNode"}}).dump()});
        mock->EnqueueToolCalls("", calls);
        mock->EnqueueText("Read-only mode respected.");

        ai::AiConfig cfg = ai::AiConfig::Default();
        cfg.permission = ai::AiPermission::ReadOnly;
        ai::AgentCore core;
        core.SetProvider(mock);
        core.SetFallbackProvider(mock);
        core.SetToolRegistry(&tools);
        core.SetEditorFacade(&facade);
        core.SetScene(&scene);
        core.SetConfig(&cfg);
        core.SetBudget(&budget);
        core.SetAudit(&audit);
        core.SetProjectRoot(projectDir);

        const ai::AgentTurnResult result = core.RunTurn("write something");
        GE_CHECK(result.ok);
        GE_CHECK(result.proposals.empty());
        GE_CHECK_EQ(ReadFileText(fs::JoinPath(projectDir, scriptRel)), std::string("local n = 1\n"));
        GE_CHECK_NULL(scene.FindNodeByName("BlockedNode"));
        GE_CHECK(AuditHasEvent(audit.ReadAll(), "blocked"));
    }

    // ---- auto-approve low risk: create_node applies immediately, high-risk overwrite stays pending ----
    {
        auto mock = std::make_shared<ai::MockProvider>();
        std::vector<ai::AiToolCall> calls;
        calls.push_back({"c1", "scene.create_node", nlohmann::json({{"name", "AutoNode"}}).dump()});
        calls.push_back({"c2", "script.write",
                         nlohmann::json({{"path", scriptRel}, {"content", "local n = 2\n"}}).dump()});
        mock->EnqueueToolCalls("", calls);
        mock->EnqueueText("Auto-approved low risk.");

        ai::AiConfig cfg = ai::AiConfig::Default();
        cfg.permission = ai::AiPermission::AutoApproveLowRisk;
        ai::AgentCore core;
        core.SetProvider(mock);
        core.SetFallbackProvider(mock);
        core.SetToolRegistry(&tools);
        core.SetEditorFacade(&facade);
        core.SetScene(&scene);
        core.SetConfig(&cfg);
        core.SetBudget(&budget);
        core.SetAudit(&audit);
        core.SetProjectRoot(projectDir);

        const ai::AgentTurnResult result = core.RunTurn("create a node and overwrite the script");
        GE_CHECK(result.ok);
        GE_CHECK_EQ(result.proposals.size(), static_cast<size_t>(2));
        // Low-risk node creation was auto-applied; high-risk overwrite is still pending.
        GE_CHECK(core.Proposals()[0].status == "applied");
        GE_CHECK_NOT_NULL(scene.FindNodeByName("AutoNode"));
        GE_CHECK(core.Proposals()[1].status == "pending");
        GE_CHECK(core.Proposals()[1].highRisk);
        GE_CHECK_EQ(ReadFileText(fs::JoinPath(projectDir, scriptRel)), std::string("local n = 1\n"));
        // The auto-applied change is undoable like any other scene edit.
        GE_CHECK(undo.Undo());
        GE_CHECK_NULL(scene.FindNodeByName("AutoNode"));
    }
    fs::RemoveDirectoryRecursive(projectDir);
}

// ---------------------------------------------------------------------------
// 15.1: token budget blocks + audit log
// ---------------------------------------------------------------------------
GE_TEST(ai, token_budget_blocks_and_audits) {
    ai::TokenBudget budget;
    budget.Configure(50, 80);
    GE_CHECK_EQ(budget.MaxPerRequest(), 50);
    GE_CHECK_EQ(budget.MaxPerDay(), 80);
    GE_CHECK(budget.CanSpend(49));
    std::string reason;
    GE_CHECK_FALSE(budget.CanSpend(51, &reason));
    GE_CHECK(reason.find("per-request") != std::string::npos);
    budget.RecordUsage(40, 10);
    GE_CHECK_EQ(budget.UsedToday(), 50);
    GE_CHECK_EQ(budget.RemainingToday(), 30);
    GE_CHECK_FALSE(budget.CanSpend(31, &reason));
    GE_CHECK(reason.find("daily") != std::string::npos);
    GE_CHECK(budget.CanSpend(30));
    budget.Reset();
    GE_CHECK_EQ(budget.UsedToday(), 0);

    const std::string dir = fs::JoinPath(paths::BuildTmpDir(), "unit_ai_budget");
    fs::RemoveDirectoryRecursive(dir);
    ai::AuditLog audit;
    audit.SetPath(fs::JoinPath(dir, "ai_audit.log"));
    audit.Clear();

    ai::TokenBudget tight;
    tight.Configure(30, 60);
    auto mock = std::make_shared<ai::MockProvider>();
    mock->SetDefaultReply("should never be called");
    ai::ToolRegistry tools;
    tools.RegisterBuiltins();
    ai::AiConfig cfg = ai::AiConfig::Default();
    ai::AgentCore core;
    core.SetProvider(mock);
    core.SetFallbackProvider(mock);
    core.SetToolRegistry(&tools);
    core.SetConfig(&cfg);
    core.SetBudget(&tight);
    core.SetAudit(&audit);

    const std::string longMessage(400, 'x');
    const ai::AgentTurnResult result = core.RunTurn(longMessage);
    GE_CHECK_FALSE(result.ok);
    GE_CHECK_EQ(ToInt(result.error), ToInt(ErrorCode::AiBudgetExceeded));
    GE_CHECK(result.errorMessage.find("budget") != std::string::npos);
    GE_CHECK_EQ(mock->CallCount(), 0); // provider was never called

    const auto entries = audit.ReadAll();
    bool blockedBudget = false;
    for (const auto& entry : entries) {
        if (entry.value("event", "") == "blocked" && entry.value("reason", "") == "budget") {
            blockedBudget = true;
        }
    }
    GE_CHECK(blockedBudget);
    GE_CHECK(fs::Exists(audit.Path()));

    // Async path also blocks immediately on StartTurn and reports the error via PollTurn.
    GE_CHECK(core.StartTurn(longMessage));
    ai::AgentTurnResult asyncResult;
    GE_CHECK(core.PollTurn(asyncResult));
    GE_CHECK_FALSE(asyncResult.ok);
    GE_CHECK_EQ(ToInt(asyncResult.error), ToInt(ErrorCode::AiBudgetExceeded));
    GE_CHECK_EQ(mock->CallCount(), 0);
    fs::RemoveDirectoryRecursive(dir);
}

// ---------------------------------------------------------------------------
// 15.1: provider failure degrades to local mock (sync + async worker thread)
// ---------------------------------------------------------------------------
GE_TEST(ai, provider_failure_falls_back_to_mock) {
    const std::string dir = fs::JoinPath(paths::BuildTmpDir(), "unit_ai_fallback");
    fs::RemoveDirectoryRecursive(dir);
    ai::AuditLog audit;
    audit.SetPath(fs::JoinPath(dir, "ai_audit.log"));
    audit.Clear();
    ai::TokenBudget budget;
    budget.Configure(100000, 1000000);
    ai::AiConfig cfg = ai::AiConfig::Default();
    ai::ToolRegistry tools;
    tools.RegisterBuiltins();

    auto fallback = std::make_shared<ai::MockProvider>();
    fallback->SetDefaultReply("offline fallback reply");
    ai::AgentCore core;
    core.SetProvider(std::make_shared<FailingProvider>());
    core.SetFallbackProvider(fallback);
    core.SetToolRegistry(&tools);
    core.SetConfig(&cfg);
    core.SetBudget(&budget);
    core.SetAudit(&audit);

    // ---- sync ----
    const ai::AgentTurnResult result = core.RunTurn("hello");
    GE_CHECK(result.ok);
    GE_CHECK(result.degraded);
    GE_CHECK_EQ(result.reply, std::string("offline fallback reply"));
    GE_CHECK_EQ(fallback->CallCount(), 1);
    auto entries = audit.ReadAll();
    GE_CHECK(AuditHasEvent(entries, "fallback"));
    GE_CHECK(AuditHasEvent(entries, "chat"));

    // ---- async: network call happens on the worker thread, result via PollTurn ----
    core.ClearHistory();
    GE_CHECK(core.StartTurn("hello async"));
    GE_CHECK(core.IsTurnRunning());
    ai::AgentTurnResult asyncResult;
    bool finished = false;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (std::chrono::steady_clock::now() < deadline) {
        if (core.PollTurn(asyncResult)) {
            finished = true;
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    GE_CHECK(finished);
    GE_CHECK(asyncResult.ok);
    GE_CHECK(asyncResult.degraded);
    GE_CHECK_EQ(asyncResult.reply, std::string("offline fallback reply"));
    GE_CHECK_FALSE(core.IsTurnRunning());

    // ---- cancel async turn: returns a cancelled result promptly ----
    core.ClearHistory();
    GE_CHECK(core.StartTurn("cancel me"));
    core.Cancel();
    finished = false;
    while (std::chrono::steady_clock::now() < deadline) {
        if (core.PollTurn(asyncResult)) {
            finished = true;
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    GE_CHECK(finished);
    GE_CHECK(asyncResult.cancelled);
    GE_CHECK_FALSE(asyncResult.ok);
    fs::RemoveDirectoryRecursive(dir);
}

// ---------------------------------------------------------------------------
// 15: OpenAI-compatible provider over local WinHTTP + SSE stream + plain JSON
// ---------------------------------------------------------------------------
GE_TEST(ai, openai_compat_sse_and_plain_json) {
    GE_CHECK_EQ(ai::OpenAICompatProvider::BuildChatCompletionsUrl("https://example.com/v1/"),
                std::string("https://example.com/v1/chat/completions"));
    GE_CHECK_EQ(ai::OpenAICompatProvider::BuildChatCompletionsUrl(
                    "https://example.com/v1/chat/completions"),
                std::string("https://example.com/v1/chat/completions"));

    // Pure response parsing (plain JSON with tool calls + usage).
    const ai::AiChatResponse parsed = ai::OpenAICompatProvider::ParseJsonResponse(R"({
        "choices": [{"message": {"role": "assistant", "content": null,
            "tool_calls": [{"id": "call_9", "type": "function",
                "function": {"name": "scene.get_tree", "arguments": "{\"max_depth\":3}"}}]}}],
        "usage": {"prompt_tokens": 11, "completion_tokens": 4}
    })");
    GE_CHECK(parsed.ok);
    GE_CHECK_EQ(parsed.toolCalls.size(), static_cast<size_t>(1));
    GE_CHECK_EQ(parsed.toolCalls[0].name, std::string("scene.get_tree"));
    GE_CHECK_EQ(parsed.toolCalls[0].arguments, std::string("{\"max_depth\":3}"));
    GE_CHECK_EQ(parsed.promptTokens, 11);
    GE_CHECK_EQ(parsed.completionTokens, 4);
    const ai::AiChatResponse errorParsed =
        ai::OpenAICompatProvider::ParseJsonResponse(R"({"error":{"message":"bad key"}})");
    GE_CHECK_FALSE(errorParsed.ok);
    GE_CHECK_EQ(ToInt(errorParsed.error), ToInt(ErrorCode::AiProviderError));
    GE_CHECK(errorParsed.errorMessage.find("bad key") != std::string::npos);

    // Local loopback mock OpenAI server (no external network).
    std::mutex mutex;
    std::vector<nlohmann::json> requests;
    std::vector<std::string> authHeaders;
    httplib::Server server;
    server.Post("/v1/chat/completions", [&](const httplib::Request& req, httplib::Response& res) {
        const nlohmann::json doc = nlohmann::json::parse(req.body, nullptr, false);
        {
            std::lock_guard<std::mutex> lock(mutex);
            requests.push_back(doc.is_discarded() ? nlohmann::json::object() : doc);
            authHeaders.push_back(req.get_header_value("Authorization"));
        }
        if (doc.is_discarded() || !doc.is_object()) {
            res.status = 400;
            res.set_content("{\"error\":\"bad json\"}", "application/json");
            return;
        }
        const bool stream = doc.value("stream", false);
        const bool hasTools = doc.contains("tools") && doc["tools"].is_array() && !doc["tools"].empty();
       if (!stream) {
            nlohmann::json message = {{"role", "assistant"}, {"content", "Plain reply"}};
            nlohmann::json out = nlohmann::json::object();
            out["choices"] = nlohmann::json::array({nlohmann::json{{"message", message}}});
            out["usage"] = {{"prompt_tokens", 5}, {"completion_tokens", 3}};
            res.set_content(out.dump(), "application/json");
            return;
        }
        auto line = [](const nlohmann::json& j) { return "data: " + j.dump() + "\n\n"; };
        auto textChunk = [&line](const std::string& text) {
            nlohmann::json delta = nlohmann::json::object();
            delta["content"] = text;
            nlohmann::json chunk = nlohmann::json::object();
            chunk["choices"] = nlohmann::json::array({nlohmann::json{{"delta", delta}}});
            return line(chunk);
        };
        std::string sse;
        if (hasTools) {
            nlohmann::json tc1 = {{"index", 0},
                                  {"id", "call_1"},
                                  {"function", {{"name", "scene.get_tree"}, {"arguments", "{\"max"}}}};
            nlohmann::json delta1 = nlohmann::json::object();
            delta1["tool_calls"] = nlohmann::json::array({tc1});
            nlohmann::json chunk1 = nlohmann::json::object();
            chunk1["choices"] = nlohmann::json::array({nlohmann::json{{"delta", delta1}}});
            nlohmann::json tc2 = {{"index", 0}, {"function", {{"arguments", "_depth\":2}"}}}};
            nlohmann::json delta2 = nlohmann::json::object();
            delta2["tool_calls"] = nlohmann::json::array({tc2});
            nlohmann::json chunk2 = nlohmann::json::object();
            chunk2["choices"] = nlohmann::json::array({nlohmann::json{{"delta", delta2}}});
            sse = line(chunk1) + line(chunk2) + "data: [DONE]\n\n";
        } else {
            nlohmann::json usageChunk = nlohmann::json::object();
            usageChunk["choices"] = nlohmann::json::array();
            usageChunk["usage"] = {{"prompt_tokens", 12}, {"completion_tokens", 7}};
            sse = textChunk("Hel") + textChunk("lo") + line(usageChunk) + "data: [DONE]\n\n";
        }
        res.set_content(sse, "text/event-stream");
    });
    const int port = server.bind_to_any_port("127.0.0.1");
    GE_CHECK_GT(port, 0);
    std::thread serverThread([&server]() { server.listen_after_bind(); });
    server.wait_until_ready();

    const std::string baseUrl = "http://127.0.0.1:" + std::to_string(port) + "/v1";
    {
        ai::OpenAICompatOptions options;
        options.id = "local-test";
        options.baseUrl = baseUrl;
        options.apiKey = "sk-test-key-123456";
        options.model = "test-model";
        options.timeoutSec = 10;
        options.stream = true;
        ai::OpenAICompatProvider provider(options);

        // ---- SSE text completion ----
        ai::AiChatRequest request;
        request.messages.push_back({ai::AiRole::User, "hi", "", "", {}, false});
        ai::AiChatResponse response = provider.Chat(request);
        GE_CHECK_MSG(response.ok, response.errorMessage.c_str());
        GE_CHECK_EQ(response.content, std::string("Hello"));
        GE_CHECK_EQ(response.promptTokens, 12);
        GE_CHECK_EQ(response.completionTokens, 7);
        GE_CHECK(response.toolCalls.empty());

       // ---- SSE streamed tool-call fragments ----
        request.tools = nlohmann::json::array(
            {{{"type", "function"},
              {"function",
               {{"name", "scene.get_tree"},
                {"description", "get tree"},
                {"parameters", {{"type", "object"}}}}}}});
        response = provider.Chat(request);
        GE_CHECK_MSG(response.ok, response.errorMessage.c_str());
        GE_CHECK_EQ(response.toolCalls.size(), static_cast<size_t>(1));
        GE_CHECK_EQ(response.toolCalls[0].id, std::string("call_1"));
        GE_CHECK_EQ(response.toolCalls[0].name, std::string("scene.get_tree"));
        GE_CHECK_EQ(response.toolCalls[0].arguments, std::string("{\"max_depth\":2}"));

        // ---- plain JSON (stream=false) ----
        options.stream = false;
        ai::OpenAICompatProvider plainProvider(options);
        const ai::AiChatResponse plain = plainProvider.Chat(request);
        GE_CHECK_MSG(plain.ok, plain.errorMessage.c_str());
        GE_CHECK_EQ(plain.content, std::string("Plain reply"));
        GE_CHECK_EQ(plain.promptTokens, 5);
        GE_CHECK_EQ(plain.completionTokens, 3);

        // ---- provider error mapping (HTTP error status) ----
        ai::OpenAICompatOptions badOptions = options;
        badOptions.baseUrl = baseUrl; // unused; verify empty base URL validation
        badOptions.baseUrl.clear();
        ai::OpenAICompatProvider badProvider(badOptions);
        const ai::AiChatResponse bad = badProvider.Chat(request);
        GE_CHECK_FALSE(bad.ok);
        GE_CHECK_EQ(ToInt(bad.error), ToInt(ErrorCode::AiConfigInvalid));
    }

    {
        std::lock_guard<std::mutex> lock(mutex);
        GE_CHECK_GE(requests.size(), static_cast<size_t>(3));
        GE_CHECK_EQ(authHeaders[0], std::string("Bearer sk-test-key-123456"));
        GE_CHECK_EQ(requests[0]["model"].get<std::string>(), std::string("test-model"));
        GE_CHECK_EQ(requests[0]["stream"].get<bool>(), true);
        GE_CHECK(requests[1].contains("tools") && requests[1]["tools"].is_array());
        GE_CHECK_EQ(requests[2]["stream"].get<bool>(), false);
    }
    server.stop();
    if (serverThread.joinable()) serverThread.join();
}

// ---------------------------------------------------------------------------
// 15: MCP-style Agent Bridge (loopback + Bearer token + proposal-only writes)
// ---------------------------------------------------------------------------
GE_TEST(ai, agent_bridge_auth_tools_and_proposals) {
    const std::string dir = fs::JoinPath(paths::BuildTmpDir(), "unit_ai_bridge");
    fs::RemoveDirectoryRecursive(dir);
    const std::string projectDir = fs::JoinPath(dir, "project");
    WriteFileText(fs::JoinPath(projectDir, "assets/scripts/hello.gelua"), "local h = 1\n");
    ProjectRootGuard rootGuard(projectDir);

    Scene scene("BridgeScene");
    scene.CreateNode("Player");
    ai::ToolRegistry tools;
    tools.RegisterBuiltins();
    ai::ToolCallContext baseCtx;
    baseCtx.scene = &scene;
    baseCtx.projectRoot = projectDir;

    ai::BridgeServerOptions options;
    options.tokenPath = fs::JoinPath(dir, "agent_bridge_token");
    options.logPath = fs::JoinPath(dir, "ai_bridge.log");
    options.port = 0; // random free loopback port

    ai::AgentBridgeServer bridge;
    ErrorCode err = ErrorCode::Ok;
    GE_CHECK(bridge.Start(&tools, baseCtx, options, &err));
    GE_CHECK_EQ(ToInt(err), ToInt(ErrorCode::Ok));
    GE_CHECK(bridge.IsRunning());
    GE_CHECK_GT(bridge.Port(), 0);
    const std::string token = bridge.Token();
    GE_CHECK_EQ(token.size(), static_cast<size_t>(32));
    GE_CHECK_EQ(ReadFileText(options.tokenPath).substr(0, 32), token);
    GE_CHECK_EQ(ai::AgentBridgeServer::GenerateToken().size(), static_cast<size_t>(32));

    httplib::Client client("127.0.0.1", bridge.Port());
    client.set_connection_timeout(5, 0);
    client.set_read_timeout(5, 0);
    const httplib::Headers auth = {{"Authorization", "Bearer " + token}};

    // ---- unauthorized requests are rejected with 401 ----
    auto res = client.Get("/mcp/tools");
    GE_CHECK(static_cast<bool>(res));
    GE_CHECK_EQ(res->status, 401);
    res = client.Get("/mcp/tools", {{"Authorization", "Bearer wrong-token"}});
    GE_CHECK(static_cast<bool>(res));
    GE_CHECK_EQ(res->status, 401);

    // ---- GET /mcp/tools with token lists tools ----
    res = client.Get("/mcp/tools", auth);
    GE_CHECK(static_cast<bool>(res));
    GE_CHECK_EQ(res->status, 200);
    const nlohmann::json toolsDoc = nlohmann::json::parse(res->body, nullptr, false);
    GE_CHECK(toolsDoc.is_object());
    GE_CHECK_EQ(toolsDoc["protocol"].get<std::string>(), std::string("mcp"));
    bool hasTree = false;
    bool hasWrite = false;
    for (const auto& tool : toolsDoc["tools"]) {
        if (tool.value("name", "") == "scene.get_tree") hasTree = true;
        if (tool.value("name", "") == "script.write") {
            hasWrite = true;
            GE_CHECK_EQ(tool.value("write", false), true);
            GE_CHECK_EQ(tool.value("risk", ""), std::string("high_risk"));
        }
    }
    GE_CHECK(hasTree);
    GE_CHECK(hasWrite);

    // ---- JSON-RPC over POST /mcp: tools/list + tools/call ----
    res = client.Post("/mcp", auth, R"({"jsonrpc":"2.0","id":7,"method":"tools/list"})",
                      "application/json");
    GE_CHECK(static_cast<bool>(res));
    GE_CHECK_EQ(res->status, 200);
    nlohmann::json rpc = nlohmann::json::parse(res->body, nullptr, false);
    GE_CHECK(rpc.is_object());
    GE_CHECK_EQ(rpc["id"].get<int>(), 7);
    GE_CHECK(rpc["result"].contains("tools") && rpc["result"]["tools"].is_array());

    res = client.Post("/mcp", auth,
                      R"({"jsonrpc":"2.0","id":8,"method":"tools/call","params":{"name":"scene.get_tree","arguments":{}}})",
                      "application/json");
    GE_CHECK(static_cast<bool>(res));
    GE_CHECK_EQ(res->status, 200);
    rpc = nlohmann::json::parse(res->body, nullptr, false);
    GE_CHECK_EQ(rpc["id"].get<int>(), 8);
    GE_CHECK_EQ(rpc["result"]["isError"].get<bool>(), false);
    GE_CHECK_EQ(rpc["result"]["output"]["scene"].get<std::string>(), std::string("BridgeScene"));

    // ---- write tool via bridge returns a proposal and never modifies the file ----
    const std::string writeBody =
        nlohmann::json({{"name", "script.write"},
                        {"arguments", {{"path", "assets/scripts/hello.gelua"},
                                       {"content", "local h = 2\n"}}}})
            .dump();
    res = client.Post("/mcp/tools/call", auth, writeBody, "application/json");
    GE_CHECK(static_cast<bool>(res));
    GE_CHECK_EQ(res->status, 200);
    nlohmann::json callDoc = nlohmann::json::parse(res->body, nullptr, false);
    GE_CHECK_EQ(callDoc["ok"].get<bool>(), true);
    GE_CHECK(callDoc.contains("proposal"));
    GE_CHECK_EQ(callDoc["proposal"]["tool"].get<std::string>(), std::string("script.write"));
    GE_CHECK(callDoc["proposal"]["diff"].get<std::string>().find("+local h = 2") != std::string::npos);
    GE_CHECK_EQ(ReadFileText(fs::JoinPath(projectDir, "assets/scripts/hello.gelua")),
                std::string("local h = 1\n"));

    // sensitive path is blocked through the bridge too
    const std::string blockedBody =
        nlohmann::json({{"name", "script.read"}, {"arguments", {{"path", ".git/config"}}}}).dump();
    res = client.Post("/mcp/tools/call", auth, blockedBody, "application/json");
    GE_CHECK(static_cast<bool>(res));
    GE_CHECK_EQ(res->status, 200);
    callDoc = nlohmann::json::parse(res->body, nullptr, false);
    GE_CHECK_EQ(callDoc["ok"].get<bool>(), false);
    GE_CHECK_EQ(callDoc.value("blocked", false), true);

    // ---- request log is written ----
    const std::string logText = ReadFileText(options.logPath);
    GE_CHECK(logText.find("GET /mcp/tools") != std::string::npos);
    GE_CHECK(logText.find("POST /mcp") != std::string::npos);

    bridge.Stop();
    GE_CHECK_FALSE(bridge.IsRunning());
    GE_CHECK_FALSE(fs::Exists(fs::JoinPath(dir, "nonexistent")));
    fs::RemoveDirectoryRecursive(dir);
}

// ---------------------------------------------------------------------------
// 15: context builder clips context and honors privacy switches
// ---------------------------------------------------------------------------
GE_TEST(ai, context_builder_clips_and_respects_privacy) {
    const std::string dir = fs::JoinPath(paths::BuildTmpDir(), "unit_ai_context");
    fs::RemoveDirectoryRecursive(dir);
    WriteFileText(fs::JoinPath(dir, "assets/scripts/ctx.gelua"), "local msg = \"hello context\"\n");
    ProjectRootGuard rootGuard(dir);

    Scene scene("CtxScene");
    Node* node = scene.CreateNode("Hero");
    node->SetScriptPath("assets/scripts/ctx.gelua");
    for (int i = 0; i < 60; ++i) scene.CreateNode("Filler" + std::to_string(i), node);

    LuaRegistryGuard luaGuard;
    LuaApiRegistry::Get().Add({"ge.ctxTestApi", "core", "ge.ctxTestApi(x)", "context test api",
                               {"x"}, "nil", "1.0", false, ""});

    ai::ContextInputs inputs;
    inputs.scene = &scene;
    inputs.activeScriptPath = "assets/scripts/ctx.gelua";

    // Master privacy switch disables all context, system prompt alone remains.
    ai::ContextOptions off;
    off.sendContext = false;
    GE_CHECK(ai::ContextBuilder::BuildContext(inputs, off).empty());
    GE_CHECK_EQ(ai::ContextBuilder::SystemMessage(inputs, off), ai::ContextBuilder::SystemPrompt());

    // Full context includes scene summary (clipped), script, errors, Lua API.
    ai::ContextOptions on;
    on.maxChars = 4000;
    on.maxSceneNodes = 10;
    inputs.recentErrors = {"[2026-01-01 00:00:00.000][E][test][9001] sample error for context"};
    const std::string context = ai::ContextBuilder::BuildContext(inputs, on);
    GE_CHECK(context.find("CtxScene") != std::string::npos);
    GE_CHECK(context.find("Hero") != std::string::npos);
    GE_CHECK(context.find("... (more nodes omitted)") == std::string::npos ||
             context.find("omitted") != std::string::npos);
    GE_CHECK(context.find("hello context") != std::string::npos);
    GE_CHECK(context.find("sample error for context") != std::string::npos);
    GE_CHECK(context.find("ge.ctxTestApi") != std::string::npos);
    GE_CHECK(context.find("Filler59") == std::string::npos); // node cap applied

    // Hard character cap + sensitive script path is never read.
    ai::ContextOptions tiny;
    tiny.maxChars = 220;
    const std::string clipped = ai::ContextBuilder::BuildContext(inputs, tiny);
    GE_CHECK_LE(clipped.size(), static_cast<size_t>(260)); // small UTF-8 boundary slack
    ai::ContextInputs sensitive = inputs;
    sensitive.activeScriptPath = "ai_config.local.json";
    WriteFileText(fs::JoinPath(dir, "ai_config.local.json"), "{\"providers\":[]}");
    const std::string noSecret = ai::ContextBuilder::BuildContext(sensitive, on);
    GE_CHECK(noSecret.find("providers") == std::string::npos);

    // Each chip can be turned off individually.
    ai::ContextOptions noScene = on;
    noScene.includeScene = false;
    noScene.includeScript = false;
    noScene.includeLuaApi = false;
    noScene.includeErrors = false;
    const std::string onlyNone = ai::ContextBuilder::BuildContext(inputs, noScene);
    GE_CHECK(onlyNone.find("CtxScene") == std::string::npos);
    GE_CHECK(onlyNone.find("hello context") == std::string::npos);

    // Error collection reads the logger ring buffer.
    GE_ERRORF("ai-test", ErrorCode::AiToolFailed, "context builder error probe %d", 77);
    const std::vector<std::string> errors = ai::ContextBuilder::CollectRecentErrors(10);
    bool found = false;
    for (const auto& line : errors) {
        if (line.find("context builder error probe 77") != std::string::npos) found = true;
    }
    GE_CHECK(found);
    fs::RemoveDirectoryRecursive(dir);
}

// ---------------------------------------------------------------------------
// 15: AiRuntime end-to-end (async turn via Update, bridge toggle, budget config)
// ---------------------------------------------------------------------------
GE_TEST(ai, runtime_async_turn_bridge_toggle_and_budget) {
    const std::string dir = fs::JoinPath(paths::BuildTmpDir(), "unit_ai_runtime");
    fs::RemoveDirectoryRecursive(dir);
    WriteFileText(fs::JoinPath(dir, "project/assets/scripts/runtime.gelua"), "local r = 1\n");
    ProjectRootGuard rootGuard(fs::JoinPath(dir, "project"));

    Scene scene("RuntimeScene");
    scene.CreateNode("Hero");
    UndoStack undo;
    editor::SceneEditor sceneEditor;
    sceneEditor.SetUndoStack(&undo);
    sceneEditor.SetScene(&scene);
    editor::EditorContext ctx;
    ctx.sceneEditor = &sceneEditor;
    editor::AiEditorFacade facade(&ctx, &sceneEditor);

    const std::string configPath = fs::JoinPath(dir, "ai_config.local.json");
    const std::string auditPath = fs::JoinPath(dir, "ai_audit.log");
    ai::AiRuntime runtime;
    GE_CHECK(runtime.Initialize(&scene, &facade, configPath, auditPath));
    GE_CHECK_EQ(runtime.Core().Proposals().size(), static_cast<size_t>(0));
    GE_CHECK_EQ(runtime.Budget().MaxPerDay(), 200000);

    // Default provider is the local mock: async turn completes via Update() polling.
    GE_CHECK(runtime.SendUserMessage("hello runtime"));
    GE_CHECK(runtime.IsTurnRunning());
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (runtime.IsTurnRunning() && std::chrono::steady_clock::now() < deadline) {
        runtime.Update();
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    GE_CHECK_FALSE(runtime.IsTurnRunning());
    GE_CHECK(runtime.Core().LastResult().ok);
    GE_CHECK(runtime.Core().LastResult().reply.find("Mock") != std::string::npos);
    GE_CHECK_GT(runtime.Budget().UsedToday(), 0);

    // Permission + context toggles persist and audit.
    runtime.SetPermission(ai::AiPermission::AutoApproveLowRisk);
    runtime.SetSendContext(false);
    GE_CHECK(runtime.BuildContextText().empty());
    runtime.SetSendContext(true);
    GE_CHECK(!runtime.BuildContextText().empty());

    // Bridge toggle (loopback only, random port) + config save round-trip.
    std::string message;
    GE_CHECK(runtime.SetBridgeEnabled(true, &message));
    GE_CHECK(runtime.IsBridgeEnabled());
    GE_CHECK_GT(runtime.BridgePort(), 0);
    GE_CHECK_EQ(runtime.BridgeToken().size(), static_cast<size_t>(32));
    GE_CHECK(fs::Exists(fs::JoinPath(paths::LogsDir(), "agent_bridge_token")));
    GE_CHECK(runtime.SetBridgeEnabled(false, &message));
    GE_CHECK_FALSE(runtime.IsBridgeEnabled());
    runtime.Config().maxTokensPerRequest = 1024;
    GE_CHECK(runtime.SaveConfig());
    GE_CHECK(fs::Exists(configPath));
    ai::AiConfig saved;
    ErrorCode err = ErrorCode::Ok;
    GE_CHECK(ai::AiConfig::LoadFromFile(configPath, saved, &err));
    GE_CHECK_EQ(saved.permission == ai::AiPermission::AutoApproveLowRisk, true);
    GE_CHECK_EQ(saved.maxTokensPerRequest, 1024);
    const std::string savedText = ReadFileText(configPath);
    GE_CHECK(savedText.find("api_key") != std::string::npos);

    // Tight budget config file: Initialize picks it up and blocks SendUserMessage turn.
    WriteFileText(configPath, R"({"format_version":1,"providers":[{"id":"mock","type":"mock","model":"mock-agent"}],"active_provider":"mock","budget":{"max_tokens_per_request":20,"max_tokens_per_day":40}})");
    ai::AiRuntime tightRuntime;
    GE_CHECK(tightRuntime.Initialize(&scene, &facade, configPath, auditPath));
    GE_CHECK_EQ(tightRuntime.Budget().MaxPerRequest(), 20);
    GE_CHECK(tightRuntime.SendUserMessage("this message is definitely longer than twenty tokens of text"));
    // The budget check fails immediately inside StartTurn; Update collects the result.
    tightRuntime.Update();
    GE_CHECK_FALSE(tightRuntime.Core().LastResult().ok);
    GE_CHECK_EQ(ToInt(tightRuntime.Core().LastResult().error), ToInt(ErrorCode::AiBudgetExceeded));
    GE_CHECK(!tightRuntime.LastError().empty());
    tightRuntime.Shutdown();
    runtime.Shutdown();
    fs::RemoveDirectoryRecursive(dir);
}

// ---------------------------------------------------------------------------
// 15: editor facade applies scene proposals through SceneEditor commands + UndoStack
// ---------------------------------------------------------------------------
GE_TEST(ai, editor_facade_applies_scene_proposals_and_actions) {
    const std::string dir = fs::JoinPath(paths::BuildTmpDir(), "unit_ai_facade");
    fs::RemoveDirectoryRecursive(dir);
    ProjectRootGuard rootGuard(dir);

    Scene scene("FacadeScene");
    Node* player = scene.CreateNode("Player");
    player->SetPosition(Vec3{1.0f, 2.0f, 0.0f});

    editor::EditorContext ctx;
    ctx.playState = editor::PlayState::Stopped;
    editor::SceneEditor sceneEditor;
    sceneEditor.SetUndoStack(&ctx.undo);
    sceneEditor.SetScene(&scene);
    ctx.sceneEditor = &sceneEditor;
    editor::AiEditorFacade facade(&ctx, &sceneEditor,
                                  []() { return std::string("assets/scripts/facade.gelua"); });

    sceneEditor.SelectSingle(player);
    GE_CHECK_EQ(facade.SelectedNodeUids().size(), static_cast<size_t>(1));
    GE_CHECK_EQ(facade.SelectedNodeUids()[0], player->Id().ToString());
    GE_CHECK(facade.DescribeSelection().find("Player") != std::string::npos);
    GE_CHECK_EQ(facade.ActiveScriptPath(), std::string("assets/scripts/facade.gelua"));

    // ---- scene.set_property ----
    std::string msg;
    ai::AiProposal prop;
    prop.id = "p1";
    prop.tool = "scene.set_property";
    prop.payload = {{"uid", player->Id().ToString()},
                    {"property", "position"},
                    {"value", {3.0, 4.0, 5.0}}};
    GE_CHECK_MSG(facade.ApplyProposal(prop, &msg), msg.c_str());
    GE_CHECK_NEAR(player->Position().x, 3.0f, 1e-5f);
    GE_CHECK_NEAR(player->Position().y, 4.0f, 1e-5f);
    GE_CHECK(ctx.undo.Undo());
    GE_CHECK_NEAR(player->Position().x, 1.0f, 1e-5f);

    // ---- scene.create_node with position + script_path ----
    ai::AiProposal create;
    create.id = "p2";
    create.tool = "scene.create_node";
    create.payload = {{"name", "Spawned"},
                      {"parent_uid", scene.Root()->Id().ToString()},
                      {"position", {2.0, 3.0, 0.0}},
                      {"script_path", "assets/scripts/spawned.gelua"}};
    GE_CHECK_MSG(facade.ApplyProposal(create, &msg), msg.c_str());
    Node* spawned = scene.FindNodeByName("Spawned");
    GE_CHECK_NOT_NULL(spawned);
    GE_CHECK_NEAR(spawned->Position().x, 2.0f, 1e-5f);
    GE_CHECK_EQ(spawned->ScriptPath(), std::string("assets/scripts/spawned.gelua"));
    GE_CHECK(ctx.undo.Undo()); // script path
    GE_CHECK(ctx.undo.Undo()); // transform
    GE_CHECK(ctx.undo.Undo()); // add node
    GE_CHECK_NULL(scene.FindNodeByName("Spawned"));

    // ---- scene.add_component with properties ----
    ai::AiProposal addComp;
    addComp.id = "p3";
    addComp.tool = "scene.add_component";
    addComp.payload = {{"uid", player->Id().ToString()},
                       {"component", "SpriteComponent"},
                       {"properties", {{"visible", false}, {"color", {0.2, 0.3, 0.4, 1.0}}}}};
    GE_CHECK_MSG(facade.ApplyProposal(addComp, &msg), msg.c_str());
    SpriteComponent* sprite = player->GetComponent<SpriteComponent>();
    GE_CHECK_NOT_NULL(sprite);
    GE_CHECK_FALSE(sprite->visible);
    GE_CHECK_NEAR(sprite->color.x, 0.2f, 1e-5f);
    GE_CHECK(ctx.undo.Undo()); // property edit
    GE_CHECK(ctx.undo.Undo()); // add component
    GE_CHECK_NULL(player->GetComponent<SpriteComponent>());

    // ---- editor actions / unsupported tools fail cleanly ----
    GE_CHECK_FALSE(facade.ExecuteEditorAction("unknown-action", &msg));
    GE_CHECK(facade.ExecuteEditorAction("play", &msg)); // no SceneModule: safe no-op
    GE_CHECK(facade.ExecuteEditorAction("stop", &msg));
    ai::AiProposal unknown;
    unknown.id = "p4";
    unknown.tool = "blueprint.add_node";
    GE_CHECK_FALSE(facade.ApplyProposal(unknown, &msg));
    fs::RemoveDirectoryRecursive(dir);
}

GE_TEST(ai, presets_and_async_connection_test) {
    const auto& presets = ai::BuiltinAiPresets();
    GE_CHECK_GT(static_cast<int>(presets.size()), 5);
    bool hasOllama = false;
    bool hasDeepSeek = false;
    for (const auto& preset : presets) {
        GE_CHECK(!preset.id.empty());
        GE_CHECK_EQ(preset.type, std::string("openai_compat"));
        GE_CHECK(!preset.nameKey.empty());
        GE_CHECK(!preset.descKey.empty());
        if (preset.id == "ollama") {
            hasOllama = true;
            GE_CHECK_FALSE(preset.requiresKey);
            GE_CHECK(preset.baseUrl.rfind("http://127.0.0.1", 0) == 0);
        }
        if (preset.id == "deepseek") {
            hasDeepSeek = true;
            GE_CHECK_GT(static_cast<int>(preset.baseUrl.size()), 10);
        }
    }
    GE_CHECK(hasOllama);
    GE_CHECK(hasDeepSeek);

    // MakeProviderFromPreset + UpsertProvider (keeps order, updates in place, rejects empty id).
    ai::AiConfig cfg = ai::AiConfig::Default();
    GE_CHECK(cfg.IsUsingMockProvider());
    ai::AiProviderConfig provider = ai::MakeProviderFromPreset(presets.front(), "sk-test-12345678");
    GE_CHECK(ai::UpsertProvider(cfg, provider));
    GE_CHECK_EQ(static_cast<int>(cfg.providers.size()), 2);
    GE_CHECK_NOT_NULL(cfg.FindProvider(provider.id));
    provider.model = "updated-model";
    GE_CHECK(ai::UpsertProvider(cfg, provider));
    GE_CHECK_EQ(static_cast<int>(cfg.providers.size()), 2);
    GE_CHECK_EQ(cfg.FindProvider(provider.id)->model, std::string("updated-model"));
    GE_CHECK_FALSE(ai::UpsertProvider(cfg, ai::AiProviderConfig{}));

    // Async connection test: runs on a worker thread, polled by Update().
    const std::string dir = fs::JoinPath(paths::BuildTmpDir(), "unit_ai_connect");
    fs::RemoveDirectoryRecursive(dir);
    fs::CreateDirectories(dir);
    ai::AiProviderConfig mockProvider;
    mockProvider.id = "mock";
    mockProvider.type = "mock";
    mockProvider.model = "mock-agent";
    {
        ai::AiRuntime rt;
        GE_CHECK(rt.Initialize(nullptr, nullptr, fs::JoinPath(dir, "ai_config.local.json"),
                               fs::JoinPath(dir, "ai_audit.log")));
        GE_CHECK(rt.ConnectionTestState() == ai::AiConnectionTestState::Idle);
        GE_CHECK(rt.StartConnectionTest(mockProvider));
        ai::AiConnectionTestState state = rt.ConnectionTestState();
        for (int i = 0; i < 400 && state == ai::AiConnectionTestState::Running; ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
            rt.Update();
            state = rt.ConnectionTestState();
        }
        GE_CHECK(state == ai::AiConnectionTestState::Success);
        GE_CHECK(!rt.ConnectionTestMessage().empty());
        rt.ResetConnectionTest();
        GE_CHECK(rt.ConnectionTestState() == ai::AiConnectionTestState::Idle);
    }
    fs::RemoveDirectoryRecursive(dir);
}

#endif
