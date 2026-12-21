#include "scripting/LuaVMInternal.h"

#include "core/ErrorCode.h"
#include "log/Logger.h"
#include "platform/FileSystem.h"
#include "platform/Paths.h"
#include "profiler/Profiler.h"
#include "resource/ResourceManager.h"
#include "scene/Node.h"
#include "scene/Scene.h"
#include "scripting/LuaApiRegistry.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <mutex>
#include <string>
#include <unordered_map>
#include <utility>

extern "C" {
#include "lua.h"
#include "lauxlib.h"
}

namespace ge {

namespace {

// ---------------------------------------------------------------------------
// GEngine 4.1 profiler: Lua line/call hook -> Profiler events (cat="lua").
// The hook only calls C Lua API (lua_getinfo) and the C++ Profiler; it never calls back into
// Lua, so hook recursion is impossible.
// ---------------------------------------------------------------------------
void LuaProfilerHook(lua_State* L, lua_Debug* ar) {
    if (!Profiler::Get().IsEnabled()) return;
    if (lua_getinfo(L, "Snl", ar) == 0) return;
    const char* src = ar->source != nullptr ? ar->source : "?";
    std::string file;
    if (src[0] == '@') file.assign(src + 1); // "@path/to/script.lua" -> path
    else file.assign(src);                    // "=chunk" / "=[C]"
    const int line = ar->currentline;
    if (ar->event == LUA_HOOKLINE) {
        if (line < 0) return;
        Profiler::Get().RecordLuaEvent("[lua] " + file + ":" + std::to_string(line), file, line);
    } else if (ar->event == LUA_HOOKCALL) {
        const char* fn = ar->name != nullptr ? ar->name : nullptr;
        const std::string name =
            fn != nullptr ? std::string("[lua] ") + fn
                           : "[lua] " + file + ":" + std::to_string(line);
        Profiler::Get().RecordLuaEvent(name, file, line > 0 ? line : 0);
    }
}

// Per-(lua_State, node uid, hook name) cached sol2 hook function. sol2 table indexing plus
// type checking on every node/hook/frame is a measurable cost in Lua-heavy scenes; the cache
// is invalidated on script reload / scene reset / VM shutdown.
struct CachedLuaHook {
    sol::protected_function fn;
    bool valid = false;
};
std::mutex g_hookCacheMutex;
std::unordered_map<std::string, CachedLuaHook> g_hookCache;

std::string HookCachePrefix(lua_State* L, const std::string& uid) {
    return std::to_string(reinterpret_cast<uintptr_t>(L)) + "\x1f" + uid + "\x1f";
}

void InvalidateHookCacheForNode(lua_State* L, const std::string& uid) {
    const std::string prefix = HookCachePrefix(L, uid);
    std::lock_guard<std::mutex> lk(g_hookCacheMutex);
    for (auto it = g_hookCache.begin(); it != g_hookCache.end();) {
        if (it->first.compare(0, prefix.size(), prefix) == 0) it = g_hookCache.erase(it);
        else ++it;
    }
}

void ClearHookCacheForState(lua_State* L) {
    const std::string prefix = std::to_string(reinterpret_cast<uintptr_t>(L)) + "\x1f";
    std::lock_guard<std::mutex> lk(g_hookCacheMutex);
    for (auto it = g_hookCache.begin(); it != g_hookCache.end();) {
        if (it->first.compare(0, prefix.size(), prefix) == 0) it = g_hookCache.erase(it);
        else ++it;
    }
}

// Lua treats a UTF-8 BOM as an illegal token ("unexpected symbol near '<\239>'"). Windows
// editors and PowerShell's Set-Content -Encoding UTF8 add one by default, so strip it before
// compiling both runtime scripts and editor syntax checks.
std::string StripUtf8Bom(std::string text) {
    if (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xEF &&
        static_cast<unsigned char>(text[1]) == 0xBB && static_cast<unsigned char>(text[2]) == 0xBF) {
        text.erase(0, 3);
    }
    return text;
}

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

// Traversal uses an index loop over a snapshot of the child count: script hooks may call
// ge.create_node() / node:add_child(), which pushes into the children vector of a node that is
// currently being walked (a range-for iterator would be invalidated by the reallocation).
void TraverseAll(Node* node, const std::function<void(Node*)>& fn) {
    if (node == nullptr) return;
    fn(node);
    const size_t count = node->Children().size();
    for (size_t i = 0; i < count && i < node->Children().size(); ++i) {
        Node* child = node->Children()[i].get();
        if (child != nullptr) TraverseAll(child, fn);
    }
}

void TraverseActive(Node* node, const std::function<void(Node*)>& fn) {
    if (node == nullptr) return;
    fn(node);
    const size_t count = node->Children().size();
    for (size_t i = 0; i < count && i < node->Children().size(); ++i) {
        Node* child = node->Children()[i].get();
        if (child != nullptr && child->IsActiveInHierarchy()) TraverseActive(child, fn);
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
                     sol::lib::utf8, sol::lib::os, sol::lib::coroutine);
    // Lua 5.4 removed several math helpers that games and AI-generated scripts still commonly
    // use (math.atan2 / pow / log10 / ldexp / cosh / sinh / tanh / mod). Provide thin
    // compatibility shims so existing Lua 5.1/5.3 scripts run without runtime errors.
    if (sol::table mathTable = L["math"]; mathTable.valid()) {
        auto addMath = [&](const char* name, auto fn) {
            if (!mathTable[name].valid()) mathTable[name] = std::move(fn);
        };
        addMath("atan2", [](double y, double x) { return std::atan2(y, x); });
        addMath("pow", [](double a, double b) { return std::pow(a, b); });
        addMath("log10", [](double x) { return std::log10(x); });
        addMath("ldexp", [](double x, int exp) { return std::ldexp(x, exp); });
        addMath("cosh", [](double x) { return std::cosh(x); });
        addMath("sinh", [](double x) { return std::sinh(x); });
        addMath("tanh", [](double x) { return std::tanh(x); });
        // Lua 5.1 alias for math.fmod.
        addMath("mod", [](double x, double y) { return std::fmod(x, y); });
    }

    // Lua 5.1 compatibility: Lua 5.4 exposes multiple-return unpacking only as table.unpack.
    if (!L["unpack"].valid()) {
        sol::table tableTable = L["table"];
        if (tableTable.valid() && tableTable["unpack"].valid()) L["unpack"] = tableTable["unpack"];
    }

    // Sandbox: Lua scripts must not be able to execute shell commands, exit the process or
    // read process environment variables (which may hold API keys).
    sol::table osTable = L["os"];
    if (osTable.valid()) {
        osTable["exit"] = sol::nil;
        osTable["execute"] = sol::nil;
        osTable["remove"] = sol::nil;
        osTable["rename"] = sol::nil;
        osTable["tmpname"] = sol::nil;
        osTable["setlocale"] = sol::nil;
        osTable["getenv"] = sol::nil;
    }

    m_impl->geTable = L.create_named_table("ge");
    RegisterLuaBindings(*this);
    m_impl->initialized = true;
    if (Profiler::Get().IsEnabled()) SetProfilerHook(true);
    GE_INFOF("lua", ErrorCode::Ok, "LuaVM initialized (Lua %s, %d API functions registered)",
             LUA_RELEASE, static_cast<int>(LuaApiRegistry::Get().All().size()));
    return true;
}

void LuaVM::Shutdown() {
    if (!m_impl) return;
    ClearHookCacheForState(m_impl->lua.lua_state());
    if (m_impl->initialized) {
        m_impl->timers.clear();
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

void LuaVM::SetProfilerHook(bool enabled) {
    if (!m_impl || !m_impl->initialized) return;
    lua_State* L = m_impl->lua.lua_state();
    if (enabled) {
        lua_sethook(L, &LuaProfilerHook, LUA_MASKLINE | LUA_MASKCALL | LUA_MASKRET, 0);
    } else {
        lua_sethook(L, nullptr, 0, 0);
    }
}

bool LuaVM::IsProfilerHookEnabled() const {
    if (!m_impl || !m_impl->initialized) return false;
    return lua_gethookmask(m_impl->lua.lua_state()) != 0;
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
    GE_PROFILE_SCOPE_CAT("lua.run_string", "lua");
    sol::state& L = m_impl->lua;
    const std::string source = StripUtf8Bom(code);
    sol::load_result loaded = L.load(source, chunkName);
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
    const std::string source = StripUtf8Bom(code);
    const std::string chunk = chunkName.empty() ? std::string("=ge_check") : chunkName;
    const int status = luaL_loadbufferx(L, source.data(), source.size(), chunk.c_str(), "t");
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
    // Environment table replaced: drop cached hook functions for this node.
    InvalidateHookCacheForNode(m_impl->lua.lua_state(), node->Id().ToString());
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

bool CallHook(LuaVM::Impl& impl, Node* node, const std::string& uid, const char* hookName,
              bool passDt, float dt) {
    if (node == nullptr) return true;
    auto itEnv = impl.envByNode.find(uid);
    if (itEnv == impl.envByNode.end()) return true;
    sol::environment& env = itEnv->second;

    // Resolve the hook through the per-node cache (negative results are cached too so nodes
    // without a given hook do not pay sol2 lookup/type-check every frame).
    const std::string cacheKey =
        HookCachePrefix(impl.lua.lua_state(), uid) + hookName;
    CachedLuaHook cached;
    {
        std::lock_guard<std::mutex> lk(g_hookCacheMutex);
        auto it = g_hookCache.find(cacheKey);
        if (it != g_hookCache.end()) {
            cached = it->second;
        } else {
            sol::object obj = env[hookName];
            if (obj.valid() && obj != sol::nil && obj.is<sol::protected_function>()) {
                cached.fn = obj.as<sol::protected_function>();
                cached.valid = true;
            }
            g_hookCache.emplace(cacheKey, cached);
        }
    }
    if (!cached.valid) return true;
    sol::protected_function fn = cached.fn;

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

void EnsureScriptStarted(LuaVM& vm, Node* node, const std::string& uid) {
    if (node == nullptr || node->ScriptPath().empty()) return;
    LuaVM::Impl& impl = *vm.GetImpl();
    if (impl.startedNodes.count(uid) != 0) return;
    // Mark before running so a broken script is not retried (and spammed) every frame.
    impl.startedNodes.insert(uid);
    if (vm.RunNodeScript(node)) {
        CallHook(impl, node, uid, "OnAwake", false, 0.0f);
        CallHook(impl, node, uid, "OnStart", false, 0.0f);
    }
}

} // namespace

// Invokes due timers. Callbacks may add/cancel timers, so the list is only re-scanned by id.
void TickTimers(LuaVM::Impl& impl, float dt) {
    if (impl.timers.empty()) return;
    std::vector<uint64_t> dueIds;
    for (auto& t : impl.timers) {
        if (t.cancelled || t.pendingRemove) continue;
        t.remaining -= static_cast<double>(dt);
        if (t.remaining <= 0.0) {
            dueIds.push_back(t.id);
            if (t.repeat) {
                t.remaining += t.interval > 0.0 ? t.interval : 0.016;
            } else {
                t.pendingRemove = true;
            }
        }
    }
    for (uint64_t id : dueIds) {
        LuaTimer* target = nullptr;
        for (auto& t : impl.timers) {
            if (t.id == id) {
                target = &t;
                break;
            }
        }
        if (target == nullptr || target->cancelled) continue;
        sol::protected_function fn = target->fn; // copy before invoking: the list may reallocate
        if (!fn.valid()) continue;
        sol::protected_function_result r = fn();
        if (!r.valid()) {
            sol::error err = r;
            GE_ERRORF("lua", ErrorCode::ScriptRuntimeError, "timer callback error: %s", err.what());
        }
    }
    impl.timers.erase(std::remove_if(impl.timers.begin(), impl.timers.end(),
                                     [](const LuaTimer& t) {
                                         return t.cancelled || t.pendingRemove;
                                     }),
                      impl.timers.end());
}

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
                    CallHook(impl, node, uid, "OnAwake", false, 0.0f);
                    CallHook(impl, node, uid, "OnStart", false, 0.0f);
                }
            }
        }
    });
}

