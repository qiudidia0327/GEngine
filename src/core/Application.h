#pragma once

#include "core/CommandLine.h"
#include "core/EventBus.h"
#include "core/IModule.h"
#include "platform/Time.h"
#include "platform/Window.h"
#include "render/GLRenderer.h"
#include "render/NullRenderer.h"
#include "render/Renderer.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace ge {

// Application shell: owns logging, crash handling, window/renderer, the module list
// and the main loop (interactive GUI loop or deterministic headless loop).
class Application {
public:
    explicit Application(const AppOptions& options);
    ~Application();

    // Sets up paths, logging, crash handler, window/renderer (unless headless) and initializes modules.
    bool Initialize(const std::string& argv0);
    // Runs until quit (GUI), or runs the deterministic headless frame budget (smoke/headless).
    int Run();

    void RegisterModule(std::unique_ptr<IModule> module);

    template <typename T>
    T* FindModule() const {
        for (const auto& m : m_modules) {
            if (auto* p = dynamic_cast<T*>(m.get())) return p;
        }
        return nullptr;
    }

    void Quit(int exitCode = 0);
    bool IsQuitRequested() const { return m_quitRequested; }
    void SetExitCode(int code) { m_exitCode = code; }

    bool IsHeadless() const { return m_headless; }
    bool IsAgentMode() const { return m_agentMode; }
    const AppOptions& Options() const { return m_options; }
    Time& GetTime() { return m_time; }
    EventBus& Events() { return m_events; }
    Window* GetWindow() { return m_window.get(); }
    IRenderer* GetRenderer() { return m_renderer.get(); }
    NullRenderer* GetNullRenderer() { return dynamic_cast<NullRenderer*>(m_renderer.get()); }
    const std::string& LogFilePath() const { return m_logFilePath; }
    void SetEscapeQuits(bool v) { m_escapeQuits = v; }

    // Runs one simulation frame with explicit dt (modules update + render).
    void StepFrame(float dt);
    // Total frames executed by Run() so far.
    uint64_t FramesRun() const { return m_framesRun; }

private:
    bool InitPathsAndLogging(const std::string& argv0);
    bool InitWindowAndRenderer();
    void ProcessFixedSteps(float frameDt);

    AppOptions m_options;
    bool m_headless = true;
    bool m_agentMode = false;
    bool m_initialized = false;
    bool m_quitRequested = false;
    int m_exitCode = 0;
    bool m_escapeQuits = true;
    uint64_t m_framesRun = 0;

    std::string m_logFilePath;
    Time m_time;
    EventBus m_events;
    std::vector<std::unique_ptr<IModule>> m_modules;
    std::unique_ptr<Window> m_window;
    std::unique_ptr<IRenderer> m_renderer;
    float m_accumulator = 0.0f;

    // --profile <n> phase timer accumulators (milliseconds)
    int m_profCount = 0;
    double m_profUpdateMs = 0.0;
    double m_profRenderMs = 0.0;
    double m_profPresentMs = 0.0;
    double m_profMaxMs = 0.0;
};

} // namespace ge
