#include "core/Application.h"

#include "core/CrashHandler.h"
#include "core/ErrorCode.h"
#include "core/Version.h"
#include "log/Logger.h"
#include "platform/Input.h"
#include "platform/Paths.h"
#include "platform/Window.h"

#include <SDL.h>

#include <cstdio>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace ge {

namespace {
constexpr float kHeadlessFrameDt = 1.0f / 60.0f;
}

Application::Application(const AppOptions& options) : m_options(options) {}

Application::~Application() {
    // Ensure graceful teardown if Run() was not called.
    if (m_initialized) {
        for (auto it = m_modules.rbegin(); it != m_modules.rend(); ++it) {
            (*it)->OnShutdown();
        }
        m_modules.clear();
        if (m_renderer) {
            m_renderer->Shutdown();
            m_renderer.reset();
        }
        if (m_window) {
            m_window->Destroy();
            m_window.reset();
        }
        if (!m_headless && SDL_WasInit(SDL_INIT_VIDEO) != 0) {
            SDL_QuitSubSystem(SDL_INIT_VIDEO);
        }
        CrashHandler::Uninstall();
        // Note: the global Logger is process-wide; its shutdown is owned by main() so that
        // embedding Application inside tests does not tear down the test runner's log file.
        m_initialized = false;
    }
}

bool Application::InitPathsAndLogging(const std::string& argv0) {
    if (m_escapeQuits && m_options.noEditor) m_escapeQuits = true;
    m_headless = m_options.IsHeadless();
    m_agentMode = m_options.agentMode;

    paths::Initialize(argv0, m_options.projectDir);
    const std::string logsDir = paths::EnsureDir(paths::LogsDir());

    const int pid = CurrentProcessId();
    const bool pidLogs = m_headless || m_agentMode;
    m_logFilePath = logsDir + (pidLogs ? "/agent_" : "/ge_") + std::to_string(pid) + ".log";

    log::Logger::Get().Init(m_logFilePath, true, log::Level::Trace);
    log::Logger::Get().SetRotation(10u * 1024u * 1024u, 5);

    CrashHandler::Options crash;
    crash.logDir = logsDir;
    crash.headless = m_headless || m_agentMode;
    crash.enabled = true;
    CrashHandler::Install(crash);

    GE_INFOF("core", ErrorCode::Ok,
             "%s v%s starting (pid=%d, headless=%d, agent=%d, root=%s)", kEngineName, kEngineVersion,
             pid, m_headless ? 1 : 0, m_agentMode ? 1 : 0, paths::EngineRoot().c_str());
    return true;
}

bool Application::InitWindowAndRenderer() {
    if (m_headless) {
        m_renderer = std::make_unique<NullRenderer>();
        m_renderer->Init(nullptr);
        GE_INFO("render", ErrorCode::Ok, "Headless mode: NullRenderer active");
        return true;
    }

    m_window = std::make_unique<Window>();
    WindowDesc desc;
    desc.title = std::string(kEngineName) + " v" + kEngineVersion;
    desc.width = 1280;
    desc.height = 720;
    desc.createGLContext = true;
    if (!m_window->Create(desc)) {
        return false;
    }
    m_renderer = std::make_unique<GLRenderer>();
    if (!m_renderer->Init(m_window.get())) {
        return false;
    }
    return true;
}

bool Application::Initialize(const std::string& argv0) {
    if (!InitPathsAndLogging(argv0)) return false;
    if (!InitWindowAndRenderer()) {
        GE_ERROR("core", ErrorCode::WindowInitFailed, "Failed to create window/renderer");
        return false;
    }
    m_initialized = true;

    for (auto& module : m_modules) {
        GE_INFOF("core", ErrorCode::Ok, "Initializing module: %s", module->Name());
        if (!module->OnInitialize(*this)) {
            GE_ERRORF("core", ErrorCode::Unknown, "Module initialization failed: %s", module->Name());
            return false;
        }
    }
    return true;
}

void Application::RegisterModule(std::unique_ptr<IModule> module) {
    if (module) m_modules.push_back(std::move(module));
}

void Application::Quit(int exitCode) {
    m_quitRequested = true;
    m_exitCode = exitCode;
}

void Application::ProcessFixedSteps(float frameDt) {
    const float fixed = m_time.FixedDelta();
    if (fixed <= 0.0f) return;
    m_accumulator += frameDt;
    // Guard against spiral of death.
    if (m_accumulator > fixed * 8.0f) m_accumulator = fixed * 8.0f;
    while (m_accumulator >= fixed) {
        for (auto& module : m_modules) module->OnFixedUpdate(fixed);
        m_accumulator -= fixed;
    }
}

void Application::StepFrame(float dt) {
    if (m_headless) {
        // Deterministic headless stepping: always advance with the fixed dt.
        m_time.StepFixed(dt);
    } else {
        m_time.Tick();
        dt = m_time.DeltaTime();
    }

    for (auto& module : m_modules) module->OnUpdate(dt);
    ProcessFixedSteps(dt);

    const int w = (m_window ? m_window->Width() : 1280);
    const int h = (m_window ? m_window->Height() : 720);
    m_renderer->BeginFrame(w, h);
    m_renderer->Clear();
    for (auto& module : m_modules) module->OnRender(dt);
    m_renderer->EndFrame();
    ++m_framesRun;
}

int Application::Run() {
    if (!m_initialized) {
        GE_ERROR("core", ErrorCode::Unknown, "Application::Run called before Initialize");
        return 1;
    }

    GE_INFOF("core", ErrorCode::Ok, "Entering main loop (headless=%d, smoke=%d, frames=%d)",
             m_headless ? 1 : 0, m_options.smoke ? 1 : 0, m_options.frames);

    if (m_headless) {
        int frameBudget = m_options.frames;
        if (m_options.smoke || frameBudget < 0) frameBudget = 60;
        for (int i = 0; i < frameBudget && !m_quitRequested; ++i) {
            StepFrame(kHeadlessFrameDt);
        }
        if (m_options.smoke) {
            GE_INFOF("smoke", ErrorCode::Ok, "SMOKE PASS: %llu frames simulated",
                     static_cast<unsigned long long>(m_framesRun));
        }
    } else {
        m_time = Time();
        m_time.SetFixedDelta(1.0f / 50.0f);
        while (!m_quitRequested && m_window != nullptr && !m_window->ShouldClose()) {
            Input::Get().BeginFrame();
            m_window->PollEvents();
            m_events.DispatchDeferred();
            if (m_escapeQuits && Input::Get().KeyPressed(Key::Escape)) {
                Quit(0);
                break;
            }
            StepFrame(0.0f);
        }
    }

    GE_INFOF("core", ErrorCode::Ok, "Shutting down after %llu frames (exit code %d)",
             static_cast<unsigned long long>(m_framesRun), m_exitCode);

    for (auto it = m_modules.rbegin(); it != m_modules.rend(); ++it) {
        (*it)->OnShutdown();
    }
    m_modules.clear();
    if (m_renderer) {
        m_renderer->Shutdown();
        m_renderer.reset();
    }
    if (m_window) {
        m_window->Destroy();
        m_window.reset();
    }
    if (!m_headless && SDL_WasInit(SDL_INIT_VIDEO) != 0) {
        SDL_QuitSubSystem(SDL_INIT_VIDEO);
    }
    CrashHandler::Uninstall();
    m_initialized = false;
    return m_exitCode;
}

} // namespace ge