void LuaVM::FixedUpdateScene(Scene& scene, float fixedDt) {
    if (!m_impl->initialized) return;
    GE_PROFILE_SCOPE_CAT("lua.fixed_update_scene", "lua");
    m_impl->scene = &scene;
    if (scene.Root() == nullptr) return;
    TraverseActive(scene.Root(), [&](Node* node) {
        const std::string uid = node->Id().ToString();
        EnsureScriptStarted(*this, node, uid);
        CallHook(*m_impl, node, uid, "OnFixedUpdate", true, fixedDt);
    });
}

void LuaVM::UpdateScene(Scene& scene, float dt) {
    if (!m_impl->initialized) return;
    GE_PROFILE_SCOPE_CAT("lua.update_scene", "lua");
    m_impl->scene = &scene;
    m_impl->elapsed += static_cast<double>(dt);
    m_impl->lastDelta = dt;
    if (scene.Root() == nullptr) return;
    TraverseActive(scene.Root(), [&](Node* node) {
        const std::string uid = node->Id().ToString();
        EnsureScriptStarted(*this, node, uid);
        CallHook(*m_impl, node, uid, "OnUpdate", true, dt);
    });
    TickTimers(*m_impl, dt);
    // Forget script environments of nodes that no longer exist so long Play sessions do not
    // leak environments and recycled UIDs can start fresh.
    if (!m_impl->envByNode.empty() || !m_impl->startedNodes.empty()) {
        std::unordered_set<std::string> live;
        TraverseAll(scene.Root(), [&](Node* node) { live.insert(node->Id().ToString()); });
        for (auto it = m_impl->envByNode.begin(); it != m_impl->envByNode.end();) {
            if (live.count(it->first) == 0) it = m_impl->envByNode.erase(it);
            else ++it;
        }
        for (auto it = m_impl->startedNodes.begin(); it != m_impl->startedNodes.end();) {
            if (live.count(*it) == 0) it = m_impl->startedNodes.erase(it);
            else ++it;
        }
    }
}

