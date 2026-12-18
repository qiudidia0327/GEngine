#include "ai/AiRuntime.h"

#include "ai/AgentBridgeServer.h"
#include "ai/AIProvider.h"
#include "ai/MockProvider.h"
#include "log/Logger.h"
#include "platform/FileSystem.h"
#include "platform/Paths.h"
#include "scene/Scene.h"

namespace ge::ai {

AiRuntime::AiRuntime() = default;

AiRuntime::~AiRuntime() { Shutdown(); }

bool AiRuntime::Initialize(Scene* scene, EditorFacade* facade, const std::string& configPath,
                           const std::string& auditPath) {
    Shutdown();
    m_scene = scene;
    m_facade = facade;
    m_configPath = configPath.empty() ? DefaultAiConfigPath() : configPath;

    m_config = AiConfig::Default();
    if (fs::Exists(m_configPath)) {
        ErrorCode err = ErrorCode::Ok;
        AiConfig loaded;
        if (AiConfig::LoadFromFile(m_configPath, loaded, &err)) {
            m_config = std::move(loaded);
        } else {
            GE_WARNF("ai", ErrorCode::AiConfigInvalid,
                     "Failed to load '%s' (code=%d); using default mock config", m_configPath.c_str(),
                     ToInt(err));
        }
    }

    m_tools = ToolRegistry();
    m_tools.RegisterBuiltins();
    m_budget.Configure(m_config.maxTokensPerRequest, m_config.maxTokensPerDay);
    m_audit.SetPath(auditPath.empty() ? fs::JoinPath(paths::LogsDir(), "ai_audit.log") : auditPath);
    m_mock = std::make_shared<MockProvider>();

    m_core.ClearHistory();
    m_core.SetToolRegistry(&m_tools);
    m_core.SetEditorFacade(m_facade);
    m_core.SetScene(m_scene);
    m_core.SetConfig(&m_config);
    m_core.SetBudget(&m_budget);
    m_core.SetAudit(&m_audit);
    m_core.SetProjectRoot(paths::ProjectRoot());
    m_core.SetFallbackProvider(m_mock);
    m_core.SetContextProvider([this]() { return BuildContextText(); });

    RebuildProvider();
    m_initialized = true;
    m_lastError.clear();

    const AiProviderConfig* active = m_config.ActiveProvider();
    GE_INFOF("ai", ErrorCode::Ok,
             "AI runtime initialized (provider='%s' type='%s', permission='%s', send_context=%d, "
             "bridge=%d, audit='%s')",
             active != nullptr ? active->id.c_str() : "none",
             active != nullptr ? active->type.c_str() : "none", PermissionName(m_config.permission),
             m_config.sendContext ? 1 : 0, m_config.bridge.enabled ? 1 : 0, m_audit.Path().c_str());

    if (m_config.bridge.enabled) {
        std::string message;
        if (!SetBridgeEnabled(true, &message)) {
            GE_WARN("ai", ErrorCode::AiBridgeFailed, "Bridge auto-start failed: " + message);
        }
    }
    return true;
}

void AiRuntime::Shutdown() {
    if (m_bridge) {
        m_bridge->Stop();
        m_bridge.reset();
    }
    m_bridgeEnabled = false;
    m_bridgePort = 0;
    m_bridgeToken.clear();
    if (m_testThread.joinable()) m_testThread.join();
    {
        std::lock_guard<std::mutex> lock(m_testMutex);
        m_testState = AiConnectionTestState::Idle;
        m_testMessage.clear();
    }
    m_core.WaitForIdle();
    m_initialized = false;
}

void AiRuntime::Update() {
    if (!m_initialized) return;
    bool joinTestThread = false;
    {
        std::lock_guard<std::mutex> lock(m_testMutex);
        joinTestThread = m_testState != AiConnectionTestState::Running && m_testThread.joinable();
    }
    if (joinTestThread) m_testThread.join();
    AgentTurnResult result;
    if (m_core.PollTurn(result)) {
        if (!result.ok && !result.cancelled && !result.errorMessage.empty()) {
            m_lastError = result.errorMessage;
        } else if (result.ok) {
            m_lastError.clear();
        }
    }
}

void AiRuntime::RebuildProvider() {
    const AiProviderConfig* provider = m_config.ActiveProvider();
    if (provider == nullptr || provider->type == "mock") {
        m_core.SetProvider(m_mock);
        return;
    }
    if (provider->type == "openai_compat" && provider->baseUrl.empty()) {
        GE_WARNF("ai", ErrorCode::AiConfigInvalid,
                 "Provider '%s' has an empty base_url; using local mock", provider->id.c_str());
        m_core.SetProvider(m_mock);
        return;
    }
    std::shared_ptr<AIProvider> created(CreateProvider(*provider));
    m_core.SetProvider(created);
    GE_INFOF("ai", ErrorCode::Ok, "AI provider active: id='%s' type='%s' model='%s' key=%s",
             provider->id.c_str(), provider->type.c_str(), provider->model.c_str(),
             ResolveApiKey(*provider).empty() ? "none" : MaskSecret(ResolveApiKey(*provider)).c_str());
}

bool AiRuntime::SaveConfig(ErrorCode* outError) {
    ErrorCode err = ErrorCode::Ok;
    if (!AiConfig::SaveToFile(m_config, m_configPath, &err)) {
        m_lastError = "failed to save ai_config.local.json";
        if (outError != nullptr) *outError = err;
        return false;
    }
    if (outError != nullptr) *outError = ErrorCode::Ok;
    m_audit.Log("config_saved", {{"path", m_configPath}});
    return true;
}

void AiRuntime::SetScene(Scene* scene) {
    m_scene = scene;
    m_core.SetScene(scene);
}

void AiRuntime::SetFacade(EditorFacade* facade) {
    m_facade = facade;
    m_core.SetEditorFacade(facade);
}

void AiRuntime::SetPermission(AiPermission permission) {
    if (m_config.permission == permission) return;
    m_config.permission = permission;
    m_audit.Log("permission_changed", {{"permission", PermissionName(permission)}});
}

void AiRuntime::SetActiveProvider(const std::string& providerId) {
    if (m_config.FindProvider(providerId) == nullptr) {
        GE_WARNF("ai", ErrorCode::AiConfigInvalid, "Unknown AI provider id '%s'", providerId.c_str());
        return;
    }
    m_config.activeProvider = providerId;
    RebuildProvider();
    m_audit.Log("provider_changed", {{"provider", providerId}});
}

void AiRuntime::SetSendContext(bool enabled) {
    if (m_config.sendContext == enabled) return;
    m_config.sendContext = enabled;
    m_audit.Log("context_toggled", {{"send_context", enabled}});
}

ContextOptions AiRuntime::MakeContextOptions() const {
    ContextOptions options;
    options.sendContext = m_config.sendContext;
    options.includeScene = m_config.contextScene;
    options.includeSelection = m_config.contextSelection;
    options.includeScript = m_config.contextScript;
    options.includeErrors = m_config.contextErrors;
    options.includeLuaApi = m_config.contextLuaApi;
    return options;
}

std::string AiRuntime::BuildContextText() const {
    if (!m_initialized || !m_config.sendContext) return std::string();
    ContextInputs inputs;
    inputs.scene = m_scene;
    inputs.facade = m_facade;
    return ContextBuilder::BuildContext(inputs, MakeContextOptions());
}

bool AiRuntime::TestActiveProvider(std::string* outMessage) {
    std::shared_ptr<AIProvider> provider = m_core.Provider();
    if (!provider) {
        if (outMessage != nullptr) *outMessage = "no provider configured";
        return false;
    }
    std::string message;
    const bool ok = provider->TestConnection(&message);
    if (outMessage != nullptr) *outMessage = message;
    m_audit.Log("provider_test", {{"provider", provider->Id()}, {"ok", ok}});
    return ok;
}

bool AiRuntime::StartConnectionTest(const AiProviderConfig& provider) {
    {
        std::lock_guard<std::mutex> lock(m_testMutex);
        if (m_testState == AiConnectionTestState::Running) return false;
    }
    if (m_testThread.joinable()) m_testThread.join();
    {
        std::lock_guard<std::mutex> lock(m_testMutex);
        m_testState = AiConnectionTestState::Running;
        m_testMessage = "testing connection...";
    }
    const AiProviderConfig copy = provider;
    m_testThread = std::thread([this, copy]() {
        std::string message;
        bool ok = false;
        std::unique_ptr<AIProvider> providerImpl = CreateProvider(copy);
        if (providerImpl) ok = providerImpl->TestConnection(&message);
        if (message.empty()) message = ok ? "ok" : "connection failed";
        {
            std::lock_guard<std::mutex> lock(m_testMutex);
            m_testMessage = message;
            m_testState = ok ? AiConnectionTestState::Success : AiConnectionTestState::Failed;
        }
        m_audit.Log("provider_test", {{"provider", copy.id}, {"ok", ok}, {"async", true}});
    });
    return true;
}

AiConnectionTestState AiRuntime::ConnectionTestState() const {
    std::lock_guard<std::mutex> lock(m_testMutex);
    return m_testState;
}

std::string AiRuntime::ConnectionTestMessage() const {
    std::lock_guard<std::mutex> lock(m_testMutex);
    return m_testMessage;
}

void AiRuntime::ResetConnectionTest() {
    {
        std::lock_guard<std::mutex> lock(m_testMutex);
        if (m_testState == AiConnectionTestState::Running) return;
        m_testState = AiConnectionTestState::Idle;
        m_testMessage.clear();
    }
    if (m_testThread.joinable()) m_testThread.join();
}

bool AiRuntime::SetBridgeEnabled(bool enabled, std::string* outMessage) {
    if (!enabled) {
        if (m_bridge) {
            m_bridge->Stop();
            m_bridge.reset();
        }
        m_bridgeEnabled = false;
        m_bridgePort = 0;
        m_bridgeToken.clear();
        m_config.bridge.enabled = false;
        if (m_initialized) m_audit.Log("bridge", {{"enabled", false}});
        if (outMessage != nullptr) *outMessage = "bridge stopped";
        return true;
    }
    if (m_bridge && m_bridge->IsRunning()) {
        m_bridgeEnabled = true;
        return true;
    }
    m_bridge = std::make_unique<AgentBridgeServer>();
    ToolCallContext base;
    base.scene = m_scene;
    base.facade = m_facade;
    base.permission = m_config.permission;
    base.projectRoot = paths::ProjectRoot();
    BridgeServerOptions options;
    options.port = m_config.bridge.port;
    ErrorCode err = ErrorCode::Ok;
    if (!m_bridge->Start(&m_tools, base, options, &err)) {
        m_bridge.reset();
        m_bridgeEnabled = false;
        m_lastError = "failed to start agent bridge";
        GE_ERROR("ai", ErrorCode::AiBridgeFailed, m_lastError);
        m_audit.Log("bridge", {{"enabled", false}, {"error", m_lastError}});
        if (outMessage != nullptr) *outMessage = m_lastError;
        return false;
    }
    m_bridgeEnabled = true;
    m_bridgePort = m_bridge->Port();
    m_bridgeToken = m_bridge->Token();
    m_config.bridge.enabled = true;
    m_audit.Log("bridge", {{"enabled", true}, {"port", m_bridgePort}});
    if (outMessage != nullptr) {
        *outMessage = "bridge listening on 127.0.0.1:" + std::to_string(m_bridgePort);
    }
    return true;
}

bool AiRuntime::SendUserMessage(const std::string& text) {
    if (text.empty()) return false;
    if (m_core.IsTurnRunning()) {
        m_lastError = "AI turn already running";
        return false;
    }
    const bool started = m_core.StartTurn(text);
    if (!started) {
        m_lastError = "failed to start AI turn";
        return false;
    }
    m_audit.Log("user_message", {{"chars", text.size()}});
    return true;
}

void AiRuntime::SendErrorToChat(const std::string& logLine) {
    if (logLine.empty()) return;
    const std::string message =
        "请解释下面这条引擎日志错误，并给出修复建议（如需修改脚本请使用提案）：\n" + logLine;
    (void)SendUserMessage(message);
}

} // namespace ge::ai
