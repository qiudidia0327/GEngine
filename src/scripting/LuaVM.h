#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

struct lua_State;

namespace ge {

class Scene;
class Node;

// Lua 5.4 + sol2 virtual machine with exception isolation (protected calls).
// All Lua errors are caught, logged with an ErrorCode and never propagate into C++.
class LuaVM {
public:
    LuaVM();
    ~LuaVM();
    LuaVM(const LuaVM&) = delete;
    LuaVM& operator=(const LuaVM&) = delete;

    bool Initialize();
    void Shutdown();
    bool IsInitialized() const;

    void SetScene(Scene* scene);
    Scene* GetScene() const;

    // Executes a Lua chunk in the global environment. Returns false and sets LastError on failure.
    bool RunString(const std::string& code, const std::string& chunkName = "=ge_chunk");
    bool RunFile(const std::string& path);

    // Syntax-only check (compiles the chunk without executing it). Used by the built-in code
    // editor to mark error lines. On failure returns false and fills outLine (1-based, 0 when
    // the message has no line) and outError (message without the chunk:line prefix).
    static bool CheckSyntax(const std::string& code, const std::string& chunkName, int& outLine,
                            std::string& outError);

    // ---- per-node script lifecycle ----
    // Loads node->ScriptPath() into an isolated per-node environment.
    bool RunNodeScript(Node* node);
    // Re-executes a script file for all scene nodes currently bound to it (editor hot reload).
    int ReloadScript(const std::string& path);
    void StartScene(Scene& scene);                            // OnAwake + OnStart
    void FixedUpdateScene(Scene& scene, float fixedDt);       // OnFixedUpdate
    void UpdateScene(Scene& scene, float dt);                 // OnUpdate
    void RenderScene(Scene& scene);                           // OnRender
    void StopScene(Scene& scene);                             // OnDestroy

    // Drops all per-node script environments, started flags and pending timers
    // (used when the active scene is replaced by ge.load_scene / ResetScene).
    void ResetSceneState();

    // Scene-switch hook for ge.load_scene(path). Wired by ScriptModule; without a loader
    // ge.load_scene logs a warning and returns false.
    void SetSceneLoader(std::function<bool(const std::string&)> loader);
    bool LoadScene(const std::string& path);

    const std::string& LastError() const;
    void ClearLastError();
    uint64_t ScriptInstanceCount() const;
    double ElapsedTime() const;
    float LastDeltaTime() const;

    // Raw Lua state for interop layers that only need the C API (nullptr when not initialized).
    lua_State* LuaState();

    // GEngine 4.0 profiler: dynamically install/remove the Lua line/call hook that records
    // [lua] file:line events into the global Profiler. Safe to call before Initialize()
    // (the hook is installed automatically when the profiler is enabled at init time).
    void SetProfilerHook(bool enabled);
    bool IsProfilerHookEnabled() const;

    // Internal accessors used by LuaBindings.cpp (opaque to callers).
    struct Impl;
    Impl* GetImpl() { return m_impl.get(); }

private:
    std::unique_ptr<Impl> m_impl;
};

// Registers all built-in Lua API functions into the VM and the LuaApiRegistry.
void RegisterLuaBindings(LuaVM& vm);

} // namespace ge