void LuaVM::RenderScene(Scene& scene) {
    if (!m_impl->initialized) return;
    GE_PROFILE_SCOPE_CAT("lua.render_scene", "lua");
    if (scene.Root() == nullptr) return;
    TraverseActive(scene.Root(), [&](Node* node) {
        const std::string uid = node->Id().ToString();
        CallHook(*m_impl, node, uid, "OnRender", false, 0.0f);
    });
}

void LuaVM::StopScene(Scene& scene) {
    if (!m_impl->initialized) return;
    if (scene.Root() != nullptr) {
        TraverseAll(scene.Root(), [&](Node* node) {
            const std::string uid = node->Id().ToString();
            if (m_impl->startedNodes.count(uid) != 0) {
                CallHook(*m_impl, node, uid, "OnDestroy", false, 0.0f);
            }
        });
    }
    ClearHookCacheForState(m_impl->lua.lua_state());
    m_impl->envByNode.clear();
    m_impl->startedNodes.clear();
    m_impl->timers.clear();
}

void LuaVM::ResetSceneState() {
    if (!m_impl) return;
    ClearHookCacheForState(m_impl->lua.lua_state());
    m_impl->envByNode.clear();
    m_impl->startedNodes.clear();
    m_impl->timers.clear();
}

void LuaVM::SetSceneLoader(std::function<bool(const std::string&)> loader) {
    if (m_impl) m_impl->sceneLoader = std::move(loader);
}

bool LuaVM::LoadScene(const std::string& path) {
    if (!m_impl || !m_impl->sceneLoader) {
        GE_WARN("lua", ErrorCode::SceneFileNotFound, "ge.load_scene: no scene loader is wired");
        return false;
    }
    return m_impl->sceneLoader(path);
}

} // namespace ge
