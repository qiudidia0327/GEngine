#include "scripting/LuaVMInternal.h"

#include "core/ErrorCode.h"
#include "log/Logger.h"
#include "platform/FileSystem.h"
#include "platform/Paths.h"
#include "resource/ResourceManager.h"
#include "scene/Node.h"
#include "scene/Scene.h"
#include "scripting/LuaApiRegistry.h"

#include <cstdlib>
#include <functional>

extern "C" {
#include "lua.h"
#include "lauxlib.h"
}

namespace ge {

namespace {

// Lua formats compile errors as "<chunk>:<line>: <message>". Returns the line number (0 when
// absent) and strips the chunk:line prefix into outMessage.
int ParseLuaCompileError(const std::string& raw, std::string& outMessage) {
    outMessage = raw;
    for (size_t i = 0; i < raw.size(); ++i) {
        if (raw[i] != ':') continue;
        size_t j = i + 1;
        while (j < raw.size() && raw[j] >= '0' && raw[j] <= '9') ++j;
        if (j == i + 1 || j >= raw.size() || raw[j] != ':') continue;
        const int line = std::atoi(raw.substr(i + 1, j - i - 1).c_str());
        size_t msgStart = j + 1;
        while (msgStart < raw.size() && raw[msgStart] == ' ') ++msgStart;
        outMessage = raw.substr(msgStart);
        return line;
    }
    return 0;
}

std::string ResolveScriptPath(const std::string& path) {
    if (fs::Exists(path)) return path;
    const std::string byProject = fs::JoinPath(paths::ProjectRoot(), path);
    if (fs::Exists(byProject)) return byProject;
    const std::string byRes = ResourceManager::Get().ResolvePath(path);
    if (fs::Exists(byRes)) return byRes;
    return byProject;
}

void TraverseAll(Node* node, const std::function<void(Node*)>& fn) {
    if (node == nullptr) return;
    fn(node);
    for (const auto& child : node->Children()) {
        if (child) TraverseAll(child.get(), fn);
    }
}

void TraverseActive(Node* node, const std::function<void(Node*)>& fn) {
    if (node == nullptr || !node->IsActiveSelf()) return;
    fn(node);
    for (const auto& child : node->Children()) {
        if (child) TraverseActive(child.get(), fn);
    }
}

} // namespace

LuaVM::LuaVM() : m_impl(std::make_unique<Impl>()) {}
LuaVM::~LuaVM() { Shutdown(); }

bool LuaVM::Initialize() {
    if (m_impl->initialized) return true;

    // Fresh state (in case of re-initialization after Shutdown).
    if (!m_impl) m_impl = std::make_unique<Impl>();
    sol::state& L = m_impl->lua;

    L.open_libraries(sol::lib::base, sol::lib::math, sol::lib::string, sol::lib::table,
                     sol::lib::utf8, sol::lib::os);
    // Sandbox: Lua scripts must not be able to execute shell commands or exit the process.
    sol::table osTable = L["os"];
    if (osTable.valid()) {
        osTable["exit"] = sol::nil;
        osTable["execute"] = sol::nil;
        osTable["remove"] = sol::nil;
        osTable["rename"] = sol::nil;
        osTable["tmpname"] = sol::nil;
        osTable["setlocale"] = sol::nil;
    }

    m_impl->geTable = L.create_named_table("ge");
    RegisterLuaBindings(*this);
    m_impl->initialized = true;
    GE_INFOF("lua", ErrorCode::Ok, "LuaVM initialized (Lua %s, %d API functions registered)",
             LUA_RELEASE, static_cast<int>(LuaApiRegistry::Get().All().size()));
    return true;
}

void LuaVM::Shutdown() {
    if (!m_impl) return;
    if (m_impl->initialized) {
        m_impl->envByNode.clear();
        m_impl->startedNodes.clear();
        m_impl->scene = nullptr;
        m_impl->initialized = false;
    }
    m_impl = std::make_unique<Impl>(); // releases the sol::state / lua_State
}

bool LuaVM::IsInitialized() const { return m_impl && m_impl->initialized; }

lua_State* LuaVM::LuaState() {
    return (m_impl && m_impl->initialized) ? m_impl->lua.lua_state() : nullptr;
}

void LuaVM::SetScene(Scene* scene) { m_impl->scene = scene; }
Scene* LuaVM::GetScene() const { return m_impl->scene; }

const std::string& LuaVM::LastError() const { return m_impl->lastError; }
void LuaVM::ClearLastError() { m_impl->lastError.clear(); }
uint64_t LuaVM::ScriptInstanceCount() const { return m_impl->envByNode.size(); }
double LuaVM::ElapsedTime() const { return m_impl->elapsed; }
float LuaVM::LastDeltaTime() const { return m_impl->lastDelta; }

bool LuaVM::RunString(const std::string& code, const std::string& chunkName) {
    if (!m_impl->initialized) {
        GE_ERROR("lua", ErrorCode::ScriptRuntimeError, "RunString called before Initialize()");
        return false;
    }
    sol::state& L = m_impl->lua;
    sol::load_result loaded = L.load(code, chunkName);
    if (!loaded.valid()) {
        sol::error err = loaded;
        m_impl->lastError = err.what();
        GE_ERRORF("lua", ErrorCode::ScriptCompileFailed, "%s", m_impl->lastError.c_str());
        return false;
    }
    sol::protected_function fn = loaded;
    sol::protected_function_result res = fn();
    if (!res.valid()) {
        sol::error err = res;
        m_impl->lastError = err.what();
        GE_ERRORF("lua", ErrorCode::ScriptRuntimeError, "%s", m_impl->lastError.c_str());
        return false;
    }
    m_impl->lastError.clear();
    return true;
}

bool LuaVM::CheckSyntax(const std::string& code, const std::string& chunkName, int& outLine,
                        std::string& outError) {
    outLine = 0;
    outError.clear();
    lua_State* L = luaL_newstate();
    if (L == nullptr) {
        outError = "failed to create Lua state";
        return false;
    }
    const std::string chunk = chunkName.empty() ? std::string("=ge_check") : chunkName;
    const int status = luaL_loadbufferx(L, code.data(), code.size(), chunk.c_str(), "t");
    const bool ok = (status == LUA_OK);
    if (!ok) {
        const char* msg = lua_tostring(L, -1);
        const std::string raw = msg != nullptr ? msg : "syntax error";
        std::string parsed;
        outLine = ParseLuaCompileError(raw, parsed);
        outError = parsed.empty() ? raw : parsed;
    }
    lua_close(L);
    return ok;
}

bool LuaVM::RunFile(const std::string& path) {
    const std::string resolved = ResolveScriptPath(path);
    std::string content;
    if (!fs::ReadTextFile(resolved, content)) {
        m_impl->lastError = "script file not found: " + path;
        GE_ERRORF("lua", ErrorCode::ScriptFileNotFound, "%s", m_impl->lastError.c_str());
        return false;
    }
    return RunString(content, "@" + path);
}

bool LuaVM::RunNodeScript(Node* node) {
    if (!m_impl->initialized) return false;
    if (node == nullptr || node->ScriptPath().empty()) return false;

    const std::string& path = node->ScriptPath();
    const std::string resolved = ResolveScriptPath(path);
    std::string content;
    if (!fs::ReadTextFile(resolved, content)) {
        m_impl->lastError = "script file not found: " + path;
        GE_ERRORF("lua", ErrorCode::ScriptFileNotFound, "Script for node '%s' not found: '%s'",
                  node->Name().c_str(), path.c_str());
        return false;
    }

    sol::state& L = m_impl->lua;
    sol::load_result loaded = L.load(content, "@" + path);
    if (!loaded.valid()) {
        sol::error err = loaded;
        m_impl->lastError = err.what();
        GE_ERRORF("lua", ErrorCode::ScriptCompileFailed, "Failed to compile script '%s' for node '%s': %s",
                  path.c_str(), node->Name().c_str(), m_impl->lastError.c_str());
        return false;
    }
    sol::protected_function chunk = loaded;

    // Isolated per-node environment: globals defined by the script live in `env`,
    // reads fall back to the real global table (so `ge` and std libs stay visible).
    sol::environment env(L, sol::create, L.globals());
    chunk.push();
    env.push();
    lua_setupvalue(L.lua_state(), -2, 1); // _ENV upvalue of the chunk
    lua_pop(L.lua_state(), 1);

    sol::protected_function_result res = chunk();
    if (!res.valid()) {
        sol::error err = res;
        m_impl->lastError = err.what();
        GE_ERRORF("lua", ErrorCode::ScriptRuntimeError, "Error running script '%s' for node '%s': %s",
                  path.c_str(), node->Name().c_str(), m_impl->lastError.c_str());
        return false;
    }
    m_impl->envByNode[node->Id().ToString()] = env;
    m_impl->lastError.clear();
    return true;
}

int LuaVM::ReloadScript(const std::string& path) {
    if (!m_impl->initialized || m_impl->scene == nullptr) return 0;
    const std::string norm = fs::Normalize(path);
    int reloaded = 0;
    TraverseAll(m_impl->scene->Root(), [&](Node* node) {
        if (node->ScriptPath().empty()) return;
        if (fs::Normalize(node->ScriptPath()) != norm) return;
        if (RunNodeScript(node)) ++reloaded;
    });
    if (reloaded > 0) {
        GE_INFOF("lua", ErrorCode::Ok, "Reloaded script '%s' on %d node(s)", path.c_str(), reloaded);
    }
    return reloaded;
}

namespace {

bool CallHook(LuaVM::Impl& impl, Node* node, const char* hookName, bool passDt, float dt) {
    if (node == nullptr || impl.envByNode.find(node->Id().ToString()) == impl.envByNode.end()) {
        return true;
    }
    sol::environment& env = impl.envByNode[node->Id().ToString()];
    sol::object obj = env[hookName];
    if (!obj.valid() || obj == sol::nil || !obj.is<sol::protected_function>()) return true;
    sol::protected_function fn = obj.as<sol::protected_function>();

    sol::protected_function_result res;
    if (passDt) {
        res = fn(node, dt);
    } else {
        res = fn(node);
    }
    if (!res.valid()) {
        sol::error err = res;
        impl.lastError = err.what();
        GE_ERRORF("lua", ErrorCode::ScriptRuntimeError, "Error in %s of node '%s': %s", hookName,
                  node->Name().c_str(), impl.lastError.c_str());
        return false;
    }
    return true;
}

void EnsureScriptStarted(LuaVM& vm, Node* node) {
    if (node == nullptr || node->ScriptPath().empty()) return;
    LuaVM::Impl& impl = *vm.GetImpl();
    const std::string uid = node->Id().ToString();
    if (impl.startedNodes.count(uid) != 0) return;
    // Mark before running so a broken script is not retried (and spammed) every frame.
    impl.startedNodes.insert(uid);
    if (vm.RunNodeScript(node)) {
        CallHook(impl, node, "OnAwake", false, 0.0f);
        CallHook(impl, node, "OnStart", false, 0.0f);
    }
}

} // namespace

void LuaVM::StartScene(Scene& scene) {
    if (!m_impl->initialized) return;
    m_impl->scene = &scene;
    if (scene.Root() == nullptr) return;
    TraverseAll(scene.Root(), [&](Node* node) {
        if (!node->ScriptPath().empty()) {
            LuaVM::Impl& impl = *m_impl;
            const std::string uid = node->Id().ToString();
            if (impl.startedNodes.count(uid) == 0) {
                impl.startedNodes.insert(uid);
                if (RunNodeScript(node)) {
                    CallHook(impl, node, "OnAwake", false, 0.0f);
                    CallHook(impl, node, "OnStart", false, 0.0f);
                }
            }
        }
    });
}

void LuaVM::FixedUpdateScene(Scene& scene, float fixedDt) {
    if (!m_impl->initialized) return;
    m_impl->scene = &scene;
    if (scene.Root() == nullptr) return;
    TraverseActive(scene.Root(), [&](Node* node) {
        EnsureScriptStarted(*this, node);
        CallHook(*m_impl, node, "OnFixedUpdate", true, fixedDt);
    });
}

void LuaVM::UpdateScene(Scene& scene, float dt) {
    if (!m_impl->initialized) return;
    m_impl->scene = &scene;
    m_impl->elapsed += static_cast<double>(dt);
    m_impl->lastDelta = dt;
    if (scene.Root() == nullptr) return;
    TraverseActive(scene.Root(), [&](Node* node) {
        EnsureScriptStarted(*this, node);
        CallHook(*m_impl, node, "OnUpdate", true, dt);
    });
}

void LuaVM::RenderScene(Scene& scene) {
    if (!m_impl->initialized) return;
    if (scene.Root() == nullptr) return;
    TraverseActive(scene.Root(), [&](Node* node) { CallHook(*m_impl, node, "OnRender", false, 0.0f); });
}

void LuaVM::StopScene(Scene& scene) {
    if (!m_impl->initialized) return;
    if (scene.Root() != nullptr) {
        TraverseAll(scene.Root(), [&](Node* node) {
            const std::string uid = node->Id().ToString();
            if (m_impl->startedNodes.count(uid) != 0) {
                CallHook(*m_impl, node, "OnDestroy", false, 0.0f);
            }
        });
    }
    m_impl->envByNode.clear();
    m_impl->startedNodes.clear();
}

} // namespace ge
